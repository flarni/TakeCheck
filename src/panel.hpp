// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "report.hpp"
#include <QDialog>
#include <QPointer>
#include <functional>
class QLabel;
class QPushButton;
class QVBoxLayout;
class QScrollArea;
class QProgressBar;

namespace tc {
class Panel final : public QDialog {
public:
    explicit Panel(QWidget *parent);
    std::function<void()> start, cancel;
    std::function<void(QString)> inspect;
    std::function<void(QString, int)> listen;
    void playbackEnded(QString message = {});
    void ready();
    void busy(QString title, QString detail, bool canCancel);
    void progress(int ms, const QList<Input> &inputs);
    void problem(QString message);
    void showReport(Report report, QString file);
    void reject() override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
private:
    void banner(QString title, QString sub, QString color, QString icon);
    void clear();
    void actions(bool pending, bool canCancel = false);
    void section(QString title);
    void item(QString name, QString detail, QString tag, QString color, QString icon, double peak = -121, int preview = 0);
    QVBoxLayout *list;
    QScrollArea *scroll;
    QLabel *headline, *subtitle, *symbol, *note;
    QProgressBar *bar;
    QPushButton *primary, *browse, *copy, *folder;
    QPointer<QPushButton> activePreview;
    QString results, location;
    bool running = false;
    int second = -1;
};
} // namespace tc
