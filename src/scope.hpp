// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QWidget>
#include <QImage>
#include <QIcon>
#include <functional>
#include "report.hpp"

namespace tc {
namespace ui {
inline constexpr auto paper = "#edf0f6", secondary = "#c0c5d2", muted = "#a0a9be";
inline constexpr auto audio = "#86baff", error = "#ff9196", warning = "#efc16b", success = "#91d4ae";
inline constexpr auto ground = "#1d1f26", well = "#13141a", surface = "#272a33", edge = "#3c404d";
QIcon icon(QString name, QString color = secondary);
void fonts();
QString timecode(double seconds);
QString level(double db);
QString color(Level level);
} // namespace ui

class Scope final : public QWidget {
public:
    enum Mode { Scale, Meter, Ruler, Waveform, Filmstrip };
    Scope(Mode mode, double span, QWidget *parent = nullptr);
    void setWaveform(const Row &row);
    void setFrames(const Report &report);
    void sample(double time, double signal);
    void setCursorTime(double seconds);
    double setLevel(double current);
    std::function<void(int ms)> seek;
protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *) override;
private:
    Mode mode;
    double span, duration = 0, cursorTime = -1, hover = -1, aspect = 1;
    double db = -120, hold = -120;
    QString tint = ui::audio;
    QByteArray envelope;
    QList<QImage> frames;
    int position(double seconds) const;
    void drawRuler(QPainter &p);
    void drawMeter(QPainter &p);
    void drawWaveform(QPainter &p);
    void drawFilmstrip(QPainter &p);
};
} // namespace tc
