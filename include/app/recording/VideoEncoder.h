#pragma once

#include <QImage>
#include <QList>
#include <QObject>
#include <QString>

#include <vector>

struct AVBufferRef;
struct AVFormatContext;
struct AVCodecContext;
struct AVStream;
struct SwsContext;
struct AVFrame;
struct AVPacket;

/// FFmpeg video encoder core: opens a file at a fixed size and rate, picks the hardware encoder
/// (falling back through the other vendors to software), and writes frames at caller-supplied
/// presentation indexes (units of 1/fps). No wall clock is read here.
class VideoEncoder : public QObject {
    Q_OBJECT

public:
    struct EncoderOption {
        QString id;     // "auto", "nvenc", "qsv", "amf", "vaapi", "videotoolbox", "software"
        QString label;
    };

    struct CodecOption {
        QString id;     // "h264", "hevc", "av1"
        QString label;
    };

    struct Config {
        QString outputPath;     // ".mp4" selects MP4 (fragmented unless finalMp4), anything else MKV
        int     width   = 1280;
        int     height  = 720;
        int     fps     = 30;
        QString codec   = QStringLiteral("h264");
        QString encoder = QStringLiteral("auto");
        bool    finalMp4 = false;   // non-fragmented MP4 with the index moved to the front
        bool    highQuality = false;    // software: slower preset and a higher profile than live recording
        int     threads = 0;        // software encoders; 0 leaves it to the encoder, 1 is reproducible
        int     audioSampleRate = 0;    // > 0 adds an AAC stereo stream fed through submitAudio()
        int     audioBitrate = 192000;
    };

    static QList<EncoderOption> availableEncoders(const QString &codec);
    static QList<CodecOption> availableCodecs();
    /// Maps an unknown id to "h264".
    static QString normalizeCodec(const QString &id);

    explicit VideoEncoder(QObject *parent = nullptr);
    ~VideoEncoder() override;

    bool open(const Config &config);
    bool isOpen() const { return m_open; }
    /// Flushes and finalises the file; returns the number of frames written.
    int close();
    /// Drops the output without finishing it; the caller removes the file.
    void abort();

    /// `ptsIndex` must increase between calls. Input is converted and scaled to the open size.
    bool submitFrame(const QImage &frame, qint64 ptsIndex);

    /// Interleaved stereo float at the configured audio rate. Call only after the first
    /// submitFrame() has succeeded: a hardware fallback on that frame restarts the file.
    bool submitAudio(const float *interleaved, qint64 frames);

    int frameCount() const { return static_cast<int>(m_frameIndex); }
    QString encoderLabel() const { return m_encoderLabel; }
    int width() const { return m_width; }
    int height() const { return m_height; }

signals:
    void errorOccurred(const QString &message);

private:
    void cleanup();
    bool flushEncoder();
    bool openPipeline();
    bool openEncoder(int vendorIndex);
    bool sendFrame(AVFrame *frame);
    bool openAudio();
    bool encodeAudioFrame(const float *interleaved, int frames);
    bool drainAudioPackets();

    bool     m_open = false;
    QString  m_outputPath;

    AVFormatContext *m_fmtCtx    = nullptr;
    AVCodecContext  *m_codecCtx  = nullptr;
    AVStream        *m_stream    = nullptr;
    SwsContext      *m_swsCtx    = nullptr;
    AVFrame         *m_yuvFrame  = nullptr;
    AVPacket        *m_packet    = nullptr;
    AVBufferRef     *m_hwDevice  = nullptr;
    AVFrame         *m_hwFrame   = nullptr;   // upload target when the encoder takes GPU frames
    QList<int>       m_candidates;            // indexes into the vendor table, in try order
    AVCodecContext  *m_audioCtx   = nullptr;
    AVStream        *m_audioStream = nullptr;
    AVFrame         *m_audioFrame = nullptr;
    std::vector<float> m_audioPending;
    int64_t          m_audioPts   = 0;
    bool             m_finalMp4   = false;
    bool             m_highQuality = false;
    int              m_threads    = 0;
    int              m_audioRate  = 0;
    int              m_audioBitrate = 192000;
    int              m_codec      = 0;
    bool             m_mp4        = false;
    int              m_candidate  = -1;
    QString          m_encoderLabel;
    int64_t          m_frameIndex = 0;

    int m_width  = 1280;
    int m_height = 720;
    int m_fps    = 30;
};
