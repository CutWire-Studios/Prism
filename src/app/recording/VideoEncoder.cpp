#include "app/recording/VideoEncoder.h"

#include "core/media/GpuDevice.h"
#include "core/media/HwAccel.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/hwcontext.h>
#include <libavutil/channel_layout.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libavutil/error.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

#include <QByteArray>
#include <QImage>
#include <algorithm>

namespace {

enum class HwBackend { None, Nvenc, Qsv, Amf, Vaapi, VideoToolbox };

enum Codec { CodecH264, CodecHevc, CodecAv1, CodecCount };

struct CodecDef {
    const char *id;
    const char *label;
    AVCodecID avId;
    int quality;  // constant-quality value for hardware encoders, in each family's own scale
};

const CodecDef kCodecs[CodecCount] = {
    {"h264", "H.264", AV_CODEC_ID_H264, 23},
    {"hevc", "H.265 (HEVC)", AV_CODEC_ID_HEVC, 28},
    {"av1", "AV1", AV_CODEC_ID_AV1, 30},
};

// One row per encoder family, with the FFmpeg encoder it uses for each codec (nullptr: none).
// Hardware first: Auto tries them in this order and settles on the first that opens. The
// software row is the floor, falling through to whatever encoder FFmpeg has for the codec when
// the preferred library (x264, x265, SVT-AV1) was not built in.
struct VendorDef {
    const char *id;
    const char *label;
    HwBackend hw;
    const char *encoder[CodecCount];
};

const VendorDef kVendors[] = {
    {"nvenc", "NVIDIA NVENC", HwBackend::Nvenc, {"h264_nvenc", "hevc_nvenc", "av1_nvenc"}},
    {"qsv", "Intel Quick Sync", HwBackend::Qsv, {"h264_qsv", "hevc_qsv", "av1_qsv"}},
    {"amf", "AMD AMF", HwBackend::Amf, {"h264_amf", "hevc_amf", "av1_amf"}},
    {"vaapi", "VAAPI", HwBackend::Vaapi, {"h264_vaapi", "hevc_vaapi", "av1_vaapi"}},
    {"videotoolbox", "Apple VideoToolbox", HwBackend::VideoToolbox,
     {"h264_videotoolbox", "hevc_videotoolbox", nullptr}},
    {"software", "Software", HwBackend::None, {"libx264", "libx265", "libsvtav1"}},
};
constexpr int kVendorCount = int(sizeof(kVendors) / sizeof(kVendors[0]));


int codecIndex(const QString &id)
{
    for (int i = 0; i < CodecCount; ++i) {
        if (id == QLatin1String(kCodecs[i].id))
            return i;
    }
    return CodecH264;
}

AVHWDeviceType hwDeviceType(HwBackend hw)
{
    switch (hw) {
    case HwBackend::Nvenc:        return AV_HWDEVICE_TYPE_CUDA;
    case HwBackend::Qsv:          return AV_HWDEVICE_TYPE_QSV;
    case HwBackend::Amf:          return AV_HWDEVICE_TYPE_D3D11VA;
    case HwBackend::Vaapi:        return AV_HWDEVICE_TYPE_VAAPI;
    case HwBackend::VideoToolbox: return AV_HWDEVICE_TYPE_VIDEOTOOLBOX;
    case HwBackend::None:         break;
    }
    return AV_HWDEVICE_TYPE_NONE;
}

// Which device to hand av_hwdevice_ctx_create for an encoder; empty is FFmpeg's default.
//
// AMF maps to a D3D11VA device, which opens on any vendor's adapter, but the AMF runtime refuses
// to initialise on anyone else's. The decode answer (the adapter OpenGL draws on) is the wrong one
// here: on a hybrid laptop that is the NVIDIA card and "AMD AMF" would fail on a machine with a
// perfectly good AMD encoder. NVENC needs nothing (CUDA enumerates NVIDIA GPUs itself) and QSV's
// device string is a child-device spec, not a DXGI index.
QByteArray encoderDeviceString(HwBackend hw)
{
#if defined(Q_OS_WIN)
    if (hw == HwBackend::Amf) {
        constexpr quint16 kPciVendorAmd = 0x1002;
        const int index = prism::gpu::adapterIndexForVendorId(kPciVendorAmd);
        if (index >= 0)
            return QByteArray::number(index);
    }
#else
    Q_UNUSED(hw);
#endif
    return {};
}

bool hwBackendOnThisOs(HwBackend hw)
{
    if (hw == HwBackend::None)
        return true;
#if defined(Q_OS_WIN)
    return hw == HwBackend::Nvenc || hw == HwBackend::Qsv || hw == HwBackend::Amf;
#elif defined(Q_OS_MACOS)
    return hw == HwBackend::VideoToolbox;
#else
    return hw == HwBackend::Nvenc || hw == HwBackend::Qsv || hw == HwBackend::Vaapi;
#endif
}

bool encoderUsable(const VendorDef &def, int codec)
{
    if (!def.encoder[codec] || !avcodec_find_encoder_by_name(def.encoder[codec]))
        return false;
    if (def.hw == HwBackend::None)
        return true;
    if (!hwBackendOnThisOs(def.hw) || prism::hwaccel::disabledByEnv())
        return false;
    const QByteArray device = encoderDeviceString(def.hw);
#if defined(Q_OS_WIN)
    // Empty means no AMD adapter is installed at all, and D3D11VA would happily open on someone
    // else's and let AMF fail later.
    if (def.hw == HwBackend::Amf && device.isEmpty())
        return false;
#endif
    return prism::hwaccel::deviceAvailable(hwDeviceType(def.hw), device);
}

QString vendorLabel(const VendorDef &def, int codec)
{
    if (def.hw != HwBackend::None)
        return QString::fromLatin1(def.label);
    switch (codec) {
    case CodecHevc: return QStringLiteral("Software (x265)");
    case CodecAv1:  return QStringLiteral("Software (SVT-AV1)");
    default:        return QStringLiteral("Software (x264)");
    }
}

// NV12 when the encoder takes system-memory frames (NVENC, QSV, AMF, VideoToolbox all do),
// otherwise its hardware surface format (VAAPI), which needs an upload per frame.
AVPixelFormat pickEncodePixFmt(const AVCodec *codec, HwBackend hw)
{
    const void *configs = nullptr;
    if (avcodec_get_supported_config(nullptr, codec, AV_CODEC_CONFIG_PIX_FORMAT, 0, &configs,
                                     nullptr) >= 0 && configs) {
        for (auto *p = static_cast<const AVPixelFormat *>(configs); *p != AV_PIX_FMT_NONE; ++p) {
            if (*p == AV_PIX_FMT_NV12)
                return AV_PIX_FMT_NV12;
        }
    }
    const AVHWDeviceType type = hwDeviceType(hw);
    for (int i = 0;; ++i) {
        const AVCodecHWConfig *config = avcodec_get_hw_config(codec, i);
        if (!config)
            break;
        if ((config->methods
             & (AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX | AV_CODEC_HW_CONFIG_METHOD_HW_FRAMES_CTX))
            && config->device_type == type && config->pix_fmt != AV_PIX_FMT_NONE)
            return config->pix_fmt;
    }
    return AV_PIX_FMT_NV12;
}

bool setupHwFrames(AVCodecContext *ctx, AVBufferRef *device, AVPixelFormat hwPixFmt, int w, int h)
{
    AVBufferRef *framesRef = av_hwframe_ctx_alloc(device);
    if (!framesRef)
        return false;
    auto *frames = reinterpret_cast<AVHWFramesContext *>(framesRef->data);
    frames->format = hwPixFmt;
    frames->sw_format = AV_PIX_FMT_NV12;
    frames->width = w;
    frames->height = h;
    frames->initial_pool_size = 20;
    if (av_hwframe_ctx_init(framesRef) < 0) {
        av_buffer_unref(&framesRef);
        return false;
    }
    ctx->hw_frames_ctx = framesRef;
    return true;
}

// Low-latency, constant-quality settings per vendor, adapted from Drift's export rate control.
void applyEncoderOptions(AVCodecContext *ctx, HwBackend hw, int codec, AVDictionary **opts,
                         bool highQuality, int threads)
{
    void *priv = ctx->priv_data;
    const int quality = kCodecs[codec].quality;
    switch (hw) {
    case HwBackend::Nvenc:
        av_opt_set(priv, "preset", "p1", 0);
        av_opt_set(priv, "tune", "ll", 0);
        av_opt_set(priv, "rc", "vbr", 0);
        av_opt_set_int(priv, "cq", quality, 0);
        ctx->bit_rate = 0;
        break;
    case HwBackend::Qsv:
        av_opt_set(priv, "preset", "veryfast", 0);
        ctx->global_quality = quality;
        break;
    case HwBackend::Amf:
        av_opt_set(priv, "usage", "lowlatency", 0);
        av_opt_set(priv, "quality", "speed", 0);
        av_opt_set(priv, "rc", "cqp", 0);
        av_opt_set_int(priv, "qp_i", quality, 0);
        av_opt_set_int(priv, "qp_p", quality, 0);
        break;
    case HwBackend::Vaapi:
        av_opt_set(priv, "rc_mode", "CQP", 0);
        av_opt_set_int(priv, "qp", quality, 0);
        ctx->global_quality = quality;
        break;
    case HwBackend::VideoToolbox:
        // Hardware only: a silent software fallback inside VideoToolbox would defeat the point of
        // choosing it, and openEncoder's own candidate list already ends in x264/x265/SVT-AV1.
        av_opt_set_int(priv, "allow_sw", 0, 0);
        av_opt_set_int(priv, "realtime", 1, 0);
        ctx->flags |= AV_CODEC_FLAG_QSCALE;
#ifndef FF_QP2LAMBDA
        ctx->global_quality = quality * 118;
#else
        ctx->global_quality = quality * FF_QP2LAMBDA;
#endif
        break;
    case HwBackend::None:
        if (threads > 0)
            ctx->thread_count = threads;
        switch (codec) {
        case CodecHevc:
            av_dict_set(opts, "preset", highQuality ? "medium" : "ultrafast", 0);
            if (!highQuality)
                av_dict_set(opts, "tune", "zerolatency", 0);
            av_dict_set(opts, "x265-params",
                        threads == 1 ? "log-level=error:frame-threads=1:pools=none" : "log-level=error", 0);
            break;
        case CodecAv1:
            // 10 and up are SVT-AV1's real-time presets.
            av_dict_set(opts, "preset", highQuality ? "8" : "10", 0);
            av_dict_set(opts, "crf", highQuality ? "30" : "35", 0);
            break;
        default:
            if (highQuality) {
                av_dict_set(opts, "preset", "medium", 0);
                av_dict_set(opts, "crf", "20", 0);
            } else {
                av_dict_set(opts, "preset", "ultrafast", 0);
                av_dict_set(opts, "tune", "zerolatency", 0);
                av_dict_set(opts, "profile", "baseline", 0);
            }
            if (threads > 0)
                av_dict_set_int(opts, "threads", threads, 0);
            break;
        }
        break;
    }
}

} // namespace

QList<VideoEncoder::EncoderOption> VideoEncoder::availableEncoders(const QString &codecId)
{
    const int codec = codecIndex(codecId);
    QList<EncoderOption> out;
    out.append({QStringLiteral("auto"), QObject::tr("Auto (hardware when available)")});
    for (const VendorDef &def : kVendors) {
        if (encoderUsable(def, codec))
            out.append({QString::fromLatin1(def.id), vendorLabel(def, codec)});
    }
    return out;
}

QList<VideoEncoder::CodecOption> VideoEncoder::availableCodecs()
{
    QList<CodecOption> out;
    for (int codec = 0; codec < CodecCount; ++codec) {
        // H.264 is always listed: it is the default and the recorder reports its own error when
        // the build has no encoder at all.
        bool any = codec == CodecH264 || avcodec_find_encoder(kCodecs[codec].avId);
        for (const VendorDef &def : kVendors)
            any = any || encoderUsable(def, codec);
        if (any)
            out.append({QString::fromLatin1(kCodecs[codec].id), QString::fromLatin1(kCodecs[codec].label)});
    }
    return out;
}


QString VideoEncoder::normalizeCodec(const QString &id)
{
    return QString::fromLatin1(kCodecs[codecIndex(id)].id);
}

VideoEncoder::VideoEncoder(QObject *parent)
    : QObject(parent)
{
}

VideoEncoder::~VideoEncoder()
{
    close();
}

bool VideoEncoder::open(const Config &config)
{
    close();

    // libx264/yuv420p requires even dimensions.
    m_width  = std::max(2, config.width  - (config.width  % 2));
    m_height = std::max(2, config.height - (config.height % 2));
    m_fps = std::max(1, config.fps);
    m_outputPath = config.outputPath;
    m_frameIndex = 0;
    m_finalMp4 = config.finalMp4;
    m_highQuality = config.highQuality;
    m_threads = config.threads;
    m_audioRate = config.audioSampleRate;
    m_audioBitrate = config.audioBitrate;
    m_audioPending.clear();
    m_audioPts = 0;

    // The chosen encoder first, then everything after it in the table as fallbacks, ending at the
    // software encoder. An explicit software choice skips hardware entirely.
    m_codec = codecIndex(config.codec);
    m_mp4 = m_outputPath.endsWith(QStringLiteral(".mp4"), Qt::CaseInsensitive);
    m_candidates.clear();
    m_candidate = -1;
    int first = 0;
    for (int i = 0; i < kVendorCount; ++i) {
        if (config.encoder == QLatin1String(kVendors[i].id))
            first = i;
    }
    for (int i = first; i < kVendorCount; ++i) {
        if (encoderUsable(kVendors[i], m_codec))
            m_candidates.append(i);
    }

    if (!openPipeline()) {
        cleanup();
        return false;
    }
    m_open = true;
    return true;
}

int VideoEncoder::close()
{
    if (!m_open)
        return 0;
    const int framesWritten = static_cast<int>(m_frameIndex);
    flushEncoder();
    if (m_audioCtx && framesWritten > 0) {
        if (!m_audioPending.empty())
            encodeAudioFrame(m_audioPending.data(), int(m_audioPending.size() / 2));
        m_audioPending.clear();
        avcodec_send_frame(m_audioCtx, nullptr);
        drainAudioPackets();
    }
    if (m_fmtCtx && framesWritten > 0)
        av_write_trailer(m_fmtCtx);
    cleanup();
    m_open = false;
    return framesWritten;
}

void VideoEncoder::abort()
{
    if (!m_open)
        return;
    cleanup();
    m_open = false;
}

bool VideoEncoder::submitFrame(const QImage &frame, qint64 ptsIndex)
{
    if (!m_open || !m_codecCtx || !m_swsCtx || !m_yuvFrame)
        return false;

    QImage rgb = frame;
    if (rgb.format() != QImage::Format_RGB888)
        rgb = rgb.convertToFormat(QImage::Format_RGB888);
    if (rgb.width() != m_width || rgb.height() != m_height) {
        rgb = rgb.scaled(m_width, m_height, Qt::IgnoreAspectRatio, Qt::FastTransformation);
        if (rgb.format() != QImage::Format_RGB888)
            rgb = rgb.convertToFormat(QImage::Format_RGB888);
    }

    const uint8_t *srcSlice[1] = { rgb.constBits() };
    int srcStride[1] = { static_cast<int>(rgb.bytesPerLine()) };
    sws_scale(m_swsCtx, srcSlice, srcStride, 0, m_height,
              m_yuvFrame->data, m_yuvFrame->linesize);
    m_yuvFrame->pts = ptsIndex;

    if (sendFrame(m_yuvFrame)) {
        ++m_frameIndex;
        return true;
    }
    // A hardware encoder can open cleanly and still refuse its first frame (an unsupported size,
    // a busy session limit). Nothing is in the file yet, so start it over on the next candidate.
    if (m_frameIndex > 0 || m_candidate >= m_candidates.size())
        return false;
    qWarning("VideoEncoder: %s refused the first frame, falling back",
             qUtf8Printable(m_encoderLabel));
    if (m_candidate >= 0 && m_candidate < m_candidates.size()
        && kVendors[m_candidates[m_candidate]].hw != HwBackend::None) {
        prism::hwaccel::reportFailure(prism::hwaccel::AccelerationFailure::Stage::Encode,
                                      m_encoderLabel, QStringLiteral("refused the first frame"));
    }
    cleanup();
    if (!openPipeline()) {
        cleanup();
        return false;
    }
    const uint8_t *retrySlice[1] = { rgb.constBits() };
    sws_scale(m_swsCtx, retrySlice, srcStride, 0, m_height, m_yuvFrame->data, m_yuvFrame->linesize);
    m_yuvFrame->pts = ptsIndex;
    if (sendFrame(m_yuvFrame)) {
        ++m_frameIndex;
        return true;
    }
    return false;
}

// Opens the output file and the next encoder candidate that works. Called again, after cleanup(),
// when a hardware encoder opened but refused the first frame — nothing has been written then.
bool VideoEncoder::openPipeline() {
    const QByteArray pathUtf8 = m_outputPath.toUtf8();

    if (avformat_alloc_output_context2(&m_fmtCtx, nullptr, m_mp4 ? "mp4" : "matroska",
                                       pathUtf8.constData()) < 0) {
        emit errorOccurred(tr("Could not create output file format."));
        return false;
    }

    bool opened = false;
    while (!opened && ++m_candidate < m_candidates.size())
        opened = openEncoder(m_candidates[m_candidate]);
    if (!opened) {
        // Last resort for builds without the preferred software library: whatever encoder FFmpeg
        // has for this codec.
        opened = openEncoder(-1);
    }
    if (!opened) {
        emit errorOccurred(tr("Could not open a %1 encoder.")
                               .arg(QString::fromLatin1(kCodecs[m_codec].label)));
        return false;
    }

    m_stream = avformat_new_stream(m_fmtCtx, nullptr);
    if (!m_stream) {
        emit errorOccurred(tr("Could not create video stream."));
        return false;
    }
    m_stream->time_base = m_codecCtx->time_base;
    m_stream->avg_frame_rate = AVRational{m_fps, 1};
    m_stream->r_frame_rate   = AVRational{m_fps, 1};
    avcodec_parameters_from_context(m_stream->codecpar, m_codecCtx);
    // QuickTime and Apple players only recognise HEVC in MP4 under the hvc1 tag.
    if (m_mp4 && m_codec == CodecHevc)
        m_stream->codecpar->codec_tag = MKTAG('h', 'v', 'c', '1');

    if (!(m_fmtCtx->oformat->flags & AVFMT_NOFILE)) {
        if (avio_open(&m_fmtCtx->pb, pathUtf8.constData(), AVIO_FLAG_WRITE) < 0) {
            emit errorOccurred(tr("Could not open output file:\n%1").arg(m_outputPath));
            return false;
        }
    }

    if (m_audioRate > 0 && !openAudio())
        return false;

    // Fragmented, so an MP4 cut short by a crash or a power loss still plays up to that point;
    // a finished export is a plain MP4 with its index in front.
    AVDictionary *muxerOpts = nullptr;
    if (m_mp4)
        av_dict_set(&muxerOpts, "movflags",
                    m_finalMp4 ? "+faststart" : "frag_keyframe+empty_moov+default_base_moof", 0);
    const int headerRc = avformat_write_header(m_fmtCtx, &muxerOpts);
    av_dict_free(&muxerOpts);
    if (headerRc < 0) {
        emit errorOccurred(tr("Could not write video header."));
        return false;
    }

    // System-memory frame the RGB input is converted into: NV12 for hardware encoders (and the
    // staging copy for VAAPI's upload), planar 4:2:0 for x264.
    const AVPixelFormat swFormat = m_hwFrame || m_codecCtx->pix_fmt == AV_PIX_FMT_NV12
        ? AV_PIX_FMT_NV12 : AV_PIX_FMT_YUV420P;
    m_yuvFrame = av_frame_alloc();
    m_yuvFrame->format = swFormat;
    m_yuvFrame->width  = m_width;
    m_yuvFrame->height = m_height;
    if (av_frame_get_buffer(m_yuvFrame, 32) < 0) {
        emit errorOccurred(tr("Could not allocate video frame."));
        return false;
    }

    m_swsCtx = sws_getContext(m_width, m_height, AV_PIX_FMT_RGB24,
                              m_width, m_height, swFormat,
                              SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!m_swsCtx) {
        emit errorOccurred(tr("Could not create color converter."));
        return false;
    }

    m_packet = av_packet_alloc();
    return true;
}

// vendorIndex -1 means FFmpeg's default encoder for the codec.
bool VideoEncoder::openEncoder(int vendorIndex) {
    const VendorDef *def = vendorIndex >= 0 ? &kVendors[vendorIndex] : nullptr;
    const HwBackend hw = def ? def->hw : HwBackend::None;
    const AVCodec *codec = def ? avcodec_find_encoder_by_name(def->encoder[m_codec])
                               : avcodec_find_encoder(kCodecs[m_codec].avId);
    if (!codec)
        return false;
    const QString label = def ? (hw == HwBackend::None ? vendorLabel(*def, m_codec)
                                                       : QStringLiteral("%1 %2")
                                                             .arg(QString::fromLatin1(def->label),
                                                                  QString::fromLatin1(kCodecs[m_codec].label)))
                              : QString::fromLatin1(codec->name);

    m_codecCtx = avcodec_alloc_context3(codec);
    m_codecCtx->width      = m_width;
    m_codecCtx->height     = m_height;
    m_codecCtx->time_base  = AVRational{1, m_fps};
    m_codecCtx->framerate  = AVRational{m_fps, 1};
    m_codecCtx->gop_size   = m_fps;
    m_codecCtx->max_b_frames = 0;
    m_codecCtx->pix_fmt    = hw == HwBackend::None ? AV_PIX_FMT_YUV420P : pickEncodePixFmt(codec, hw);
    if (m_fmtCtx->oformat->flags & AVFMT_GLOBALHEADER)
        m_codecCtx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

    const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(m_codecCtx->pix_fmt);
    const bool needsUpload = desc && (desc->flags & AV_PIX_FMT_FLAG_HWACCEL);
    const AVHWDeviceType type = hwDeviceType(hw);
    if (type != AV_HWDEVICE_TYPE_NONE) {
        // Every hardware encoder gets a device handed in, not only the ones that upload: it keeps
        // the encoder on the adapter encoderDeviceString() chose rather than whichever its own
        // default lands on.
        const QByteArray device = encoderDeviceString(hw);
        if (av_hwdevice_ctx_create(&m_hwDevice, type,
                                   device.isEmpty() ? nullptr : device.constData(), nullptr, 0) < 0) {
            avcodec_free_context(&m_codecCtx);
            av_buffer_unref(&m_hwDevice);
            prism::hwaccel::reportFailure(prism::hwaccel::AccelerationFailure::Stage::Encode, label,
                                          QStringLiteral("could not create the device"));
            return false;
        }
        m_codecCtx->hw_device_ctx = av_buffer_ref(m_hwDevice);
        if (needsUpload && !setupHwFrames(m_codecCtx, m_hwDevice, m_codecCtx->pix_fmt, m_width, m_height)) {
            avcodec_free_context(&m_codecCtx);
            av_buffer_unref(&m_hwDevice);
            prism::hwaccel::reportFailure(prism::hwaccel::AccelerationFailure::Stage::Encode, label,
                                          QStringLiteral("could not allocate hardware frames"));
            return false;
        }
    }

    AVDictionary *opts = nullptr;
    applyEncoderOptions(m_codecCtx, hw, m_codec, &opts, m_highQuality, m_threads);
    const int rc = avcodec_open2(m_codecCtx, codec, &opts);
    av_dict_free(&opts);
    if (rc < 0) {
        char err[AV_ERROR_MAX_STRING_SIZE] = {};
        av_strerror(rc, err, sizeof(err));
        qWarning("VideoEncoder: %s did not open (%s), trying the next encoder", codec->name, err);
        if (hw != HwBackend::None) {
            prism::hwaccel::reportFailure(prism::hwaccel::AccelerationFailure::Stage::Encode, label,
                                          QStringLiteral("%1: %2").arg(QString::fromLatin1(codec->name),
                                                                       QString::fromLatin1(err)));
        }
        avcodec_free_context(&m_codecCtx);
        av_buffer_unref(&m_hwDevice);
        return false;
    }
    if (needsUpload)
        m_hwFrame = av_frame_alloc();
    m_encoderLabel = label;
    return true;
}


bool VideoEncoder::openAudio()
{
    const AVCodec *codec = avcodec_find_encoder(AV_CODEC_ID_AAC);
    if (!codec) {
        emit errorOccurred(tr("Could not find an AAC encoder."));
        return false;
    }
    m_audioCtx = avcodec_alloc_context3(codec);
    m_audioCtx->sample_rate = m_audioRate;
    m_audioCtx->sample_fmt = AV_SAMPLE_FMT_FLTP;
    m_audioCtx->bit_rate = m_audioBitrate;
    m_audioCtx->time_base = AVRational{1, m_audioRate};
    av_channel_layout_default(&m_audioCtx->ch_layout, 2);
    if (m_fmtCtx->oformat->flags & AVFMT_GLOBALHEADER)
        m_audioCtx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    if (avcodec_open2(m_audioCtx, codec, nullptr) < 0) {
        emit errorOccurred(tr("Could not open the AAC encoder."));
        return false;
    }
    m_audioStream = avformat_new_stream(m_fmtCtx, nullptr);
    if (!m_audioStream) {
        emit errorOccurred(tr("Could not create audio stream."));
        return false;
    }
    m_audioStream->time_base = m_audioCtx->time_base;
    avcodec_parameters_from_context(m_audioStream->codecpar, m_audioCtx);
    m_audioFrame = av_frame_alloc();
    m_audioFrame->format = AV_SAMPLE_FMT_FLTP;
    m_audioFrame->sample_rate = m_audioRate;
    av_channel_layout_default(&m_audioFrame->ch_layout, 2);
    return true;
}

bool VideoEncoder::submitAudio(const float *interleaved, qint64 frames)
{
    if (!m_open || !m_audioCtx || frames <= 0)
        return m_open && m_audioCtx;
    m_audioPending.insert(m_audioPending.end(), interleaved, interleaved + frames * 2);
    const int size = m_audioCtx->frame_size > 0 ? m_audioCtx->frame_size : 1024;
    int consumed = 0;
    bool ok = true;
    while (ok && m_audioPending.size() - size_t(consumed) * 2 >= size_t(size) * 2) {
        ok = encodeAudioFrame(m_audioPending.data() + size_t(consumed) * 2, size);
        consumed += size;
    }
    m_audioPending.erase(m_audioPending.begin(), m_audioPending.begin() + std::ptrdiff_t(consumed) * 2);
    return ok;
}

bool VideoEncoder::encodeAudioFrame(const float *interleaved, int frames)
{
    av_frame_unref(m_audioFrame);
    m_audioFrame->format = AV_SAMPLE_FMT_FLTP;
    m_audioFrame->sample_rate = m_audioRate;
    m_audioFrame->nb_samples = frames;
    av_channel_layout_default(&m_audioFrame->ch_layout, 2);
    if (av_frame_get_buffer(m_audioFrame, 0) < 0)
        return false;
    auto *left = reinterpret_cast<float *>(m_audioFrame->data[0]);
    auto *right = reinterpret_cast<float *>(m_audioFrame->data[1]);
    for (int i = 0; i < frames; ++i) {
        left[i] = interleaved[i * 2];
        right[i] = interleaved[i * 2 + 1];
    }
    m_audioFrame->pts = m_audioPts;
    m_audioPts += frames;
    if (avcodec_send_frame(m_audioCtx, m_audioFrame) < 0)
        return false;
    return drainAudioPackets();
}

bool VideoEncoder::drainAudioPackets()
{
    AVPacket *packet = av_packet_alloc();
    while (avcodec_receive_packet(m_audioCtx, packet) == 0) {
        av_packet_rescale_ts(packet, m_audioCtx->time_base, m_audioStream->time_base);
        packet->stream_index = m_audioStream->index;
        av_interleaved_write_frame(m_fmtCtx, packet);
        av_packet_unref(packet);
    }
    av_packet_free(&packet);
    return true;
}

bool VideoEncoder::flushEncoder() {
    // Nothing to drain, and h264_vaapi crashes when flushed before its first frame.
    if (!m_codecCtx || !m_packet || m_frameIndex == 0) return true;

    avcodec_send_frame(m_codecCtx, nullptr);
    while (true) {
        const int ret = avcodec_receive_packet(m_codecCtx, m_packet);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF)
            break;
        if (ret < 0)
            return false;

        av_packet_rescale_ts(m_packet, m_codecCtx->time_base, m_stream->time_base);
        m_packet->stream_index = m_stream->index;
        av_interleaved_write_frame(m_fmtCtx, m_packet);
        av_packet_unref(m_packet);
    }
    return true;
}


bool VideoEncoder::sendFrame(AVFrame *frame) {
    AVFrame *toSend = frame;
    if (m_hwFrame) {
        av_frame_unref(m_hwFrame);
        if (av_hwframe_get_buffer(m_codecCtx->hw_frames_ctx, m_hwFrame, 0) < 0
            || av_hwframe_transfer_data(m_hwFrame, frame, 0) < 0)
            return false;
        m_hwFrame->pts = frame->pts;
        toSend = m_hwFrame;
    }
    if (avcodec_send_frame(m_codecCtx, toSend) < 0)
        return false;

    while (avcodec_receive_packet(m_codecCtx, m_packet) == 0) {
        av_packet_rescale_ts(m_packet, m_codecCtx->time_base, m_stream->time_base);
        m_packet->stream_index = m_stream->index;
        av_interleaved_write_frame(m_fmtCtx, m_packet);
        av_packet_unref(m_packet);
    }
    return true;
}


void VideoEncoder::cleanup() {
    if (m_audioFrame)
        av_frame_free(&m_audioFrame);
    if (m_audioCtx)
        avcodec_free_context(&m_audioCtx);
    m_audioStream = nullptr;
    if (m_hwFrame)
        av_frame_free(&m_hwFrame);
    av_buffer_unref(&m_hwDevice);
    if (m_packet) {
        av_packet_free(&m_packet);
        m_packet = nullptr;
    }
    if (m_yuvFrame) {
        av_frame_free(&m_yuvFrame);
        m_yuvFrame = nullptr;
    }
    if (m_swsCtx) {
        sws_freeContext(m_swsCtx);
        m_swsCtx = nullptr;
    }
    if (m_codecCtx) {
        avcodec_free_context(&m_codecCtx);
        m_codecCtx = nullptr;
    }
    if (m_fmtCtx) {
        if (!(m_fmtCtx->oformat->flags & AVFMT_NOFILE) && m_fmtCtx->pb)
            avio_closep(&m_fmtCtx->pb);
        avformat_free_context(m_fmtCtx);
        m_fmtCtx = nullptr;
    }
    m_stream = nullptr;
}

