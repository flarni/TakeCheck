// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "report.hpp"
#include <QDialog>
#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>
#include <functional>
class QLabel;
class QPushButton;
class QVBoxLayout;
class QScrollArea;
class QProgressBar;

namespace tc {
class Scope;
class FittedLabel;
class Panel final : public QDialog {
public:
    explicit Panel(QWidget *parent);
    std::function<void()> start, cancel;
    std::function<void(QString)> inspect;
    std::function<void(QString, int, int)> listen;
    void playbackStarted();
    void playbackEnded(QString message = {});
    void ready();
    void busy(QString title, QString detail, bool canCancel);
    void monitor(const QList<Input> &inputs, const QString &scene, const QString &format);
    bool monitoring() const { return standby && isVisible(); }
    void progress(int ms, const QList<Input> &inputs);
    void problem(QString message);
    void showReport(Report report, QString file);
    void reject() override;
    void dragEnterEvent(QDragEnterEvent *) override;
    void dropEvent(QDropEvent *) override;
private:
    void banner(QString title, QString sub, QString color = {});
    void clear();
    void actions(bool pending, bool canCancel = false);
    void fitContent();
    void row(QString title, QString detail, QString tag, QString color, QString icon);
    void track(const Row &r, double duration, const Report &report);
    void ruler(QString name, double duration, bool meter);
    void liveRows(const QList<Input> &inputs, bool meter, const QString &format = {});
    void play(QPushButton *, int index, int offset, QString name, bool restart);
    void setHint(QString text);
    void setTime(double time, bool cursor);
    QVBoxLayout *list;
    QScrollArea *scroll;
    QLabel *headline, *subtitle, *clock, *note;
    FittedLabel *context;
    QProgressBar *bar;
    QPushButton *primary, *browse, *copy, *folder, *back;
    QPointer<QPushButton> activePreview;
    struct LiveLane { Scope *graph; QLabel *value; QLabel *state; };
    QList<LiveLane> lanes;
    QList<Scope *> timeline;
    QTimer playback;
    QElapsedTimer since;
    int offsetMs = 0, lastFit = 0, preferredHeight = 0;
    double length = 0;
    QString results, location, hint, configuration;
    bool running = false, standby = false;
};
} // namespace tc
