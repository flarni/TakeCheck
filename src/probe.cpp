// SPDX-License-Identifier: GPL-2.0-or-later
// Runs out of process. Reads one local file through a private, read-only AVIOContext.
#include <QFile>
#include <QDataStream>
#include <Windows.h>
#include <mmsystem.h>
#include <fcntl.h>
#include <io.h>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
}

namespace {
constexpr double scanLimit = 15.0;
constexpr int binsPerSecond = 200;
bool visual = false;
constexpr int width = 128, height = 72;
using Image = std::array<uint8_t, width * height>;

template<class T, void (*Free)(T **)>
struct Releaser {
    void operator()(T *ptr) const { Free(&ptr); }
};
template<class T, void (*Free)(T **)>
using Owned = std::unique_ptr<T, Releaser<T, Free>>;

struct Input {
    QFile file;
    AVIOContext *io = nullptr;
    AVFormatContext *fmt = nullptr;

    ~Input()
    {
        avformat_close_input(&fmt);
        if (io) {
            av_freep(&io->buffer);
            avio_context_free(&io);
        }
    }

    static int read(void *opaque, uint8_t *buf, int size)
    {
        auto n = static_cast<QFile *>(opaque)->read(reinterpret_cast<char *>(buf), size);
        return n > 0 ? int(n) : n == 0 ? AVERROR_EOF : AVERROR(EIO);
    }

    static int64_t seek(void *opaque, int64_t offset, int whence)
    {
        auto &f = *static_cast<QFile *>(opaque);
        whence &= ~AVSEEK_FORCE;
        if (whence == AVSEEK_SIZE) return f.size();
        qint64 base = 0;
        if (whence == SEEK_CUR) base = f.pos();
        else if (whence == SEEK_END) base = f.size();
        else if (whence != SEEK_SET) return AVERROR(EINVAL);
        if (base < 0 || offset < -base || offset > INT64_MAX - base) return AVERROR(EINVAL);
        return f.seek(base + offset) ? f.pos() : AVERROR(EIO);
    }

    void open(const QString &path)
    {
        file.setFileName(path);
        if (!file.open(QIODevice::ReadOnly) || !file.size())
            throw std::runtime_error("The recording is empty or can't be opened. Check the file and try again.");
        auto *buf = static_cast<uint8_t *>(av_malloc(65536));
        if (!buf) throw std::bad_alloc();
        io = avio_alloc_context(buf, 65536, 0, &file, read, nullptr, seek);
        if (!io) {
            av_free(buf);
            throw std::bad_alloc();
        }
        fmt = avformat_alloc_context();
        if (!fmt) throw std::bad_alloc();
        fmt->pb = io;
        fmt->flags |= AVFMT_FLAG_CUSTOM_IO;
        fmt->max_streams = 32;
        fmt->io_open = [](AVFormatContext *, AVIOContext **, const char *, int, AVDictionary **) {
            return AVERROR(EACCES);
        };
        fmt->format_whitelist = av_strdup("matroska,webm,mov,mp4,m4a,3gp,3g2,mj2,flv,avi,mpegts");
        if (!fmt->format_whitelist) throw std::bad_alloc();
        if (avformat_open_input(&fmt, nullptr, nullptr, nullptr) < 0 || avformat_find_stream_info(fmt, nullptr) < 0)
            throw std::runtime_error("No readable recording found. Try a finalized MKV or MP4 file.");
    }
};

struct Sound {
    double sum = 0, peak = 0, seconds = 0, active = 0;
    int64_t count = 0, hot = 0;
    int channels = 0;
    std::array<float, 15 * binsPerSecond> envelope{};

    template<class T> void collect(const AVFrame &f, double divisor)
    {
        const auto planar = av_sample_fmt_is_planar(AVSampleFormat(f.format));
        const int planes = planar ? channels : 1;
        const int size = f.nb_samples * (planar ? 1 : channels);
        const auto start = int64_t(std::llround(seconds * f.sample_rate));
        double square = 0;
        for (int c = 0; c < planes; ++c) {
            auto *p = reinterpret_cast<const T *>(f.extended_data[c]);
            for (int i = 0; i < size; ++i) {
                double s = (double(p[i]) - (std::is_same_v<T, uint8_t> ? 128.0 : 0.0)) / divisor;
                if (!std::isfinite(s)) throw std::runtime_error("Invalid audio samples.");
                peak = std::max(peak, std::abs(s));
                if (visual) {
                    const auto bin = (start + (planar ? i : i / channels)) * binsPerSecond / f.sample_rate;
                    if (bin >= 0 && bin < int64_t(envelope.size()))
                        envelope[size_t(bin)] = std::max(envelope[size_t(bin)], float(std::abs(s)));
                }
                hot += std::abs(s) >= 0.999;
                square += s * s;
            }
        }
        const int n = planes * size;
        count += n;
        sum += square;
        const double span = double(f.nb_samples) / f.sample_rate;
        seconds += span;
        if (square > n * 0.00001) active += span; // frame RMS above -50 dBFS
    }

    void add(const AVFrame &f)
    {
        channels = f.ch_layout.nb_channels;
        if (channels <= 0 || channels > 64 || f.sample_rate <= 0 || f.nb_samples > INT_MAX / channels)
            throw std::runtime_error("Unsupported audio layout.");
        switch (av_get_packed_sample_fmt(AVSampleFormat(f.format))) {
        case AV_SAMPLE_FMT_U8:  collect<uint8_t>(f, 128); break;
        case AV_SAMPLE_FMT_S16: collect<int16_t>(f, 32768); break;
        case AV_SAMPLE_FMT_S32: collect<int32_t>(f, 2147483648.0); break;
        case AV_SAMPLE_FMT_S64: collect<int64_t>(f, 9223372036854775808.0); break;
        case AV_SAMPLE_FMT_FLT: collect<float>(f, 1); break;
        case AV_SAMPLE_FMT_DBL: collect<double>(f, 1); break;
        default: throw std::runtime_error("Unsupported audio sample format.");
        }
    }

    QJsonObject json() const
    {
        auto db = [](double x) { return 20 * std::log10(std::max(x, 1e-6)); };
        QJsonObject data{{"seconds", seconds}, {"channels", channels}, {"peak", db(peak)},
                {"rms", db(count ? std::sqrt(sum / count) : 0)}, {"active", active},
                {"hot", double(hot)}, {"samples", double(count)}};
        if (visual) {
            QByteArray trace;
            const auto n = std::min(int(envelope.size()), int(std::ceil(seconds * binsPerSecond)));
            trace.reserve(n);
            for (int i = 0; i < n; ++i)
                trace.append(char(std::lround(255 * std::sqrt(std::min(1.0f, envelope[i])))));
            data["envelope"] = QString::fromLatin1(trace.toBase64());
        }
        return data;
    }
};

struct Picture {
    SwsContext *scale = nullptr;
    SwsContext *thumb = nullptr;
    QJsonArray framestrip;
    Image previous{}, anchor{};
    int frames = 0, sampled = 0, black = 0, changes = 0;
    double next = 0, stillStart = 0, maxStill = 0, darkStart = -1, maxDark = 0;
    double seconds = 0, fps = 0;
    int w = 0, h = 0;
    ~Picture() { sws_freeContext(scale); sws_freeContext(thumb); }

    void capture(const AVFrame &f)
    {
        constexpr int tw = 160, th = 90;
        thumb = sws_getCachedContext(thumb, w, h, AVPixelFormat(f.format), tw, th, AV_PIX_FMT_RGB24,
                                     SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (!thumb) return;
        QByteArray image(tw * th * 3 + AV_INPUT_BUFFER_PADDING_SIZE, 0);
        uint8_t *dst[] = {reinterpret_cast<uint8_t *>(image.data()), nullptr, nullptr, nullptr};
        int stride[] = {tw * 3, 0, 0, 0};
        if (sws_scale(thumb, f.data, f.linesize, 0, h, dst, stride) == th) {
            image.truncate(tw * th * 3);
            framestrip.append(QString::fromLatin1(image.toBase64()));
        }
    }

    static double difference(const Image &a, const Image &b)
    {
        int total = 0;
        for (size_t i = 0; i < a.size(); ++i) total += std::abs(a[i] - b[i]);
        return double(total) / a.size();
    }

    void add(const AVFrame &f, double t)
    {
        ++frames;
        w = f.width;
        h = f.height;
        seconds = std::max(seconds, t + (fps > 0 ? 1 / fps : 0));
        if (t + 0.00001 < next) return;
        next = t + 0.12;
        if (visual && framestrip.size() < 15 && t >= double(framestrip.size())) capture(f);
        scale = sws_getCachedContext(scale, w, h, AVPixelFormat(f.format), width, height, AV_PIX_FMT_GRAY8,
                                     SWS_AREA, nullptr, nullptr, nullptr);
        if (!scale) throw std::runtime_error("Unsupported video pixel format.");
        Image image{};
        uint8_t *dst[] = {image.data(), nullptr, nullptr, nullptr};
        int stride[] = {width, 0, 0, 0};
        if (sws_scale(scale, f.data, f.linesize, 0, h, dst, stride) != height)
            throw std::runtime_error("Unable to sample video.");
        const auto dark = std::count_if(image.begin(), image.end(), [](auto v) { return v <= 18; });
        if (dark >= int(image.size() * .985)) {
            ++black;
            if (darkStart < 0) darkStart = t;
            maxDark = std::max(maxDark, t - darkStart);
        } else {
            darkStart = -1;
        }
        if (!sampled || difference(anchor, image) > 0.65) {
            anchor = image;
            stillStart = t;
        } else {
            maxStill = std::max(maxStill, t - stillStart);
        }
        if (sampled && difference(previous, image) > 0.35) ++changes;
        previous = image;
        ++sampled;
    }

    QJsonObject json() const
    {
        QJsonObject data{{"width", w}, {"height", h}, {"fps", fps}, {"frames", frames}, {"sampled", sampled},
                {"black", black}, {"changes", changes}, {"still", maxStill}, {"dark", maxDark},
                {"seconds", seconds}};
        if (visual) data["strip"] = framestrip;
        return data;
    }
};

// A preview decodes just one stream. Keep up to 15 seconds of stereo PCM in memory.
struct Preview {
    Owned<SwrContext, swr_free> converter;
    QByteArray samples;
    static constexpr int sampleRate = 48000, limit = 15 * sampleRate * 4;

    void add(AVFrame &frame)
    {
        if (!converter) {
            AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
            SwrContext *swr = nullptr;
            const auto code = swr_alloc_set_opts2(&swr, &stereo, AV_SAMPLE_FMT_S16, sampleRate, &frame.ch_layout,
                                                  AVSampleFormat(frame.format), frame.sample_rate, 0, nullptr);
            converter.reset(swr);
            if (code < 0 || !swr || swr_init(swr) < 0)
                throw std::runtime_error("Can't prepare this audio layout for preview.");
        }
        std::array<int16_t, 32768> out{};
        uint8_t *dest = reinterpret_cast<uint8_t *>(out.data());
        int n = swr_convert(converter.get(), &dest, int(out.size() / 2),
                            const_cast<const uint8_t **>(frame.extended_data), frame.nb_samples);
        if (n < 0) throw std::runtime_error("Can't convert this audio.");
        for (int i = 0; i < 2 * n; ++i) out[i] /= 2;
        samples.append(reinterpret_cast<const char *>(out.data()), std::min<qsizetype>(n * 4, limit - samples.size()));
    }

    QByteArray wav() const
    {
        if (samples.isEmpty()) throw std::runtime_error("No audio to play.");
        QByteArray bytes;
        QDataStream out(&bytes, QIODevice::WriteOnly);
        out.setByteOrder(QDataStream::LittleEndian);
        out.writeRawData("RIFF", 4);
        out << quint32(36 + samples.size());
        out.writeRawData("WAVEfmt ", 8);
        out << quint32(16) << quint16(1) << quint16(2) << quint32(sampleRate) << quint32(sampleRate * 4)
            << quint16(4) << quint16(16);
        out.writeRawData("data", 4);
        out << quint32(samples.size());
        bytes.append(samples);
        return bytes;
    }
};

struct Stream {
    AVStream *stream;
    Owned<AVCodecContext, avcodec_free_context> decoder;
    Owned<AVFrame, av_frame_free> frame{av_frame_alloc()};
    bool isVideo, error = false, done = false;
    int64_t first = AV_NOPTS_VALUE;
    Picture video;
    Sound audio;

    Stream(AVStream *s, AVFormatContext *fmt) : stream(s), isVideo(s->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)
    {
        auto *codec = avcodec_find_decoder(s->codecpar->codec_id);
        if (!codec) { error = true; return; }
        decoder.reset(avcodec_alloc_context3(codec));
        if (!decoder || !frame) throw std::bad_alloc();
        if (avcodec_parameters_to_context(decoder.get(), s->codecpar) < 0) { error = true; return; }
        decoder->thread_count = isVideo ? 4 : 1;
        decoder->max_pixels = 8192LL * 4608;
        decoder->pkt_timebase = s->time_base;
        if (avcodec_open2(decoder.get(), codec, nullptr) < 0) { error = true; return; }
        if (isVideo) {
            const auto rate = av_guess_frame_rate(fmt, stream, nullptr);
            if (rate.den && rate.num > 0) video.fps = av_q2d(rate);
        }
    }

    void feed(const AVPacket *pkt, Preview *preview = nullptr)
    {
        if (error || done) return;
        if (avcodec_send_packet(decoder.get(), pkt) < 0) { error = true; return; }
        for (;;) {
            auto res = avcodec_receive_frame(decoder.get(), frame.get());
            if (res == AVERROR_EOF || res == AVERROR(EAGAIN)) break;
            if (res < 0) { error = true; break; }
            if (frame->flags & AV_FRAME_FLAG_CORRUPT) { error = true; break; }
            auto pts = frame->best_effort_timestamp;
            if (first == AV_NOPTS_VALUE) first = pts;
            double t = pts == AV_NOPTS_VALUE ? (isVideo ? video.frames / (video.fps > 0 ? video.fps : 30) : audio.seconds)
                                            : (double(pts) - double(first)) * av_q2d(stream->time_base);
            if (t >= scanLimit || audio.seconds >= scanLimit) { done = true; break; }
            if (preview) {
                preview->add(*frame);
                if (preview->samples.size() == Preview::limit) { done = true; break; }
            } else if (isVideo) video.add(*frame, std::max(0.0, t));
            else audio.add(*frame);
            av_frame_unref(frame.get());
        }
    }

    QJsonObject json() const
    {
        auto result = isVideo ? video.json() : audio.json();
        result["error"] = error;
        result["codec"] = avcodec_get_name(stream->codecpar->codec_id);
        return result;
    }
};

QByteArray previewTrack(const QString &path, int index, int offset)
{
    Input in;
    in.open(path);
    auto *fmt = in.fmt;
    for (unsigned i = 0; i < fmt->nb_streams; ++i) {
        auto *s = fmt->streams[i];
        if (s->codecpar->codec_type != AVMEDIA_TYPE_AUDIO || --index != 0) continue;
        Stream decoder(s, fmt);
        Preview preview;
        Owned<AVPacket, av_packet_free> packet{av_packet_alloc()};
        if (!packet) throw std::bad_alloc();
        while (!decoder.done && !decoder.error && av_read_frame(fmt, packet.get()) >= 0) {
            if (unsigned(packet->stream_index) == i) decoder.feed(packet.get(), &preview);
            av_packet_unref(packet.get());
        }
        decoder.feed(nullptr, &preview);
        if (decoder.error) throw std::runtime_error("Audio preview failed.");
        if (offset > 0) preview.samples.remove(0, std::min(offset, 15000) * (Preview::sampleRate * 4 / 1000));
        return preview.wav();
    }
    throw std::runtime_error("Track unavailable.");
}

QJsonObject analyze(const QString &path)
{
    Input in;
    in.open(path);
    auto *fmt = in.fmt;
    std::vector<std::unique_ptr<Stream>> streams(fmt->nb_streams);
    bool hasVideo = false;
    int tracks = 0;
    for (unsigned i = 0; i < fmt->nb_streams; ++i) {
        auto *s = fmt->streams[i];
        if (s->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && !(s->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
            if (hasVideo) continue;
            hasVideo = true;
        } else if (s->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
            if (++tracks > 16) throw std::runtime_error("This file has more than 16 audio tracks.");
        } else continue;
        streams[i] = std::make_unique<Stream>(s, fmt);
    }
    if (!tracks && !hasVideo) throw std::runtime_error("No audio or video streams found.");
    Owned<AVPacket, av_packet_free> packet{av_packet_alloc()};
    if (!packet) throw std::bad_alloc();
    bool partial = false;
    int res = 0;
    while ((res = av_read_frame(fmt, packet.get())) >= 0) {
        auto i = unsigned(packet->stream_index);
        if (i < streams.size() && streams[i]) streams[i]->feed(packet.get());
        av_packet_unref(packet.get());
        if (std::none_of(streams.begin(), streams.end(), [](const auto &s) { return s && !s->error; }))
            break;
        if (std::any_of(streams.begin(), streams.end(), [](const auto &s) { return s && s->done; })) {
            partial = true;
            break;
        }
    }
    if (res < 0 && res != AVERROR_EOF) throw std::runtime_error("The recording could not be read completely.");
    QJsonArray audio;
    QJsonObject video;
    for (auto &s : streams) {
        if (!s) continue;
        s->feed(nullptr);
        if (s->isVideo) video = s->json();
        else audio.append(s->json());
    }
    double duration = fmt->duration > 0 ? double(fmt->duration) / AV_TIME_BASE : 0;
    return {{"schema", 1}, {"video", video}, {"audio", audio}, {"bytes", double(in.file.size())},
            {"duration", duration}, {"partial", partial}};
}
} // namespace

int wmain(int argc, wchar_t **argv)
{
    av_log_set_level(AV_LOG_ERROR);
    QJsonObject result;
    try {
        if ((argc == 4 || argc == 5) && (!wcscmp(argv[1], L"--listen") || !wcscmp(argv[1], L"--wav"))) {
            const auto wav = previewTrack(QString::fromWCharArray(argv[3]), QString::fromWCharArray(argv[2]).toInt(),
                                          argc == 5 ? QString::fromWCharArray(argv[4]).toInt() : 0);
            if (!wcscmp(argv[1], L"--wav")) {
                _setmode(_fileno(stdout), _O_BINARY);
                return std::fwrite(wav.data(), 1, size_t(wav.size()), stdout) == size_t(wav.size()) ? 0 : 1;
            }
            std::puts("playing");
            std::fflush(stdout);
            return PlaySoundW(reinterpret_cast<LPCWSTR>(wav.constData()), nullptr,
                              SND_MEMORY | SND_SYNC | SND_NODEFAULT) ? 0 : 1;
        }
        visual = argc == 3 && !wcscmp(argv[1], L"--inspect");
        if (!visual && argc != 2) throw std::runtime_error("Expected one recording path.");
        result = analyze(QString::fromWCharArray(argv[argc - 1]));
    } catch (const std::exception &e) {
        result = {{"error", QString::fromUtf8(e.what())}};
    }
    const auto json = QJsonDocument(result).toJson(QJsonDocument::Compact);
    std::fwrite(json.constData(), 1, size_t(json.size()), stdout);
    return result.contains("error") ? 1 : 0;
}
