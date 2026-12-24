#pragma once

#include "app/compose/AudioMixdown.h"
#include "core/media/PcmResampler.h"

#include <QAudioFormat>
#include <QByteArray>
#include <QObject>
#include <QTimer>

#include <memory>

class QAudioSink;
class QIODevice;

/// Plays an AudioMixdown through the default output, mixing it in small chunks as the device
/// asks for them. positionNs() is the output time of the sample leaving the speakers, which is
/// what the preview's playhead follows.
class AudioPreview : public QObject {
    Q_OBJECT

public:
    explicit AudioPreview(QObject *parent = nullptr);
    ~AudioPreview() override;

    void setMixdown(std::shared_ptr<AudioMixdown> mixdown);
    bool hasAudio() const { return m_mixdown && m_mixdown->hasAudio(); }
    /// False when there is no audio or no usable output device.
    bool start(qint64 outputNs);
    void stop();
    bool isActive() const { return m_sink != nullptr; }
    qint64 positionNs() const;
    /// Whether everything has been mixed and has left the buffers.
    bool finished() const;

signals:
    /// The output device stopped on its own, usually because it was unplugged or switched away.
    /// The preview has already torn itself down; the caller should carry on without audio.
    void deviceLost();

private:
    void pump();

    std::shared_ptr<AudioMixdown> m_mixdown;
    std::unique_ptr<QAudioSink> m_sink;
    QIODevice *m_device = nullptr;
    QAudioFormat m_format;
    PcmResampler m_resampler;
    bool m_resample = false;
    QByteArray m_residual;
    QTimer m_timer;
    qint64 m_startFrame = 0;
    qint64 m_pushedFrames = 0;
};
