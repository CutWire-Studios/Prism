#include "app/compose/OfflineRenderer.h"

#include "app/compose/AudioMixdown.h"
#include "app/compose/ComposeRenderer.h"
#include "app/recording/VideoEncoder.h"
#include "core/media/PcmResampler.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
}

#include <QFile>
#include <QOffscreenSurface>

#include <algorithm>
#include <cstring>

namespace {

constexpr qint64 kNs = 1'000'000'000LL;
constexpr int kGifPaletteSamples = 48;
constexpr int kAudioChunk = 4096;

qint64 gifPts(qint64 index, int fps)
{
    return (index * 100 + fps / 2) / fps;
}

QString avError(int rc)
{
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(rc, buf, sizeof(buf));
    return QString::fromLatin1(buf);
}

/// The soundtrack at 48 kHz, handed to the encoder in step with the video.
class AudioFeed {
public:
    bool open(const OfflineJob &job)
    {
        if (job.plan.audio.inputs.isEmpty())
            return false;
        m_mix = std::make_unique<AudioMixdown>();
        m_mix->load(*job.take, job.plan.audio, job.plan.timeMap);
        if (!m_mix->hasAudio() || m_mix->totalFrames() == 0)
            return false;
        m_total = job.plan.timeMap.outputDurationNs() * OfflineRenderer::kAudioRate / kNs;
        return m_resampler.configure(AudioMixdown::kSampleRate, 2, QAudioFormat::Float,
                                     OfflineRenderer::kAudioRate, 2, QAudioFormat::Float);
    }

    /// Submits audio up to `endNs` of output time (everything when negative).
    bool pump(VideoEncoder &encoder, qint64 endNs)
    {
        const qint64 target = endNs < 0 ? m_total : std::min(m_total, endNs * OfflineRenderer::kAudioRate / kNs);
        while (m_submitted < target) {
            while (m_pending.size() / 8 < target - m_submitted && !m_done)
                readMore();
            const qint64 available = m_pending.size() / 8;
            const qint64 take = std::min(available, target - m_submitted);
            if (take > 0) {
                if (!encoder.submitAudio(reinterpret_cast<const float *>(m_pending.constData()), take))
                    return false;
                m_pending.remove(0, take * 8);
                m_submitted += take;
            } else {
                std::vector<float> silence(size_t(std::min<qint64>(target - m_submitted, 1 << 16)) * 2, 0.0f);
                if (!encoder.submitAudio(silence.data(), qint64(silence.size() / 2)))
                    return false;
                m_submitted += qint64(silence.size() / 2);
            }
        }
        return true;
    }

private:
    void readMore()
    {
        std::vector<float> block(size_t(kAudioChunk) * 2);
        const qint64 got = m_mix->read(block.data(), kAudioChunk);
        QByteArray in(reinterpret_cast<const char *>(block.data()), qsizetype(got * 8));
        if (got < kAudioChunk) {
            // The resampler holds a few samples back; silence pushes them out.
            in.append(QByteArray(2048 * 8, '\0'));
            m_done = true;
        }
        m_pending.append(m_resampler.convert(in));
    }

    std::unique_ptr<AudioMixdown> m_mix;
    PcmResampler m_resampler;
    QByteArray m_pending;
    qint64 m_total = 0;
    qint64 m_submitted = 0;
    bool m_done = false;
};

struct FilterGraph {
    AVFilterGraph *graph = nullptr;
    ~FilterGraph() { avfilter_graph_free(&graph); }
};

AVFrame *wrapRgba(const QImage &img, qint64 pts)
{
    AVFrame *f = av_frame_alloc();
    f->format = AV_PIX_FMT_RGBA;
    f->width = img.width();
    f->height = img.height();
    if (av_frame_get_buffer(f, 0) < 0) {
        av_frame_free(&f);
        return nullptr;
    }
    for (int y = 0; y < img.height(); ++y)
        std::memcpy(f->data[0] + qsizetype(y) * f->linesize[0], img.constScanLine(y), size_t(img.width()) * 4);
    f->pts = pts;
    return f;
}

AVFilterContext *makeSource(AVFilterGraph *graph, const char *name, int w, int h, AVPixelFormat fmt)
{
    const QByteArray args = QByteArrayLiteral("video_size=") + QByteArray::number(w) + 'x' + QByteArray::number(h)
                            + ":pix_fmt=" + av_get_pix_fmt_name(fmt) + ":time_base=1/100:pixel_aspect=1/1";
    AVFilterContext *ctx = nullptr;
    if (avfilter_graph_create_filter(&ctx, avfilter_get_by_name("buffer"), name, args.constData(), nullptr, graph) < 0)
        return nullptr;
    return ctx;
}

}

qint64 OfflineRenderer::frameCount(qint64 durationNs, int fpsNum, int fpsDen)
{
    return std::max<qint64>(1, durationNs * fpsNum / (kNs * fpsDen));
}

qint64 OfflineRenderer::frameTimeNs(qint64 index, int fpsNum, int fpsDen)
{
    return index * kNs * fpsDen / fpsNum;
}

OfflineResult OfflineRenderer::run(const OfflineJob &job, QOffscreenSurface *surface, const std::atomic_bool &cancel,
                                   const Progress &progress)
{
    OfflineResult result;
    if (!job.take || job.plan.layers.isEmpty() || job.plan.timeMap.isEmpty()) {
        result.error = tr("There is nothing to export.");
        return result;
    }
    result = job.plan.exportSettings.format == QLatin1String("gif") ? runGif(job, surface, cancel, progress)
                                                                    : runVideo(job, surface, cancel, progress);
    if (!result.ok)
        QFile::remove(job.outputPath);
    return result;
}

OfflineResult OfflineRenderer::runVideo(const OfflineJob &job, QOffscreenSurface *surface,
                                        const std::atomic_bool &cancel, const Progress &progress)
{
    OfflineResult result;
    const ExportSettings &es = job.plan.exportSettings;
    const int fps = std::max(1, es.fps);

    ComposeRenderer renderer;
    renderer.useSurface(surface);
    renderer.setTake(job.take);
    renderer.setPlan(job.plan);
    if (!renderer.isValid()) {
        result.error = tr("No OpenGL context is available for rendering.");
        return result;
    }

    AudioFeed audio;
    const bool withAudio = audio.open(job);

    QString encoderError;
    VideoEncoder encoder;
    QObject::connect(&encoder, &VideoEncoder::errorOccurred, &encoder, [&](const QString &m) { encoderError = m; },
                     Qt::DirectConnection);
    VideoEncoder::Config config;
    config.outputPath = job.outputPath;
    config.width = es.width;
    config.height = es.height;
    config.fps = fps;
    config.codec = es.codec;
    config.encoder = es.deterministic ? QStringLiteral("software") : job.encoder;
    config.threads = es.deterministic ? 1 : 0;
    config.finalMp4 = true;
    config.highQuality = true;
    config.audioSampleRate = withAudio ? kAudioRate : 0;
    if (!encoder.open(config)) {
        result.error = encoderError.isEmpty() ? tr("Could not start the encoder.") : encoderError;
        return result;
    }

    const QSize size(encoder.width(), encoder.height());
    const qint64 total = frameCount(job.plan.timeMap.outputDurationNs(), fps);
    bool failed = false;
    const auto submit = [&](qint64 index, const QImage &image) {
        if (image.isNull() || !encoder.submitFrame(image, index))
            return false;
        return !withAudio || audio.pump(encoder, frameTimeNs(index + 1, fps));
    };

    for (qint64 i = 0; i < total && !failed; ++i) {
        if (cancel.load()) {
            encoder.abort();
            result.cancelled = true;
            return result;
        }
        if (!renderer.renderFrame(frameTimeNs(i, fps), size) || !renderer.beginReadback(int(i & 1))) {
            result.error = tr("Rendering a frame failed.");
            failed = true;
            break;
        }
        if (i > 0 && !submit(i - 1, renderer.finishReadback(int((i - 1) & 1))))
            failed = true;
        if (progress)
            progress(double(i + 1) / double(total + 1));
    }
    if (!failed && !submit(total - 1, renderer.finishReadback(int((total - 1) & 1))))
        failed = true;
    if (!failed && withAudio && !audio.pump(encoder, -1))
        failed = true;
    if (failed) {
        encoder.abort();
        if (result.error.isEmpty())
            result.error = encoderError.isEmpty() ? tr("Encoding failed.") : encoderError;
        return result;
    }
    const int written = encoder.close();
    if (written != total) {
        result.error = encoderError.isEmpty() ? tr("The encoder wrote %1 of %2 frames.").arg(written).arg(total)
                                              : encoderError;
        return result;
    }
    if (progress)
        progress(1.0);
    result.ok = true;
    result.frames = total;
    return result;
}

// The palette is built from up to 48 frames spread over the whole clip (palettegen, full stats)
// before the real pass, instead of a second render of every frame or all frames held in memory.
// A clip that changes colour part-way keeps colours from every part, and the cost is 48 extra
// frame renders.
OfflineResult OfflineRenderer::runGif(const OfflineJob &job, QOffscreenSurface *surface,
                                      const std::atomic_bool &cancel, const Progress &progress)
{
    OfflineResult result;
    const ExportSettings &es = job.plan.exportSettings;
    const int fps = std::clamp(es.fps, 1, kGifMaxFps);
    const QSize size(std::max(2, es.width), std::max(2, es.height));
    const qint64 total = frameCount(job.plan.timeMap.outputDurationNs(), fps);

    ComposeRenderer renderer;
    renderer.useSurface(surface);
    renderer.setTake(job.take);
    renderer.setPlan(job.plan);
    if (!renderer.isValid()) {
        result.error = tr("No OpenGL context is available for rendering.");
        return result;
    }
    const auto grab = [&](qint64 index) {
        if (!renderer.renderFrame(frameTimeNs(index, fps), size))
            return QImage();
        return renderer.image();
    };

    AVFrame *palette = nullptr;
    {
        FilterGraph g;
        g.graph = avfilter_graph_alloc();
        AVFilterContext *src = makeSource(g.graph, "in", size.width(), size.height(), AV_PIX_FMT_RGBA);
        AVFilterContext *gen = nullptr;
        AVFilterContext *sink = nullptr;
        if (!src
            || avfilter_graph_create_filter(&gen, avfilter_get_by_name("palettegen"), "gen", "stats_mode=full",
                                            nullptr, g.graph) < 0
            || avfilter_graph_create_filter(&sink, avfilter_get_by_name("buffersink"), "out", nullptr, nullptr, g.graph) < 0
            || avfilter_link(src, 0, gen, 0) < 0 || avfilter_link(gen, 0, sink, 0) < 0
            || avfilter_graph_config(g.graph, nullptr) < 0) {
            result.error = tr("Could not build the GIF palette filter.");
            return result;
        }
        const qint64 samples = std::min<qint64>(total, kGifPaletteSamples);
        for (qint64 k = 0; k < samples; ++k) {
            if (cancel.load()) {
                result.cancelled = true;
                return result;
            }
            const qint64 index = samples > 1 ? k * (total - 1) / (samples - 1) : 0;
            const QImage img = grab(index);
            AVFrame *f = img.isNull() ? nullptr : wrapRgba(img, k);
            if (!f) {
                result.error = tr("Rendering a frame failed.");
                return result;
            }
            const int rc = av_buffersrc_add_frame(src, f);
            av_frame_free(&f);
            if (rc < 0) {
                result.error = avError(rc);
                return result;
            }
            if (progress)
                progress(0.05 * double(k + 1) / double(samples));
        }
        if (const int rc = av_buffersrc_add_frame(src, nullptr); rc < 0) {
            result.error = avError(rc);
            return result;
        }
        palette = av_frame_alloc();
        if (av_buffersink_get_frame(sink, palette) < 0) {
            av_frame_free(&palette);
            result.error = tr("Could not build the GIF palette.");
            return result;
        }
    }

    FilterGraph g;
    g.graph = avfilter_graph_alloc();
    AVFilterContext *src = makeSource(g.graph, "in", size.width(), size.height(), AV_PIX_FMT_RGBA);
    AVFilterContext *palSrc = makeSource(g.graph, "pal", palette->width, palette->height, AVPixelFormat(palette->format));
    AVFilterContext *use = nullptr;
    AVFilterContext *sink = nullptr;
    const QByteArray useArgs = QByteArrayLiteral("dither=") + es.gifDither.toLatin1();
    if (!src || !palSrc
        || avfilter_graph_create_filter(&use, avfilter_get_by_name("paletteuse"), "use", useArgs.constData(), nullptr, g.graph) < 0
        || avfilter_graph_create_filter(&sink, avfilter_get_by_name("buffersink"), "out", nullptr, nullptr, g.graph) < 0
        || avfilter_link(src, 0, use, 0) < 0 || avfilter_link(palSrc, 0, use, 1) < 0
        || avfilter_link(use, 0, sink, 0) < 0 || avfilter_graph_config(g.graph, nullptr) < 0) {
        av_frame_free(&palette);
        result.error = tr("Could not build the GIF filter.");
        return result;
    }
    palette->pts = 0;
    const int palRc = av_buffersrc_add_frame(palSrc, palette);
    const int palEofRc = palRc < 0 ? palRc : av_buffersrc_add_frame(palSrc, nullptr);
    av_frame_free(&palette);
    if (palEofRc < 0) {
        // paletteuse without its palette does not fail — it produces a GIF with the wrong colours,
        // so this has to stop the export rather than carry on quietly.
        result.error = avError(palEofRc);
        return result;
    }

    const QByteArray path = job.outputPath.toUtf8();
    AVFormatContext *fmt = nullptr;
    AVCodecContext *enc = nullptr;
    const auto cleanup = [&] {
        avcodec_free_context(&enc);
        if (fmt) {
            if (fmt->pb)
                avio_closep(&fmt->pb);
            avformat_free_context(fmt);
            fmt = nullptr;
        }
    };
    const AVCodec *codec = avcodec_find_encoder(AV_CODEC_ID_GIF);
    if (!codec || avformat_alloc_output_context2(&fmt, nullptr, "gif", path.constData()) < 0) {
        result.error = tr("Could not create the GIF writer.");
        return result;
    }
    enc = avcodec_alloc_context3(codec);
    enc->width = size.width();
    enc->height = size.height();
    enc->pix_fmt = AV_PIX_FMT_PAL8;
    enc->time_base = AVRational{1, 100};
    AVStream *stream = avformat_new_stream(fmt, nullptr);
    AVDictionary *muxOpts = nullptr;
    av_dict_set(&muxOpts, "loop", es.gifLoop ? "0" : "-1", 0);
    int rc = avcodec_open2(enc, codec, nullptr);
    if (rc >= 0 && stream) {
        stream->time_base = enc->time_base;
        avcodec_parameters_from_context(stream->codecpar, enc);
        rc = avio_open(&fmt->pb, path.constData(), AVIO_FLAG_WRITE);
    }
    if (rc >= 0)
        rc = avformat_write_header(fmt, &muxOpts);
    av_dict_free(&muxOpts);
    if (rc < 0 || !stream) {
        cleanup();
        result.error = tr("Could not open the GIF file: %1").arg(avError(rc));
        return result;
    }

    AVPacket *pkt = av_packet_alloc();
    AVFrame *filtered = av_frame_alloc();
    qint64 written = 0;
    const auto drainEncoder = [&] {
        while (avcodec_receive_packet(enc, pkt) == 0) {
            av_packet_rescale_ts(pkt, enc->time_base, stream->time_base);
            pkt->stream_index = stream->index;
            av_interleaved_write_frame(fmt, pkt);
            av_packet_unref(pkt);
        }
    };
    const auto drainFilter = [&] {
        while (av_buffersink_get_frame(sink, filtered) >= 0) {
            filtered->pts = gifPts(written, fps);
            filtered->duration = (written + 1 < total ? gifPts(written + 1, fps) : gifPts(total, fps)) - filtered->pts;
            filtered->pict_type = AV_PICTURE_TYPE_NONE;
            avcodec_send_frame(enc, filtered);
            av_frame_unref(filtered);
            ++written;
            drainEncoder();
        }
    };

    bool failed = false;
    for (qint64 i = 0; i < total && !failed; ++i) {
        if (cancel.load()) {
            result.cancelled = true;
            failed = true;
            break;
        }
        const QImage img = grab(i);
        AVFrame *f = img.isNull() ? nullptr : wrapRgba(img, gifPts(i, fps));
        if (!f || av_buffersrc_add_frame(src, f) < 0) {
            result.error = tr("Rendering a frame failed.");
            failed = true;
        }
        av_frame_free(&f);
        drainFilter();
        if (progress)
            progress(0.05 + 0.95 * double(i + 1) / double(total + 1));
    }
    if (!failed) {
        if (const int rc = av_buffersrc_add_frame(src, nullptr); rc < 0) {
            result.error = avError(rc);
            failed = true;
        } else {
            drainFilter();
            avcodec_send_frame(enc, nullptr);
            drainEncoder();
            av_write_trailer(fmt);
        }
    }
    av_frame_free(&filtered);
    av_packet_free(&pkt);
    cleanup();
    if (failed)
        return result;
    if (written != total) {
        result.error = tr("The GIF has %1 of %2 frames.").arg(written).arg(total);
        return result;
    }
    if (progress)
        progress(1.0);
    result.ok = true;
    result.frames = total;
    return result;
}
