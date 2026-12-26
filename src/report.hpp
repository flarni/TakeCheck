// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QJsonObject>
#include <QList>
#include <QString>

namespace tc {
enum class Level { Good, Review, Problem };
enum class Group { Recording, Inputs, Storage };

struct Input {
    QString name;
    unsigned mix = 0;
    bool muted = false, monitorOnly = false, changed = false;
    float peak = -120;
    float recent = -120;
};

struct Run {
    QList<int> tracks; // OBS mixer numbers, 1-based, in encoded stream order
    QList<Input> sources;
    bool live = false, changed = false;
    qint64 freeBytes = -1;
};

struct Row {
    Group group;
    Level level;
    QString title, detail, badge;
    double peak = -121;
    int preview = 0;
    QByteArray envelope;
    double seconds = 0;
    QString format;
    QList<int> mapped;
};

struct Report {
    QList<Row> rows;
    Level level = Level::Good;
    QString title, summary;
    double duration = 0;
    QList<QByteArray> frames;
    double aspect = 16.0 / 9;
    bool live = false;
    QString text() const;
};

Report evaluate(const QJsonObject &data, const Run &run);
QString spaceText(qint64 bytes);
} // namespace tc
