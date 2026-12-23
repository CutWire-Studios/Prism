#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <memory>
#include <functional>
#include <QVector>
#include "core/media/AudioDecoder.h"
#include "core/media/AudioEffectChain.h"
#include "core/media/AudioLevelMeter.h"
#include "core/media/PcmResampler.h"
#include "core/graph/AudioEffects.h"
#include <QAudioDevice>
#include <QAudioFormat>
#include <QMediaDevices>

class QAudioSink;
class QIODevice;

/// Plays a media file's audio track through a QAudioSink, with volume, mute and
/// a playback delay (for A/V sync). Pulls PCM from an owned AudioDecoder.
class AudioPlayer : public QObject {
    Q_OBJECT

public:
    explicit AudioPlayer(QObject *parent = nullptr);
    ~AudioPlayer() override;

    /// With @p startPaused the sink is suspended before any audio is queued, so a deck that is not
    /// playing makes no sound.
    bool start(const QString &filePath, double startTimeSeconds = 0.0, bool startPaused = false);
    void stop();
    void pause();
    void resume();
    bool seek(double seconds);

    void setVolumePercent(int volumePercent);
    void setCrossfadeFactor(float factor) { m_crossfadeFactor = factor; }
    void setMuted(bool muted);
    /// Playback rate (time-stretched, pitch preserved). 1.0 = normal.
    void setSpeed(double speed) { m_decoder.setPlaybackSpeed(speed); }

    bool isPlaying() const;
    /// Media position (seconds) of the sample leaving the speakers now: the end of what was queued
    /// minus what still waits in our buffer and the sink. Negative while the start delay plays.
    /// NaN without an open sink. Device latency past the sink buffer is not included.
    double heardPosition() const;
    QString currentFilePath() const { return m_currentFilePath; }

    void setDelayMs(int delayMs) { m_delayMs = delayMs; }
    int delayMs() const { return m_delayMs; }

    /// Select the output device by QAudioDevice::id() (empty = system default).
    /// Takes effect on the next start(); restart playback to switch live.
    void setOutputDeviceId(const QString &deviceId) { m_deviceId = deviceId; }
    QString outputDeviceId() const { return m_deviceId; }

    void setEffectChain(const QVector<AudioEffectRef> &effects);
    /// Receives the peak of everything written to the sink.
    void setMeter(std::shared_ptr<AudioLevelMeter> meter) { m_meter = std::move(meter); }

    using PcmTapFn = std::function<void(const QByteArray &)>;
    /// Post-crossfade PCM (for program audio mix recording).
    void setPcmTap(PcmTapFn tap) { m_pcmTap = std::move(tap); }
    /// Pre-crossfade PCM at clip volume (for deck/clip iso recording).
    void setIsoPcmTap(PcmTapFn tap) { m_isoPcmTap = std::move(tap); }

private slots:
    void pushAudio();

private:
    void applyGain(QByteArray &pcmChunk, float gain) const;
    /// Resolves the configured device, builds the sink and starts it. Leaves m_sink null and
    /// returns false when no device will take the stream.
    bool openSink(bool startPaused);
    /// Rebuilds the sink on the device that is there now and resumes where the audio had got to.
    /// Called when the device list changes or the sink stops on its own.
    void reopenOutput();
    /// The device m_deviceId names, or the system default when it is empty or gone.
    QAudioDevice resolveOutputDevice(bool *usedFallback) const;

    AudioDecoder m_decoder;
    AudioEffectChain m_effectChain;
    std::unique_ptr<QAudioSink> m_sink;
    QIODevice *m_outputDevice = nullptr;
    QAudioFormat m_outputFormat;
    PcmResampler m_outputResampler;
    bool m_needsOutputResample = false;
    QTimer m_pushTimer;
    QString m_currentFilePath;
    QByteArray m_residualBuffer;
    int m_volumePercent = 100;
    float m_crossfadeFactor = 1.0f;
    bool m_muted = false;
    int m_delayMs = 0;
    QString m_deviceId;   // empty = system default output
    QAudioDevice m_activeDevice;      // what the live sink was opened on
    QMediaDevices m_devices;          // for audioOutputsChanged
    bool m_onFallbackDevice = false;  // chose the default because m_deviceId was not there
    bool m_reopening = false;         // guards against re-entering reopenOutput via stateChanged
    // Whether the deck is paused, kept by start/pause/resume. A rebuilt sink has to come back in
    // the state the operator left it in, and a sink whose device died reports StoppedState — not
    // SuspendedState — so its own state cannot answer this.
    bool m_paused = false;
    qint64 m_silenceBytesPending = 0;
    double m_queuedEndSeconds = 0.0;   // media position at the end of the queued audio
    PcmTapFn m_pcmTap;
    PcmTapFn m_isoPcmTap;
    std::shared_ptr<AudioLevelMeter> m_meter;
};
