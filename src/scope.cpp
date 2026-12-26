// SPDX-License-Identifier: GPL-2.0-or-later
#include "scope.hpp"
#include <QFile>
#include <QFontDatabase>
#include <QHash>
#include <QMouseEvent>
#include <QPainter>
#include <QtSvg/QSvgRenderer>
#include <algorithm>
#include <cmath>

namespace tc {
namespace ui {
void fonts()
{
    static bool loaded = false;
    if (loaded) return;
    loaded = true;
    for (auto face : {"IBMPlexSans-Regular", "IBMPlexSans-Medium", "IBMPlexSans-SemiBold", "IBMPlexMono-Regular"})
        QFontDatabase::addApplicationFont(QString(":/takecheck/plex/%1.ttf").arg(face));
}

QIcon icon(QString name, QString color)
{
    static QHash<QString, QIcon> cache;
    auto key = name + color;
    if (cache.contains(key)) return cache.value(key);
    QFile file(":/takecheck/lucide/" + name + ".svg");
    if (!file.open(QIODevice::ReadOnly)) return {};
    auto bytes = file.readAll().replace("currentColor", color.toLatin1()).replace("stroke-width=\"2\"", "stroke-width=\"1.8\"");
    QSvgRenderer renderer(bytes);
    QIcon result;
    for (int size : {16, 18, 20, 24, 32, 36, 40, 48, 64}) {
        QPixmap pix(size, size);
        pix.fill(Qt::transparent);
        QPainter p(&pix);
        renderer.render(&p);
        p.end();
        result.addPixmap(pix);
    }
    cache.insert(key, result);
    return result;
}

QString timecode(double seconds)
{
    int ds = int(std::round(std::clamp(seconds, 0.0, 3600.0) * 10));
    return QString("%1:%2.%3").arg(ds / 600, 2, 10, QChar('0')).arg(ds / 10 % 60, 2, 10, QChar('0')).arg(ds % 10);
}

QString level(double db)
{
    return db <= -100 ? QString::fromUtf8("−∞") : QString::number(db, 'f', 1);
}

QString color(Level l)
{
    return l == Level::Problem ? error : l == Level::Review ? warning : success;
}
} // namespace ui

Scope::Scope(Mode kind, double length, QWidget *parent) : QWidget(parent), mode(kind), span(std::max(length, 0.1))
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFixedHeight(mode == Ruler || mode == Scale ? 32 : mode == Meter ? 44 : 60);
    setAttribute(Qt::WA_OpaquePaintEvent);
    QFont mono("IBM Plex Mono");
    mono.setPixelSize(11);
    setFont(mono);
}

void Scope::setWaveform(const Row &row)
{
    envelope = row.envelope;
    duration = row.seconds;
    if (row.level != Level::Good) tint = ui::color(row.level);
    if (duration > 0) {
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
    }
    update();
}

void Scope::setFrames(const Report &report)
{
    aspect = std::clamp(report.aspect, 0.1, 8.0);
    for (auto &rgb : report.frames) {
        QImage img(reinterpret_cast<const uchar *>(rgb.constData()), 160, 90, QImage::Format_RGB888);
        frames.append(img.copy());
    }
    update();
}

void Scope::setCursorTime(double seconds)
{
    cursorTime = seconds;
    update();
}

double Scope::setLevel(double current)
{
    db = std::max(current, db - 2.4);
    hold = std::max(current, hold - 0.5);
    update();
    return db;
}

void Scope::sample(double time, double signal)
{
    const int count = std::clamp(int(std::round(time * 200)), 0, 2000);
    const int delta = count - int(envelope.size());
    const double amplitude = std::pow(10.0, std::clamp(signal, -120.0, 0.0) / 40);
    if (delta > 0) envelope.append(QByteArray(delta, char(std::lround(255 * amplitude))));
    duration = time;
    setCursorTime(time);
}

int Scope::position(double seconds) const
{
    return std::clamp(int(std::round(seconds / span * width())), 0, std::max(0, width() - 1));
}

void Scope::drawRuler(QPainter &p)
{
    int w = width(), h = height();
    const int major = std::max(1, int(std::ceil(46 * span / std::max(1, w))));
    p.fillRect(rect(), QColor(ui::ground));
    for (double t = 0; t <= span; t += 0.5) {
        const int x = position(t);
        const bool numbered = std::fmod(t, major) == 0;
        p.setPen(QColor(numbered ? "#747d90" : "#4a4e5e"));
        p.drawLine(x, h - (numbered ? 9 : 5), x, h - 1);
        if (!numbered) continue;
        auto stamp = QString::number(int(t)) + "s";
        int tw = p.fontMetrics().horizontalAdvance(stamp);
        int left = std::clamp(x - tw / 2, 0, std::max(0, w - tw));
        p.setPen(QColor(ui::muted));
        p.drawText(left, 17, stamp);
    }
}

void Scope::drawMeter(QPainter &p)
{
    auto x = [&](double value) { return int(std::clamp((value + 60) / 60, 0.0, 1.0) * width()); };
    int y = height() / 2 - 6;
    if (mode == Scale) {
        p.fillRect(rect(), QColor(ui::ground));
        for (int value = -60; value <= 0; value += 5) {
            const int pos = std::min(width() - 1, x(value));
            p.setPen(QColor("#586073"));
            p.drawLine(pos, height() - 5, pos, height());
            if (value % (width() < 260 ? 20 : 10)) continue;
            const auto s = QString::number(value);
            auto textWidth = p.fontMetrics().horizontalAdvance(s);
            p.setPen(QColor(ui::muted));
            p.drawText(std::clamp(pos - textWidth / 2, 0, std::max(0, width() - textWidth)), 20, s);
        }
        return;
    }
    p.fillRect(rect(), QColor(ui::surface));
    const auto fill = x(db);
    for (int i = 0; i < width(); i += 4) {
        bool on = i < fill;
        QColor color = i >= x(-6) ? QColor(on ? "#fb777b" : "#533039") :
                       i >= x(-18) ? QColor(on ? "#efc661" : "#514532") :
                                     QColor(on ? "#80d9a1" : "#29443e");
        p.fillRect(i, y, 3, 12, color);
    }
    if (hold > -60) p.fillRect(std::max(0, x(hold) - 2), y - 2, 2, 16, QColor("#e8ecf6"));
}

void Scope::drawWaveform(QPainter &p)
{
    const int mid = height() / 2;
    if (duration > 0) p.fillRect(0, 0, position(duration), height(), QColor(tint).darker(480));
    p.setPen(QColor("#3a404e"));
    for (int t = 0; t <= span; ++t) {
        int x = position(t);
        p.drawLine(x, 0, x, height());
    }
    p.setPen(QColor("#41495a"));
    p.drawLine(0, mid, width(), mid);
    p.setPen(QColor(tint));
    const int end = position(duration);
    if (!envelope.isEmpty()) {
        double perPixel = span * 200 / std::max(width(), 1);
        for (int x = 0; x <= end; ++x) {
            int start = int(x * perPixel), stop = std::min(int(envelope.size()), int(std::ceil((x + 1) * perPixel)));
            int peak = 0;
            for (int b = start; b < stop; ++b) peak = std::max(peak, int(uchar(envelope[b])));
            int v = int(std::round(peak * (mid - 4.0) / 255.0));
            p.drawLine(x, mid - v, x, mid + v);
        }
    }
    if (hover >= 0) {
        int x = position(hover);
        p.setPen(QColor(ui::paper));
        p.drawLine(x, 0, x, height());
        QRect tag(std::clamp(x + 4, 0, std::max(0, width() - 64)), 2, 62, 18);
        p.fillRect(tag, QColor(ui::well));
        p.drawText(tag, Qt::AlignCenter, ui::timecode(hover));
    }
}

void Scope::drawFilmstrip(QPainter &p)
{
    if (frames.isEmpty() || width() < 1) return;
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const double frameWidth = height() * aspect;
    const int count = std::clamp(int(std::round(width() / frameWidth)), 1, int(frames.size()));
    for (int i = 0; i < count; ++i) {
        const int index = std::min(int(frames.size()) - 1, int((i + 0.5) * frames.size() / count));
        const int l = i * width() / count, r = (i + 1) * width() / count;
        QRectF box(l, 0, r - l - 1, height());
        QSizeF fit = QSizeF(frameWidth, height()).scaled(box.size(), Qt::KeepAspectRatioByExpanding);
        if (fit.height() > box.height() * 1.2) fit = QSizeF(frameWidth, height()).scaled(box.size(), Qt::KeepAspectRatio);
        QRectF target(QPointF(), fit);
        target.moveCenter(box.center());
        p.setClipRect(box);
        p.drawImage(target, frames[index]);
    }
    p.setClipping(false);
}

void Scope::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), QColor(ui::well));
    switch (mode) {
    case Ruler: drawRuler(p); break;
    case Scale:
    case Meter: drawMeter(p); break;
    case Waveform: drawWaveform(p); break;
    case Filmstrip: drawFilmstrip(p); break;
    }
    if (cursorTime >= 0) {
        const int x = position(cursorTime);
        p.fillRect(x, 0, 2, height(), QColor("#ffc46a"));
    }
}

void Scope::mouseMoveEvent(QMouseEvent *e)
{
    if (!seek) return;
    hover = std::clamp(e->position().x() / std::max(1, width()) * span, 0.0, std::max(0.0, duration - 0.05));
    update();
}

void Scope::mousePressEvent(QMouseEvent *e)
{
    if (!seek || e->button() != Qt::LeftButton) return;
    mouseMoveEvent(e);
    seek(int(hover * 1000));
    hover = -1;
    update();
}

void Scope::leaveEvent(QEvent *)
{
    hover = -1;
    update();
}
} // namespace tc
