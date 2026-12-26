// SPDX-License-Identifier: GPL-2.0-or-later
// Test-only OBS module. Never install this in a real profile or include it in a release.
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QUrl>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QWidget>

OBS_DECLARE_MODULE()

namespace {
QString root;
QWidget *mainWindow;
QPointer<QWidget> panel;
QPushButton *run;
QTimer *timer, *frameTimer;
int step;
QElapsedTimer age;
bool capture;
bool sixTracks;
constexpr auto primaryMic = "Studio microphone • Broadcast condenser (USB Audio Device 2)";
constexpr auto guestMic = "Studio microphone • Interview guest (USB Audio Device 3)";

bool clearInputNames()
{
    QString primary, guest;
    for (auto *label : panel->findChildren<QLabel *>("sourceName")) {
        const auto siblings = label->parentWidget()->findChildren<QLabel *>(QString{}, Qt::FindDirectChildrenOnly);
        for (auto *other : siblings) {
            if (other != label && other->isVisible() && label->geometry().intersects(other->geometry()))
                return false;
        }
        auto font = label->font();
        for (const auto &line : label->text().split('\n')) {
            if (QFontMetrics(font, label).horizontalAdvance(line) > label->contentsRect().width()) return false;
            font.setPixelSize(12);
            font.setWeight(QFont::Normal);
        }
        if (label->accessibleName() == primaryMic) primary = label->text();
        if (label->accessibleName() == guestMic) guest = label->text();
    }
    return !primary.isEmpty() && !guest.isEmpty() && primary != guest;
}

void saveFrame()
{
    if (!panel || (step != 1 && step != 2 && step != 3 && step != 5 && step != 12 && step != 14)) return;
    static int sequence = 0;
    const auto name = QString("/frames/%1-%2.png").arg(step).arg(sequence++, 4, 10, QChar('0'));
    panel->grab().save(root + name);
}

void logLine(QString line)
{
    QFile file(root + "/host.txt");
    if (!file.open(QIODevice::Append)) return;
    file.write((line + "\n").toUtf8());
    blog(LOG_INFO, "[tc-test] %s", line.toUtf8().constData());
}

void finish(QString result)
{
    timer->stop();
    // Closing OBS processes more events. Stop the independent capture timer
    // before the plugin panel and its children are torn down.
    if (frameTimer) frameTimer->stop();
    panel.clear();
    logLine(result);
    mainWindow->close();
}

void snapshot(QString name)
{
    QStringList text;
    for (auto *w : panel->findChildren<QLabel *>())
        if (!w->text().isEmpty()) text << w->text();
    auto *scroll = panel->findChild<QScrollArea *>();
    if (scroll) logLine(name + " overflow=" + QString::number(scroll->verticalScrollBar()->maximum()));
    panel->grab().save(root + "/" + name + ".png");
    QFile file(root + "/" + name + ".txt");
    if (!file.open(QIODevice::WriteOnly)) return;
    file.write(text.join("\n").toUtf8());
}

void addMedia(obs_scene_t *scene, const char *name, const char *file, int mask)
{
    auto *settings = obs_data_create();
    obs_data_set_string(settings, "local_file", (root + "/" + file).toUtf8().constData());
    obs_data_set_bool(settings, "looping", true);
    obs_data_set_bool(settings, "is_local_file", true);
    auto *source = obs_source_create("ffmpeg_source", name, settings, nullptr);
    obs_data_release(settings);
    if (!source) return;
    obs_source_set_audio_mixers(source, mask);
    obs_scene_add(scene, source);
    obs_source_release(source);
}

void next()
{
    logLine("Finished step " + QString::number(step));
    ++step;
    age.restart();
}

void dropFile(QString file)
{
    QMimeData data;
    data.setUrls({QUrl::fromLocalFile(root + "/" + file)});
    QDragEnterEvent enter(QPoint(2, 2), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(panel, &enter);
    QDropEvent drop(QPointF(2, 2), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(panel, &drop);
}

void poll()
{
    auto ms = age.elapsed();
    if (ms > 35000) { finish("FAIL: timeout at " + QString::number(step)); return; }
    if (step == 0) {
        if (ms < 2000) return;
        for (auto *a : mainWindow->findChildren<QAction *>()) {
            if (a->text() == "TakeCheck") { a->trigger(); break; }
        }
        panel = mainWindow->findChild<QWidget *>("takecheckPanel");
        if (!panel) { finish("FAIL: missing Tools entry"); return; }
        run = panel->findChild<QPushButton *>("run");
        if (const int width = qEnvironmentVariableIntValue("TC_WIDTH"); width > 0) panel->resize(width, panel->height());
        next();
        return;
    }
    if (!panel) { finish("FAIL: panel closed during test"); return; }
    const auto title = panel->findChild<QLabel *>("headline")->text();
    // The title can change one event-loop turn before the new widgets are laid out.
    auto *wave = panel->findChild<QWidget *>("wave1");
    const bool ready = run->text() == "Run new test" && wave && wave->isVisible() && wave->width() > 100;
    if (title == "Check incomplete" && step != 9 && step != 10) {
        snapshot("failure");
        finish("FAIL: unexpected error at " + QString::number(step));
        return;
    }
    switch (step) {
    case 1:
        if (ms < (capture ? 2400 : 500)) return;
        snapshot("ready");
        if (sixTracks && !clearInputNames()) { finish("FAIL: indistinct live input labels"); return; }
        run->click();
        next();
        break;
    case 2:
        if (ms < 4000) return;
        snapshot("live");
        next();
        break;
    case 3:
        if (!ready) return;
        snapshot("good");
        if (title != "Test passed") { finish("FAIL: clean capture"); return; }
        if (qEnvironmentVariableIsSet("TC_QUICK")) { finish("PASS"); return; }
        {
            auto *source = obs_get_source_by_name(sixTracks ? primaryMic : "Studio microphone");
            if (!source) { finish("FAIL: test microphone unavailable"); return; }
            obs_source_set_muted(source, true);
            obs_source_release(source);
        }
        next();
        break;
    case 4:
        if (ms < 700) return;
        run->click();
        next();
        break;
    case 5:
        if (!ready) return;
        snapshot("muted");
        if (title == "Test passed") { finish("FAIL: muted input passed"); return; }
        if (sixTracks) {
            if (title != "Track 3 is silent" || !panel->findChild<QWidget *>("wave6")) {
                finish("FAIL: six-track routing");
                return;
            }
            panel->resize(608, 556);
            step = 17;
            age.restart();
            return;
        }
        if (auto *silent = panel->findChild<QPushButton *>("play2")) {
            silent->click();
            step = 12;
            age.restart();
            return;
        }
        run->click();
        next();
        break;
    case 6:
        if (ms < 1800 || !obs_frontend_recording_active() || !run->isEnabled()) return;
        run->click();
        next();
        break;
    case 7:
        if (title != "Recording test" || obs_frontend_recording_active()) return;
        snapshot("cancelled");
        obs_frontend_recording_start();
        next();
        break;
    case 8:
        if (ms < 900 || !obs_frontend_recording_active()) return;
        run->click();
        next();
        break;
    case 9:
        if (ms < 11000) return;
        snapshot("guard");
        if (title != "Check incomplete" || !obs_frontend_recording_active()) {
            finish("FAIL: user recording guard");
            return;
        }
        obs_frontend_recording_stop();
        next();
        break;
    case 10:
        if (ms < 800 || obs_frontend_recording_active()) return;
        {
            auto *source = obs_get_source_by_name("Studio microphone");
            obs_source_set_muted(source, false);
            obs_source_set_audio_mixers(source, 2);
            obs_source_release(source);
        }
        run->click();
        next();
        break;
    case 11:
        if (!ready) return;
        snapshot("unrouted");
        if (title != "Recording issue found" && title != "Track 3 is silent" && !title.contains("isn't routed")) {
            finish("FAIL: missing routing");
            return;
        }
        dropFile("game.mkv");
        step = 13;
        age.restart();
        break;
    case 13:
        if (!ready || ms < 800) return;
        snapshot("saved");
        if (title != "Sample passed") { finish("FAIL: saved file check"); return; }
        logLine("PASS: file drop");
        if (QFile::exists(root + "/TakeCheck-demo.mkv")) {
            dropFile("TakeCheck-demo.mkv");
            step = 15;
            age.restart();
            return;
        }
        finish("PASS");
        break;
    case 15:
        if (!ready || ms < 800) return;
        snapshot("demo");
        if (title != "Track 2 is silent") { finish("FAIL: demo result"); return; }
        logLine("PASS: two-track demo");
        if (auto *back = panel->findChild<QPushButton *>("monitor")) back->click();
        next();
        break;
    case 16:
        if (ms < 600) return;
        snapshot("return");
        if (title != "Recording test" || !panel->findChild<QWidget *>("monitor")->isHidden()) {
            finish("FAIL: return to live inputs");
            return;
        }
        finish("PASS");
        break;
    case 17:
        if (ms < 650) return;
        snapshot("resized");
        if (auto *file = panel->findChild<QLabel *>("context");
            !file || !file->text().endsWith(".mkv") || file->fontMetrics().horizontalAdvance(file->text()) > file->width()) {
            finish("FAIL: clipped filename after resize");
            return;
        }
        if (auto *scroll = panel->findChild<QScrollArea *>())
            scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
        next();
        break;
    case 18:
        if (ms < 500) return;
        snapshot("bottom");
        if (!clearInputNames()) { finish("FAIL: indistinct input labels in report"); return; }
        logLine("PASS: six tracks, distinct labels and narrow window");
        dropFile("game.mkv");
        step = 13;
        age.restart();
        break;
    case 12:
        if (ms < 1200) return;
        snapshot("listen");
        if (auto *silent = panel->findChild<QPushButton *>("play2"); silent && silent->accessibleName() == "Stop playback") {
            silent->click();
            logLine("PASS: preview playing and stopped");
        } else {
            finish("FAIL: preview did not start");
            return;
        }
        if (auto *silentWave = panel->findChild<QWidget *>("wave2")) {
            QPointF point(silentWave->width() * 0.55, silentWave->height() / 2.0);
            QMouseEvent click(QEvent::MouseButtonPress, point, silentWave->mapToGlobal(point),
                              Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(silentWave, &click);
        } else {
            finish("FAIL: missing waveform");
            return;
        }
        step = 14;
        age.restart();
        break;
    case 14:
        if (ms < 900) return;
        snapshot("seek");
        if (auto *silent = panel->findChild<QPushButton *>("play2"); silent && silent->accessibleName() == "Stop playback") {
            auto *clock = panel->findChild<QLabel *>("timecode");
            if (!clock || clock->text() < "00:05.0" || clock->text() > "00:09.0") {
                finish("FAIL: cursor time");
                return;
            }
            silent->click();
            logLine("PASS: seek and stop");
        } else { finish("FAIL: seek playback"); return; }
        run->click();
        step = 6;
        age.restart();
        break;
    }
}

void event(obs_frontend_event e, void *)
{
    if (e != OBS_FRONTEND_EVENT_FINISHED_LOADING) return;
    mainWindow = static_cast<QWidget *>(obs_frontend_get_main_window());
    timer = new QTimer(mainWindow);
    capture = qEnvironmentVariableIsSet("TC_FRAMES");
    if (capture) {
        frameTimer = new QTimer(timer);
        QObject::connect(frameTimer, &QTimer::timeout, timer, saveFrame);
        frameTimer->start(83);
    }
    QObject::connect(timer, &QTimer::timeout, mainWindow, poll);
    auto *source = obs_frontend_get_current_scene();
    auto *scene = obs_scene_from_source(source);
    if (!scene || obs_scene_find_source(scene, "Game capture")) { finish("FAIL: expected fresh scene"); return; }
    addMedia(scene, "Game capture", "game.mkv", 1);
    sixTracks = qEnvironmentVariableIsSet("TC_SIX_TRACKS");
    if (sixTracks) {
        addMedia(scene, primaryMic, "mic.wav", 4);
        addMedia(scene, guestMic, "mic.wav", 2);
        addMedia(scene, "Discord — Headphones (Realtek USB 2.0 Audio)", "mic.wav", 8);
        addMedia(scene, "Music player", "mic.wav", 16);
        addMedia(scene, "Game capture • Clean feed", "mic.wav", 32);
    } else {
        addMedia(scene, "Studio microphone", "mic.wav", qEnvironmentVariableIsSet("TC_SIMPLE") ? 1 : 4);
    }
    obs_source_release(source);
    age.start();
    timer->start(200);
    logLine("Started");
}
} // namespace

bool obs_module_load()
{
    root = qEnvironmentVariable("TC_FIXTURE");
    if (root.isEmpty() || !QFile::exists(root + "/game.mkv") || !QFile::exists(root + "/mic.wav") ||
        !QCoreApplication::arguments().contains("--portable")) return false;
    obs_frontend_add_event_callback(event, nullptr);
    return true;
}
