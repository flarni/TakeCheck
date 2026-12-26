// SPDX-License-Identifier: GPL-2.0-or-later
// Test-only OBS module. Never install this in a real profile or include it in a release.
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QUrl>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QWidget>

OBS_DECLARE_MODULE()

namespace {
QString root;
QWidget *mainWindow, *panel;
QPushButton *run;
QTimer *timer;
int step;
QElapsedTimer age;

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
        next();
        return;
    }
    const auto title = panel->findChild<QLabel *>("headline")->text();
    const bool ready = run->text() == "Run new test";
    if (title == "Check incomplete" && step != 9 && step != 10) {
        snapshot("failure");
        finish("FAIL: unexpected error at " + QString::number(step));
        return;
    }
    switch (step) {
    case 1:
        if (ms < 500) return;
        snapshot("ready");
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
            auto *source = obs_get_source_by_name("Studio microphone");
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
        if (title != "Check before you record" || obs_frontend_recording_active()) return;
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
        if (title != "Recording issue found") { finish("FAIL: missing routing"); return; }
        {
            QMimeData data;
            data.setUrls({QUrl::fromLocalFile(root + "/game.mkv")});
            QDragEnterEvent enter(QPoint(2, 2), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(panel, &enter);
            QDropEvent drop(QPointF(2, 2), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(panel, &drop);
        }
        step = 13;
        age.restart();
        break;
    case 13:
        if (!ready) return;
        snapshot("saved");
        if (title != "Sample passed") { finish("FAIL: saved file check"); return; }
        logLine("PASS: file drop");
        finish("PASS");
        break;
    case 12:
        if (ms < 1200) return;
        snapshot("listen");
        if (auto *silent = panel->findChild<QPushButton *>("play2"); silent && silent->text() == "Stop") {
            silent->click();
            logLine("PASS: preview playing and stopped");
        } else {
            finish("FAIL: preview did not start");
            return;
        }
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
    QObject::connect(timer, &QTimer::timeout, mainWindow, poll);
    auto *source = obs_frontend_get_current_scene();
    auto *scene = obs_scene_from_source(source);
    if (!scene || obs_scene_find_source(scene, "Game capture")) { finish("FAIL: expected fresh scene"); return; }
    addMedia(scene, "Game capture", "game.mkv", 1);
    addMedia(scene, "Studio microphone", "mic.wav", qEnvironmentVariableIsSet("TC_SIMPLE") ? 1 : 4);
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
