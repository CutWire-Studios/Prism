#include "app/take/TakeRecovery.h"

#include "app/take/JsonlLog.h"
#include "app/take/TakeStore.h"

extern "C" {
#include <libavformat/avformat.h>
}

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>

namespace {

constexpr qint64 kNsPerSecond = 1'000'000'000LL;

struct FileProbe {
    bool ok = false;
    qint64 durationNs = 0;
};

qint64 toNs(int64_t ticks, AVRational base)
{
    return av_rescale_q(ticks, base, AVRational{1, int(kNsPerSecond)});
}

FileProbe probe(const QString &path, bool video, double fps)
{
    FileProbe result;
    AVFormatContext *ctx = nullptr;
    if (avformat_open_input(&ctx, path.toUtf8().constData(), nullptr, nullptr) < 0)
        return result;
    avformat_find_stream_info(ctx, nullptr);
    const int index = av_find_best_stream(ctx, video ? AVMEDIA_TYPE_VIDEO : AVMEDIA_TYPE_AUDIO, -1, -1,
                                          nullptr, 0);
    if (index >= 0) {
        const AVRational base = ctx->streams[index]->time_base;
        const qint64 frameNs = fps > 0 ? qint64(kNsPerSecond / fps) : 0;
        AVPacket *packet = av_packet_alloc();
        qint64 first = -1;
        qint64 end = 0;
        qint64 summed = 0;
        qint64 count = 0;
        while (av_read_frame(ctx, packet) >= 0) {
            if (packet->stream_index == index) {
                ++count;
                const int64_t pts = packet->pts != AV_NOPTS_VALUE ? packet->pts : packet->dts;
                const qint64 duration = packet->duration > 0 ? toNs(packet->duration, base) : frameNs;
                summed += duration;
                if (pts != AV_NOPTS_VALUE) {
                    const qint64 start = toNs(pts, base);
                    if (first < 0)
                        first = start;
                    end = std::max(end, start + duration);
                }
            }
            av_packet_unref(packet);
        }
        av_packet_free(&packet);
        if (count > 0) {
            result.ok = true;
            result.durationNs = video ? end - std::max<qint64>(first, 0) : summed;
        }
    }
    avformat_close_input(&ctx);
    return result;
}

bool remux(const QString &path)
{
    const QString tmp = path + QStringLiteral(".recovering.") + QFileInfo(path).suffix();
    AVFormatContext *in = nullptr;
    AVFormatContext *out = nullptr;
    bool ok = false;
    AVPacket *packet = av_packet_alloc();
    QVector<int> map;

    do {
        if (avformat_open_input(&in, path.toUtf8().constData(), nullptr, nullptr) < 0)
            break;
        avformat_find_stream_info(in, nullptr);
        if (avformat_alloc_output_context2(&out, nullptr, nullptr, tmp.toUtf8().constData()) < 0)
            break;
        bool built = true;
        for (unsigned i = 0; i < in->nb_streams; ++i) {
            const AVCodecParameters *par = in->streams[i]->codecpar;
            if (par->codec_type != AVMEDIA_TYPE_VIDEO && par->codec_type != AVMEDIA_TYPE_AUDIO) {
                map.append(-1);
                continue;
            }
            AVStream *stream = avformat_new_stream(out, nullptr);
            if (!stream || avcodec_parameters_copy(stream->codecpar, par) < 0) {
                built = false;
                break;
            }
            stream->codecpar->codec_tag = 0;
            stream->time_base = in->streams[i]->time_base;
            stream->avg_frame_rate = in->streams[i]->avg_frame_rate;
            map.append(stream->index);
        }
        if (!built || out->nb_streams == 0)
            break;
        if (!(out->oformat->flags & AVFMT_NOFILE)
            && avio_open(&out->pb, tmp.toUtf8().constData(), AVIO_FLAG_WRITE) < 0)
            break;
        if (avformat_write_header(out, nullptr) < 0)
            break;
        while (av_read_frame(in, packet) >= 0) {
            const int target = map.value(packet->stream_index, -1);
            if (target >= 0) {
                av_packet_rescale_ts(packet, in->streams[packet->stream_index]->time_base,
                                     out->streams[target]->time_base);
                packet->stream_index = target;
                packet->pos = -1;
                av_interleaved_write_frame(out, packet);
            }
            av_packet_unref(packet);
        }
        ok = av_write_trailer(out) >= 0;
    } while (false);

    av_packet_free(&packet);
    if (out) {
        if (!(out->oformat->flags & AVFMT_NOFILE) && out->pb)
            avio_closep(&out->pb);
        avformat_free_context(out);
    }
    if (in)
        avformat_close_input(&in);

    if (ok && QFileInfo(tmp).size() > 0) {
        QFile::remove(path);
        return QFile::rename(tmp, path);
    }
    QFile::remove(tmp);
    return false;
}

// Returns the last event time in the log, or -1 if it has none.
qint64 cleanLog(const QString &path, bool sort)
{
    if (!QFile::exists(path))
        return -1;
    QList<QJsonObject> lines = JsonlReader::readAll(path);
    if (sort) {
        std::stable_sort(lines.begin(), lines.end(), [](const QJsonObject &a, const QJsonObject &b) {
            return a.value(QStringLiteral("t")).toDouble() < b.value(QStringLiteral("t")).toDouble();
        });
    }
    qint64 last = -1;
    for (const QJsonObject &line : std::as_const(lines))
        last = std::max(last, qint64(line.value(QStringLiteral("t")).toDouble()));
    QFile::remove(path);
    JsonlWriter writer;
    if (writer.open(path)) {
        for (const QJsonObject &line : std::as_const(lines))
            writer.append(line);
    }
    return last;
}

}

namespace TakeRecovery {

bool needsRecovery(const QString &takeDir)
{
    const auto manifest = TakeStore::load(takeDir);
    return manifest && !manifest->finalized;
}

bool recover(const QString &takeDir)
{
    auto loaded = TakeStore::load(takeDir);
    if (!loaded || loaded->finalized)
        return false;
    TakeManifest manifest = *loaded;
    const QDir dir(takeDir);

    qint64 end = 0;
    for (int i = 0; i < manifest.streams.size();) {
        TakeStream &s = manifest.streams[i];
        const QString path = dir.filePath(s.file);
        if (s.role == TakeStream::Cursor || s.role == TakeStream::Keys) {
            ++i;
            continue;
        }

        const bool video = s.role == TakeStream::Screen || s.role == TakeStream::Source;
        FileProbe probed;
        if (QFile::exists(path)) {
            remux(path);
            probed = probe(path, video, s.fps);
        }
        if (!probed.ok) {
            manifest.warnings.append(QCoreApplication::translate("TakeRecovery",
                                                                 "No data was found for %1, so it was removed from the take.")
                                         .arg(s.id));
            manifest.streams.removeAt(i);
            continue;
        }
        s.durationNs = probed.durationNs;
        end = std::max(end, s.t0Ns + s.durationNs);
        ++i;
    }

    for (TakeStream &s : manifest.streams) {
        if (s.role != TakeStream::Cursor && s.role != TakeStream::Keys)
            continue;
        const qint64 last = cleanLog(dir.filePath(s.file), s.role == TakeStream::Cursor);
        s.durationNs = std::max(end, last);
    }

    const QString note = QCoreApplication::translate("TakeRecovery", "Recovered after an unexpected exit.");
    if (!manifest.warnings.contains(note))
        manifest.warnings.append(note);
    manifest.finalized = true;
    manifest.recovered = true;
    return TakeStore::writeManifest(takeDir, manifest);
}

}
