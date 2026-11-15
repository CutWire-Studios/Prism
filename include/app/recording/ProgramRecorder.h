#pragma once

#include <QObject>
#include <QString>
#include <QVector>
#include <QElapsedTimer>
#include <QImage>
#include <QJsonDocument>

#include "app/recording/VideoEncoder.h"

/// Encodes the program compositor feed to disk via FFmpeg (H.264 by default; HEVC and AV1 on
/// request; MKV by default, MP4 on request), on a hardware encoder where one is available and
/// chosen, falling back through the other vendors to the software encoder for the codec.
class ProgramRecorder : public QObject {
    Q_OBJECT

public:
    struct Marker {
        qint64  timeMs = 0;
        QString label;
    };

    using EncoderOption = VideoEncoder::EncoderOption;
    using CodecOption = VideoEncoder::CodecOption;

    /// "auto" first, then the encoders for `codec` that open on this machine, in fallback order
    /// (NVENC, Quick Sync, AMF, VAAPI, VideoToolbox, software). An empty `codec` means
    /// codecSetting().
    static QList<EncoderOption> availableEncoders(const QString &codec = {});
    /// QSettings "recording/videoEncoder"; "auto" when unset. The legacy id "x264" reads as
    /// "software".
    static QString encoderSetting();
    static void setEncoderSetting(const QString &id);

    /// The codecs this FFmpeg build has any encoder for, H.264 first.
    static QList<CodecOption> availableCodecs();
    /// QSettings "recording/videoCodec"; "h264" when unset or unknown.
    static QString codecSetting();
    static void setCodecSetting(const QString &id);

    /// QSettings "recording/container": "mkv" (default) or "mp4".
    static QString containerSetting();
    static void setContainerSetting(const QString &id);
    /// "mkv" or "mp4"; anything else is "mkv". Both carry H.264, HEVC and AV1. MKV is the default
    /// because it survives a crash mid-recording; MP4 is written fragmented to approximate that.
    static QString resolveContainer(const QString &requested);

    explicit ProgramRecorder(QObject *parent = nullptr);
    ~ProgramRecorder() override;

    static QString defaultOutputDir();
    static QString defaultOutputPath();
    /// Extension follows the stored container choice (MKV unless the user picked MP4).
    static QString makeOutputPath(const QString &dir, const QString &stem, const QString &suffix);

    static QJsonDocument buildMarkersJson(const QString &videoPath, const QVector<Marker> &markers,
                                          const QString &trackLabel, qint64 durationMs, int frameRate);

    bool isRecording() const { return m_recording; }
    QString outputPath() const { return m_outputPath; }
    QString markersPath() const { return m_markersPath; }
    QString trackLabel() const { return m_trackLabel; }
    qint64 recordingDurationMs() const;
    const QVector<Marker> &markers() const { return m_markers; }
    int capturedFrameCount() const { return m_encoder.frameCount(); }
    /// The encoder the current (or last) recording ended up on.
    QString encoderLabel() const { return m_encoder.encoderLabel(); }
    bool startRecording(const QString &outputPath, const QString &trackLabel = {},
                        bool writeMarkersOnStop = true,
                        int width = 1280, int height = 720);
    void stopRecording();

    void submitFrame(const QImage &frame);
    void addMarker(const QString &label);

signals:
    void recordingChanged(bool recording);
    void errorOccurred(const QString &message);

private:
    void writeMarkersFile() const;

    VideoEncoder m_encoder{this};
    bool     m_recording = false;
    bool     m_writeMarkersOnStop = true;
    QString  m_trackLabel;
    QString  m_outputPath;
    QString  m_markersPath;
    QVector<Marker> m_markers;
    QElapsedTimer   m_timer;
    qint64          m_lastDurationMs = 0;
    int64_t         m_lastPts = -1;   // wall-clock PTS guard (monotonic)

    static constexpr int kFps = 30;
};
