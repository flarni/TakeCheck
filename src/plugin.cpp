// SPDX-License-Identifier: GPL-2.0-or-later
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/config-file.h>
#include "panel.hpp"
#include <QAction>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QPointer>
#include <QProcess>
#include <QStorageInfo>
#include <QTimer>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <vector>

OBS_DECLARE_MODULE()
OBS_MODULE_AUTHOR("TakeCheck contributors")
MODULE_EXPORT const char *obs_module_name() { return "TakeCheck"; }
MODULE_EXPORT const char *obs_module_description() { return "Check input routing and analyze a short OBS recording locally."; }

namespace {
using namespace tc;

QString takeString(char *ptr)
{
    auto text = QString::fromUtf8(ptr);
    bfree(ptr);
    return text;
}

QString lastFile()
{
    return QDir::fromNativeSeparators(takeString(obs_frontend_get_last_recording()));
}

QString probePath()
{
    auto lib = QString::fromUtf8(obs_get_module_binary_path(obs_current_module()));
    return QFileInfo(lib).dir().absoluteFilePath("takecheck-probe.exe");
}

void prepare(QProcess &process)
{
    // Use the libraries from this running OBS, not the user's FFmpeg PATH.
    auto bin = QCoreApplication::applicationDirPath();
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("PATH", QDir::toNativeSeparators(bin) + ";" + env.value("SystemRoot") + "\\System32");
    process.setProcessEnvironment(env);
    process.setWorkingDirectory(bin);
}

qint64 available(const QString &dir)
{
    QStorageInfo disk(dir);
    return disk.isValid() && disk.isReady() ? disk.bytesAvailable() : -1;
}

using Output = std::unique_ptr<obs_output_t, decltype(&obs_output_release)>;

Input describe(obs_source_t *s)
{
    Input result;
    result.name = QString::fromUtf8(obs_source_get_name(s));
    result.mix = obs_source_get_audio_mixers(s);
    result.muted = obs_source_muted(s) || obs_source_get_volume(s) <= 0 || !obs_source_enabled(s);
    // OBS 33 split monitoring from output routing. The mix mask is authoritative there.
    result.monitorOnly = obs_get_version() < MAKE_SEMANTIC_VERSION(33, 0, 0) &&
                         obs_source_get_monitoring_type(s) == OBS_MONITORING_TYPE_MONITOR_ONLY;
    return result;
}

class Meter {
    obs_source_t *source;
    obs_volmeter_t *meter;
    std::atomic<float> peak{-120};
    Input state;

    static void update(void *ptr, const float *, const float *levels, const float *)
    {
        auto &value = static_cast<Meter *>(ptr)->peak;
        for (int i = 0; i < MAX_AUDIO_CHANNELS; ++i) {
            float old = value.load(std::memory_order_relaxed);
            while (std::isfinite(levels[i]) && levels[i] > old &&
                   !value.compare_exchange_weak(old, levels[i], std::memory_order_relaxed)) {}
        }
    }

public:
    explicit Meter(obs_source_t *s) :
        source(obs_source_get_ref(s)), meter(obs_volmeter_create(OBS_FADER_LOG)), state(describe(s))
    {
        if (meter && obs_volmeter_attach_source(meter, source)) obs_volmeter_add_callback(meter, update, this);
        else state.changed = true;
    }
    ~Meter()
    {
        if (meter) {
            obs_volmeter_remove_callback(meter, update, this);
            obs_volmeter_destroy(meter);
        }
        obs_source_release(source);
    }
    bool matches(obs_source_t *s) const { return source == s; }
    Input read(bool monitor = false)
    {
        auto now = describe(source);
        now.recent = peak.exchange(-120, std::memory_order_relaxed);
        if (monitor) return now;
        state.changed |= obs_source_removed(source) || !obs_source_active(source) ||
                         now.muted != state.muted || now.monitorOnly != state.monitorOnly || now.mix != state.mix;
        state.recent = now.recent;
        state.peak = std::max(state.peak, now.recent);
        return state;
    }
};

enum class Phase { Idle, Starting, Recording, Stopping, Probing, Shutdown };

class Controller final : public QObject {
    QPointer<Panel> panel;
    QTimer tick;
    QTimer monitorTick;
    QElapsedTimer monitorAge;
    QString sceneName, format;
    QElapsedTimer age;
    QProcess worker;
    QProcess *player = nullptr;
    Phase phase = Phase::Idle;
    bool requesting = false, witnessed = false, cancelled = false;
    QElapsedTimer externalStart;
    QString file;
    Output output{nullptr, obs_output_release};
    std::vector<std::unique_ptr<Meter>> meters;
    Run run;

    void transition(Phase next)
    {
        phase = next;
        age.start();
        if (phase == Phase::Idle || phase == Phase::Shutdown) tick.stop();
        else tick.start();
    }

    void reset()
    {
        transition(Phase::Idle);
        meters.clear();
        output.reset();
        run = {};
        file.clear();
        cancelled = witnessed = false;
    }

    void fail(const QString &message)
    {
        reset();
        panel->problem(message);
    }

    void begin()
    {
        if (phase != Phase::Idle) return;
        meters.clear();
        monitorAge.invalidate();
        Output current(obs_frontend_get_recording_output(), obs_output_release);
        if ((externalStart.isValid() && externalStart.elapsed() < 20000) ||
            obs_frontend_recording_active() || (current && obs_output_active(current.get()))) {
            fail("OBS is already recording or starting. Finish that recording before running a test.");
            return;
        }
        if (obs_frontend_streaming_active() || obs_frontend_replay_buffer_active()) {
            fail("Stop streaming and the replay buffer before testing. TakeCheck won't interrupt them.");
            return;
        }
        if (!QFileInfo(probePath()).isFile()) {
            fail("The analyzer is missing. Install both TakeCheck files in the same plugin folder.");
            return;
        }
        auto *cfg = obs_frontend_get_profile_config();
        if (!cfg) { fail("Open a recording profile in OBS first."); return; }
        auto option = [cfg](const char *section, const char *key) {
            return QString::fromUtf8(config_get_string(cfg, section, key));
        };
        const bool advanced = option("Output", "Mode") == "Advanced";
        if ((advanced && option("AdvOut", "RecType") != "Standard") ||
            (!advanced && option("SimpleOutput", "RecQuality") == "Lossless")) {
            fail("Use Standard recording or Simple output with a lossy preset. Custom FFmpeg output is unsupported.");
            return;
        }
        if (config_get_bool(cfg, "Output", "OverwriteIfExists")) {
            fail("Turn off Overwrite if file exists in Settings → Advanced → Recording to protect existing clips.");
            return;
        }
        if (advanced && config_get_bool(cfg, "AdvOut", "RecSplitFile")) {
            fail("Disable automatic file splitting in Settings → Output → Recording before running a test.");
            return;
        }
        const auto dir = takeString(obs_frontend_get_current_record_output_path());
        if (!QFileInfo(dir).isDir()) {
            fail("Set an existing recording folder in Settings → Output.");
            return;
        }
        const auto free = available(dir);
        if (free >= 0 && free < 500'000'000) {
            fail("Less than 500 MB available. Free up space on the recording drive and retry.");
            return;
        }
        run = {};
        run.live = true;
        panel->busy("Starting OBS…", "Waiting for a new recording.", false);
        transition(Phase::Starting);
        // Only accept the synchronous STARTING event from this frontend call.
        requesting = true;
        obs_frontend_recording_start();
        requesting = false;
        if (phase == Phase::Starting && !witnessed)
            fail("OBS declined the test. Close any settings windows and try again.");
    }

    void attachMeters()
    {
        // Keep existing callbacks and their pending peaks across scene refreshes.
        std::vector<obs_source_t *> active;
        obs_enum_sources([](void *opaque, obs_source_t *s) {
            if ((obs_source_get_output_flags(s) & OBS_SOURCE_AUDIO) && obs_source_active(s) && obs_source_audio_active(s))
                if (auto *ref = obs_source_get_ref(s))
                    static_cast<std::vector<obs_source_t *> *>(opaque)->push_back(ref);
            return true;
        }, &active);
        decltype(meters) next;
        for (auto *source : active) {
            auto it = std::find_if(meters.begin(), meters.end(), [source](const auto &m) {
                return m && m->matches(source);
            });
            next.push_back(it == meters.end() ? std::make_unique<Meter>(source) : std::move(*it));
            obs_source_release(source);
        }
        meters.swap(next);
    }

    void updateMonitor()
    {
        if (phase != Phase::Idle || !panel) return;
        if (!panel->monitoring()) {
            meters.clear();
            monitorAge.invalidate();
            return;
        }
        if (!monitorAge.isValid() || monitorAge.elapsed() > 1500) {
            attachMeters();
            monitorAge.start();
            auto *scene = obs_frontend_get_current_scene();
            sceneName = scene ? QString::fromUtf8(obs_source_get_name(scene)) : "No active scene";
            if (scene) obs_source_release(scene);
            obs_video_info video{};
            if (obs_get_video_info(&video) && video.fps_den) {
                format = QString("%1 × %2   /   %3 fps").arg(video.output_width).arg(video.output_height)
                              .arg(double(video.fps_num) / video.fps_den, 0, 'g', 4);
            }
        }
        panel->monitor(readMeters(true), sceneName, format);
    }

    QList<Input> readMeters(bool monitor = false)
    {
        QList<Input> result;
        for (auto &m : meters) result.append(m->read(monitor));
        return result;
    }

    void started()
    {
        if (phase != Phase::Starting || !witnessed) return;
        file = lastFile();
        output.reset(obs_frontend_get_recording_output());
        if (!output || file.isEmpty() || !obs_frontend_recording_active()) {
            fail("Can't identify this recording. Check OBS and stop it manually if needed.");
            return;
        }
        for (size_t i = 0; i < MAX_AUDIO_MIXES; ++i) {
            auto *encoder = obs_output_get_audio_encoder(output.get(), i);
            if (!encoder) break;
            auto id = obs_encoder_get_mixer_index(encoder);
            if (id < MAX_AUDIO_MIXES && !run.tracks.contains(int(id + 1))) run.tracks.append(int(id + 1));
        }
        attachMeters();
        transition(Phase::Recording);
        panel->busy("Recording", "Make sound and move on screen.", true);
        panel->progress(0, readMeters());
    }

    void stopTest()
    {
        if (phase != Phase::Recording) return;
        Output now(obs_frontend_get_recording_output(), obs_output_release);
        if (!obs_frontend_recording_active() || now.get() != output.get() || file != lastFile()) {
            fail("Recording ownership changed. TakeCheck did not stop OBS. Check the recording controls.");
            return;
        }
        stopping();
        obs_frontend_recording_stop();
    }

    void stopping()
    {
        if (phase != Phase::Recording) return;
        run.sources = readMeters();
        meters.clear();
        transition(Phase::Stopping);
        panel->busy("Saving the clip…", "Waiting for OBS to finish writing.", false);
    }

    void stopped()
    {
        if (phase == Phase::Starting) {
            fail("OBS stopped before the test began. Check the encoder settings.");
            return;
        }
        if (phase == Phase::Recording) { run.changed = true; stopping(); }
        if (phase != Phase::Stopping) return;
        output.reset();
        if (cancelled) { reset(); panel->ready(); return; }
        if (file != lastFile()) {
            fail("The recording path changed. Check the saved file manually.");
            return;
        }
        run.freeBytes = available(QFileInfo(file).absolutePath());
        analyze(file);
    }

    void analyze(const QString &path)
    {
        if (!QFileInfo(path).isFile()) {
            fail("The saved clip is unavailable. Check your recording folder and try Check file.");
            return;
        }
        file = path;
        meters.clear();
        monitorAge.invalidate();
        panel->busy("Inspecting the file…", "Decoding video and measuring each audio track.", true);
        transition(Phase::Probing);
        prepare(worker);
        worker.start(probePath(), {"--inspect", path}, QIODevice::ReadOnly);
    }

    void stopPlayback(QString message = {})
    {
        if (player) {
            auto *p = player;
            player = nullptr;
            p->disconnect(this);
            if (p->state() == QProcess::NotRunning) {
                p->deleteLater();
            } else {
                // Termination is asynchronous on Windows. The old player must finish
                // without clearing the new player's cursor during a seek.
                connect(p, &QProcess::finished, p, &QObject::deleteLater);
                p->kill();
            }
        }
        if (panel) panel->playbackEnded(message);
    }

    void listen(const QString &path, int index, int offset)
    {
        if (!index) { stopPlayback(); return; }
        if (phase != Phase::Idle || obs_frontend_recording_active() ||
            obs_frontend_streaming_active() || obs_frontend_replay_buffer_active()) {
            stopPlayback("Stop recording, streaming and the replay buffer before listening.");
            return;
        }
        player = new QProcess(this);
        prepare(*player);
        const QString error = "Preview unavailable. Check your Windows output device and the saved file.";
        connect(player, &QProcess::finished, this, [this, error](int code, QProcess::ExitStatus status) {
            stopPlayback(code || status != QProcess::NormalExit ? error : QString{});
        });
        connect(player, &QProcess::errorOccurred, this, [this, error](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) stopPlayback(error);
        });
        QTimer::singleShot(30000, player, [this, error, current = player] {
            if (player == current) stopPlayback(error);
        });
        connect(player, &QProcess::readyReadStandardOutput, this, [this] {
            if (player && player->readAllStandardOutput().contains("playing")) panel->playbackStarted();
        });
        player->start(probePath(), {"--listen", QString::number(index), path, QString::number(offset)}, QIODevice::ReadOnly);
    }

    void done(int code, QProcess::ExitStatus status)
    {
        if (phase != Phase::Probing) return;
        auto raw = worker.readAllStandardOutput();
        worker.readAllStandardError();
        if (cancelled) { reset(); panel->ready(); return; }
        auto data = QJsonDocument::fromJson(raw).object();
        if (status != QProcess::NormalExit || code != 0 || data["schema"].toInt() != 1) {
            fail(data["error"].toString("Analysis failed. Verify the plugin installation and recording format."));
            return;
        }
        panel->showReport(evaluate(data, run), file);
        reset();
    }

    void cancelTest()
    {
        if (phase == Phase::Recording) {
            cancelled = true;
            stopTest();
        } else if (phase == Phase::Probing) {
            cancelled = true;
            worker.kill();
        }
    }

    void update()
    {
        auto elapsed = age.elapsed();
        if (phase == Phase::Recording) {
            if (elapsed >= 10000) stopTest();
            else panel->progress(int(elapsed), readMeters());
        } else if (phase == Phase::Probing && elapsed > 60000) {
            fail("Analysis exceeded one minute. Try a shorter or lower resolution clip.");
            worker.kill();
        } else if ((phase == Phase::Starting || phase == Phase::Stopping) && elapsed > 20000) {
            fail("OBS did not confirm the recording state. Check OBS and stop any pending test manually.");
        }
    }

public:
    Controller()
    {
        tick.setInterval(50);
        monitorTick.setInterval(50);
        connect(&monitorTick, &QTimer::timeout, this, &Controller::updateMonitor);
        connect(&tick, &QTimer::timeout, this, &Controller::update);
        connect(&worker, &QProcess::finished, this, &Controller::done);
        connect(&worker, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (phase == Phase::Probing && error == QProcess::FailedToStart)
                fail("Can't start takecheck-probe.exe. Reinstall both files and restart OBS.");
        });
    }

    void open()
    {
        if (phase == Phase::Shutdown) return;
        if (!panel) {
            panel = new Panel(static_cast<QWidget *>(obs_frontend_get_main_window()));
            panel->start = [this] { begin(); };
            panel->cancel = [this] { cancelTest(); };
            panel->listen = [this](QString path, int index, int offset) { listen(path, index, offset); };
            connect(panel, &QDialog::finished, this, [this] {
                monitorTick.stop();
                if (phase == Phase::Idle) meters.clear();
                monitorAge.invalidate();
            });
            panel->inspect = [this](QString path) {
                if (phase == Phase::Idle) { run = {}; analyze(path); }
            };
        }
        panel->showNormal();
        monitorTick.start();
        updateMonitor();
        panel->raise();
        panel->activateWindow();
    }

    void shutdown()
    {
        if (phase == Phase::Shutdown) return;
        transition(Phase::Shutdown);
        monitorTick.stop();
        stopPlayback();
        for (auto *p : findChildren<QProcess *>())
            if (p->state() != QProcess::NotRunning) p->waitForFinished(2000);
        meters.clear();
        output.reset();
        if (worker.state() != QProcess::NotRunning) {
            worker.kill();
            worker.waitForFinished(2000);
        }
        delete panel.data();
    }

    void handle(obs_frontend_event event)
    {
        if (phase == Phase::Shutdown) return;
        switch (event) {
        case OBS_FRONTEND_EVENT_STREAMING_STARTING:
        case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTING:
            stopPlayback();
            break;
        case OBS_FRONTEND_EVENT_RECORDING_STARTING:
            stopPlayback();
            if (requesting && phase == Phase::Starting && !witnessed) witnessed = true;
            else {
                externalStart.start();
                if (phase == Phase::Starting || phase == Phase::Recording || phase == Phase::Stopping)
                    fail("Another recording started. TakeCheck will not stop it.");
            }
            break;
        case OBS_FRONTEND_EVENT_RECORDING_STARTED:
            externalStart.invalidate();
            started();
            break;
        case OBS_FRONTEND_EVENT_RECORDING_STOPPING:
            if (phase == Phase::Recording) run.changed = true;
            stopping();
            break;
        case OBS_FRONTEND_EVENT_RECORDING_STOPPED:
            externalStart.invalidate();
            stopped();
            break;
        case OBS_FRONTEND_EVENT_SCENE_CHANGED:
        case OBS_FRONTEND_EVENT_RECORDING_PAUSED:
            if (phase == Phase::Recording) run.changed = true;
            break;
        case OBS_FRONTEND_EVENT_SCRIPTING_SHUTDOWN:
        case OBS_FRONTEND_EVENT_EXIT:
            shutdown();
            break;
        default: break;
        }
    }
};

Controller *controller;
void eventReceived(obs_frontend_event event, void *ptr)
{
    static_cast<Controller *>(ptr)->handle(event);
}
} // namespace

bool obs_module_load()
{
    auto *action = static_cast<QAction *>(obs_frontend_add_tools_menu_qaction("TakeCheck"));
    if (!action) return false;
    controller = new Controller;
    QObject::connect(action, &QAction::triggered, controller, &Controller::open);
    obs_frontend_add_event_callback(eventReceived, controller);
    blog(LOG_INFO, "[TakeCheck] v" TC_VERSION " loaded");
    return true;
}

void obs_module_unload()
{
    if (!controller) return;
    obs_frontend_remove_event_callback(eventReceived, controller);
    controller->shutdown();
    delete controller;
    controller = nullptr;
}
