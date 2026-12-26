// SPDX-License-Identifier: GPL-2.0-or-later
#include "report.hpp"
#include <QJsonArray>
#include <QStringList>
#include <algorithm>
#include <cmath>

namespace tc {
namespace {
QString peakText(double value)
{
    return value <= -100 ? "No measurable signal" : QString::number(value, 'f', 1) + " dBFS peak";
}

QString tracksText(const QList<int> &numbers)
{
    QStringList list;
    for (int n : numbers) list << QString::number(n);
    return (numbers.size() == 1 ? "Track " : "Tracks ") + list.join(", ");
}

Row inputRow(const Input &source, const QList<int> &tracks)
{
    QList<int> mapped;
    for (int t : tracks)
        if (source.mix & (1u << (t - 1))) mapped << t;
    Row row{Group::Inputs, Level::Review, source.name, {}, {}, source.peak};
    row.mapped = mapped;
    if (source.changed) {
        row.badge = "Changed";
        row.detail = "The source or its routing changed. Repeat with a stable scene.";
    } else if (source.muted) {
        row.peak = -120;
        row.badge = "Muted";
        row.detail = mapped.isEmpty() ? "Check mute and routing in the Audio Mixer." :
                                        tracksText(mapped) + "  ·  Unmute in the Audio Mixer to record this input.";
    } else if (source.monitorOnly) {
        row.badge = "Monitor only";
        row.detail = "In Advanced Audio Properties, choose Monitor Off or Monitor and Output.";
    } else if (tracks.isEmpty()) {
        row.badge = "Unverified";
        row.detail = "No reliable track mapping. Check the recording by ear.";
    } else if (mapped.isEmpty()) {
        row.level = Level::Problem;
        row.badge = "Not routed";
        row.detail = "In Advanced Audio Properties, select a recorded track (" + tracksText(tracks) + ").";
    } else if (source.peak < -60) {
        row.badge = "No signal";
        row.detail = tracksText(mapped) + "  ·  Make sound during the test and check the selected device.";
    } else if (source.peak < -40) {
        row.badge = "Quiet";
        row.detail = tracksText(mapped) + "  ·  " + peakText(source.peak) + ". Check the source level.";
    } else {
        row.level = Level::Good;
        row.badge = "Signal";
        row.detail = tracksText(mapped) + "  ·  " + peakText(source.peak);
    }
    return row;
}

Row soundRow(const QJsonObject &a, int index, double duration)
{
    double peak = a["peak"].toDouble(-120);
    const auto seconds = a["seconds"].toDouble();
    Row r{Group::Recording, Level::Problem, "Track " + QString::number(index), {}, {}, peak};
    const int channels = a["channels"].toInt();
    r.format = channels == 1 ? QString("Mono") : channels == 2 ? QString("Stereo") : QString("%1 ch").arg(channels);
    r.mapped << index;
    if (a["error"].toBool() || !a["samples"].toDouble()) {
        r.badge = "Unreadable";
        r.detail = "Audio could not be decoded. Try AAC and check OBS output settings.";
    } else if (peak < -60) {
        r.badge = "Silent";
        r.detail = "Check mute and track assignments in Advanced Audio Properties.";
    } else if (duration > 2 && seconds < duration - std::max(0.75, duration * 0.1)) {
        r.level = Level::Review;
        r.badge = "Short";
        r.detail = "Audio covers only " + QString::number(seconds, 'f', 1) + " s of the sample.";
    } else if (peak < -40 || a["active"].toDouble() < 0.12) {
        r.level = Level::Review;
        r.badge = "Weak signal";
        r.detail = peakText(peak) + ". Check the gain or play more sound during the test.";
    } else if (peak > 0.5 || a["hot"].toDouble() > a["samples"].toDouble() * 0.0005) {
        r.level = Level::Review;
        r.badge = "Very loud";
        r.detail = peakText(peak) + ". Possible clipping. Lower gain or use a limiter.";
    } else {
        r.level = Level::Good;
        r.badge = "Audible";
        r.detail = r.format + "  ·  " + peakText(peak) + "  ·  " + QString::number(a["rms"].toDouble(), 'f', 1) + " dBFS RMS";
    }
    return r;
}

Row pictureRow(const QJsonObject &v)
{
    Row r{Group::Recording, Level::Problem, "Video", {}, {}};
    r.format = QString("%1 × %2").arg(v["width"].toInt()).arg(v["height"].toInt());
    const int n = v["sampled"].toInt();
    if (v.isEmpty()) {
        r.badge = "Missing";
        r.detail = "No video stream found. Check the recording output.";
    } else if (v["error"].toBool() || !n) {
        r.badge = "Unreadable";
        r.detail = "Video decode failed. Try H.264 and check the encoder log.";
    } else if (v["black"].toInt() >= n * 0.95) {
        r.badge = "Black screen";
        r.detail = "Almost all samples are black. Check source visibility and capture target.";
    } else if (v["dark"].toDouble() >= 2.0) {
        r.level = Level::Review;
        r.badge = "Black interval";
        r.detail = QString("About %1 s of black video. Check for capture dropouts.").arg(v["dark"].toDouble(), 0, 'f', 1);
    } else if (v["changes"].toInt() == 0 || v["still"].toDouble() >= 4.0) {
        r.level = Level::Review;
        r.badge = "Still image";
        r.detail = "Little or no motion. If you expect movement, check the capture source.";
    } else {
        r.level = Level::Good;
        r.badge = "Motion";
        r.detail = QString("%1 × %2  ·  %3 fps  ·  %4").arg(v["width"].toInt()).arg(v["height"].toInt())
                       .arg(v["fps"].toDouble(), 0, 'g', 4).arg(v["codec"].toString().toUpper());
    }
    return r;
}
} // namespace

QString spaceText(qint64 bytes)
{
    if (bytes < 0) return "Space unknown";
    return QString::number(double(bytes) / 1e9, 'f', 1) + " GB free";
}

Report evaluate(const QJsonObject &data, const Run &run)
{
    Report result;
    const auto video = data["video"].toObject();
    result.live = run.live;
    if (video["height"].toInt() > 0)
        result.aspect = double(video["width"].toInt()) / video["height"].toInt();
    for (const auto &frame : video["strip"].toArray()) {
        auto rgb = QByteArray::fromBase64(frame.toString().toLatin1());
        if (rgb.size() == 160 * 90 * 3 && result.frames.size() < 15) result.frames << rgb;
    }
    const auto audio = data["audio"].toArray();
    const bool partial = data["partial"].toBool();
    const double seconds = video["seconds"].toDouble();
    double length = seconds;
    for (auto v : audio) length = std::max(length, v.toObject()["seconds"].toDouble());
    const double duration = data["duration"].toDouble();
    const bool match = run.live && run.tracks.size() == audio.size() && !run.tracks.isEmpty();
    result.rows << pictureRow(video);
    if (audio.isEmpty()) {
        result.rows << Row{Group::Recording, Level::Problem, "Audio", "Select an audio track in Settings → Output → Recording.", "Missing"};
    } else if (run.live && !match) {
        result.rows << Row{Group::Recording, Level::Review, "Track mapping",
                           "The encoded streams differ from the OBS routing. Showing file track order.", "Unverified"};
    }
    for (int i = 0; i < audio.size(); ++i) {
        const auto track = audio[i].toObject();
        auto row = soundRow(track, match ? run.tracks[i] : i + 1, seconds);
        row.envelope = QByteArray::fromBase64(track["envelope"].toString().toLatin1());
        row.seconds = track["seconds"].toDouble();
        if (!track["error"].toBool() && track["samples"].toDouble() > 0) row.preview = i + 1;
        result.rows << row;
    }
    if (run.changed || length < (run.live ? 8.5 : 2.0) ||
        (seconds > 0 && seconds + 1.0 < (partial ? length : std::max(duration, length)))) {
        result.rows << Row{Group::Recording, Level::Review, "Sample",
                           run.changed ? "The scene or recording changed. Repeat the check." :
                                         "Short or incomplete sample. Record at least 10 seconds and retry.", "Check again"};
    }
    for (const auto &source : run.sources)
        result.rows << inputRow(source, match ? run.tracks : QList<int>{});
    if (run.live && run.sources.isEmpty())
        result.rows << Row{Group::Inputs, Level::Review, "Audio sources", "No active mixer inputs were available to measure.", "Unverified"};

    if (run.live) {
        const auto bytes = data["bytes"].toDouble();
        const auto mins = bytes > 0 && run.freeBytes >= 0 ? double(run.freeBytes) * length / bytes / 60 : -1;
        const bool low = run.freeBytes >= 0 && (run.freeBytes < 1'000'000'000 || (mins >= 0 && mins < 30));
        const auto time = mins < 0 ? QString("Estimate unavailable") :
                          mins >= 60 ? QString("About %1 h at this bitrate").arg(mins / 60, 0, 'f', 1) :
                                       QString("About %1 min at this bitrate").arg(int(mins));
        result.rows << Row{Group::Storage, (low || mins < 0) ? Level::Review : Level::Good, "Recording drive",
                           spaceText(run.freeBytes) + "  ·  " + time, low ? "Low space" : mins < 0 ? "Unknown" : "Space OK"};
    }
    int flags = 0;
    for (const auto &row : result.rows) {
        result.level = std::max(result.level, row.level);
        if (row.level != Level::Good) ++flags;
    }
    result.duration = length;
    result.title = flags == 0 ? (run.live ? "Test passed" : "Sample passed") :
                   result.level == Level::Problem ? "Recording issue found" : "Check your setup";
    result.summary = (partial ? "First " : "") + QString::number(length, 'f', 1) + " s checked  ·  " +
                     QString::number(audio.size()) + (audio.size() == 1 ? " audio track" : " audio tracks") +
                     (flags ? QString("  ·  %1 to review").arg(flags) : "  ·  No issues detected");
    return result;
}

QString Report::text() const
{
    QStringList lines{"TakeCheck " TC_VERSION "  |  " + title, summary};
    int input = 0;
    for (const auto &r : rows) {
        const auto name = r.group == Group::Inputs ? QString("Input %1").arg(++input) : r.title;
        lines << name + " [" + r.badge + "] " + r.detail;
    }
    lines << "Signal and routing checks cannot identify individual sounds in a mix.";
    return lines.join('\n');
}
} // namespace tc
