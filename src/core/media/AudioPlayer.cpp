#include "core/media/AudioPlayer.h"
#include "core/media/AudioInputMixRegistry.h"
#include <QAudioFormat>
#include <QAudioSink>
#include <QAudio>
#include <QCoreApplication>
#include <QEvent>
#include <QMediaDevices>
#include "core/platform/ErrorReporter.h"
#include <cmath>
#include <QIODevice>
#include <QDebug>
#include <algorithm>
#include <limits>

namespace {
// Qt reports the whole output list changing, not which one went, so compare against the device the
// live sink is on.
bool listHas(const QList<QAudioDevice> &outputs, const QAudioDevice &device) {
    if (device.isNull())
        return false;
    return std::any_of(outputs.cbegin(), outputs.cend(),
                       [&device](const QAudioDevice &d) { return d.id() == device.id(); });
}
}

AudioPlayer::AudioPlayer(QObject *parent)
    : QObject(parent) {
    m_pushTimer.setInterval(20);
    connect(&m_pushTimer, &QTimer::timeout, this, &AudioPlayer::pushAudio);

    // Covers both halves of a device change: the one we are on going away, and the one the user
    // actually chose coming back so we can leave the fallback.
    connect(&m_devices, &QMediaDevices::audioOutputsChanged, this, [this] {
        if (m_currentFilePath.isEmpty())
            return;
        const auto outputs = QMediaDevices::audioOutputs();
        const bool lostActive = !listHas(outputs, m_activeDevice);
        const bool chosenIsBack =
            m_onFallbackDevice && !m_deviceId.isEmpty()
            && std::any_of(outputs.cbegin(), outputs.cend(), [this](const QAudioDevice &d) {
                   return QString::fromUtf8(d.id()) == m_deviceId;
               });
        if (lostActive || chosenIsBack)
            reopenOutput();
    });
}

AudioPlayer::~AudioPlayer() {
    blockSignals(true);
    QCoreApplication::removePostedEvents(this, QEvent::MetaCall);
    stop();
}

bool AudioPlayer::start(const QString &filePath, double startTimeSeconds, bool startPaused) {
    stop();

    if (!m_decoder.open(filePath)) return false;

    const double targetAudioTime = startTimeSeconds - (m_delayMs / 1000.0);
    m_queuedEndSeconds = targetAudioTime;
    if (targetAudioTime < 0.0) {
        m_silenceBytesPending = static_cast<qint64>(-targetAudioTime * AudioDecoder::kOutputSampleRate * AudioDecoder::kOutputChannels * sizeof(float));
        m_decoder.seek(0.0);
    } else {
        m_silenceBytesPending = 0;
        m_decoder.seek(targetAudioTime);
    }

    m_startedPaused = startPaused;
    if (!openSink(startPaused)) {
        m_decoder.close();
        return false;
    }
    m_currentFilePath = filePath;
    m_residualBuffer.clear();
    m_pushTimer.start();
    pushAudio();
    return true;
}

QAudioDevice AudioPlayer::resolveOutputDevice(bool *usedFallback) const {
    if (usedFallback)
        *usedFallback = false;
    if (m_deviceId.isEmpty())
        return QMediaDevices::defaultAudioOutput();
    const auto outputs = QMediaDevices::audioOutputs();
    for (const QAudioDevice &dev : outputs) {
        if (QString::fromUtf8(dev.id()) == m_deviceId)
            return dev;
    }
    // The chosen device is not here. Playing on the default beats going silent in front of an
    // audience; reopenOutput() moves back when it returns.
    if (usedFallback)
        *usedFallback = true;
    return QMediaDevices::defaultAudioOutput();
}

bool AudioPlayer::openSink(bool startPaused) {
    QAudioFormat format;
    format.setSampleRate(AudioDecoder::kOutputSampleRate);
    format.setChannelCount(AudioDecoder::kOutputChannels);
    format.setSampleFormat(QAudioFormat::Float);

    const QAudioDevice device = resolveOutputDevice(&m_onFallbackDevice);
    m_needsOutputResample = false;
    if (!device.isFormatSupported(format)) {
        const QAudioFormat preferred = device.preferredFormat();
        if (!preferred.isValid() || preferred.sampleRate() <= 0 || preferred.channelCount() <= 0
            || !m_outputResampler.configure(AudioDecoder::kOutputSampleRate, AudioDecoder::kOutputChannels, QAudioFormat::Float,
                                             preferred.sampleRate(), preferred.channelCount(), preferred.sampleFormat())) {
            qWarning() << "AudioPlayer: output device does not support float32 stereo 44.1kHz"
                       << "and has no usable preferred format";
            return false;
        }
        qInfo() << "AudioPlayer: device needs" << preferred.sampleRate() << "Hz"
                << preferred.channelCount() << "ch, resampling from 44.1kHz stereo float";
        format = preferred;
        m_needsOutputResample = true;
    }

    m_outputFormat = format;
    m_activeDevice = device;
    m_sink = std::make_unique<QAudioSink>(device, format, this);
    const int bytesPerSecond = format.sampleRate() * format.bytesPerFrame();
    m_sink->setBufferSize((bytesPerSecond * 200) / 1000);

    // A device pulled out mid-show stops the sink with an error rather than telling anyone. That
    // is the only signal Qt gives, so it is what triggers the rebuild.
    connect(m_sink.get(), &QAudioSink::stateChanged, this, [this](QAudio::State state) {
        if (state != QAudio::StoppedState || !m_sink || m_sink->error() == QAudio::NoError)
            return;
        qWarning() << "AudioPlayer: sink stopped with error" << m_sink->error()
                   << "on" << m_activeDevice.description();
        reopenOutput();
    });

    m_outputDevice = m_sink->start();
    if (!m_outputDevice) {
        qWarning() << "AudioPlayer: unable to start audio sink";
        m_sink.reset();
        return false;
    }
    if (startPaused)
        m_sink->suspend();
    return true;
}

void AudioPlayer::reopenOutput() {
    // stateChanged fires again while tearing the old sink down; one rebuild at a time.
    if (m_reopening || m_currentFilePath.isEmpty())
        return;
    m_reopening = true;

    // Where the listener had actually got to, not where decoding had got to: the difference is
    // whatever was still queued inside the dead sink.
    double resumeAt = heardPosition();
    if (!std::isfinite(resumeAt))
        resumeAt = m_queuedEndSeconds;

    const QString previous = m_activeDevice.description();
    const bool wasPaused = m_sink && m_sink->state() == QAudio::SuspendedState;
    m_outputDevice = nullptr;
    if (m_sink) {
        m_sink->stop();
        m_sink.reset();
    }
    m_residualBuffer.clear();
    m_effectChain.reset();
    m_silenceBytesPending = 0;
    m_outputResampler.reset();

    if (!openSink(wasPaused || m_startedPaused)) {
        // No device will take the stream. Keep the player alive so the next device change gets
        // another go rather than leaving the deck permanently mute.
        m_reopening = false;
        ErrorReporter::notice(tr("No audio output is available. Prism will use one as soon as it appears."));
        return;
    }

    seek(resumeAt + (m_delayMs / 1000.0));
    m_reopening = false;

    if (m_activeDevice.description() != previous) {
        ErrorReporter::notice(tr("Audio moved to %1 because %2 is no longer available.")
                                  .arg(m_activeDevice.description(), previous));
    }
}

void AudioPlayer::stop() {
    m_pushTimer.stop();
    m_outputDevice = nullptr;
    if (m_sink) {
        m_sink->stop();
        m_sink.reset();
    }
    m_currentFilePath.clear();
    m_decoder.close();
    m_residualBuffer.clear();
    m_effectChain.reset();
    m_silenceBytesPending = 0;
    m_needsOutputResample = false;
    m_outputResampler.reset();
    m_activeDevice = {};
    m_onFallbackDevice = false;
    m_startedPaused = false;
}

void AudioPlayer::pause() {
    if (m_sink) m_sink->suspend();
}

void AudioPlayer::resume() {
    if (m_sink) m_sink->resume();
}

bool AudioPlayer::seek(double seconds) {
    m_residualBuffer.clear();
    m_effectChain.reset();
    // Drop the audio already queued inside the sink — otherwise up to
    // bufferSize (~200 ms) of pre-seek sound plays out first and the track
    // stays audibly behind the video from then on.
    if (m_sink) {
        const bool wasSuspended = (m_sink->state() == QAudio::SuspendedState);
        m_sink->reset();
        m_outputDevice = m_sink->start();
        if (wasSuspended)
            m_sink->suspend();
    }
    // Reconfiguring clears the resampler's internal FIFO so stale pre-seek
    // samples don't bleed into the post-seek stream.
    if (m_needsOutputResample) {
        m_outputResampler.configure(AudioDecoder::kOutputSampleRate, AudioDecoder::kOutputChannels, QAudioFormat::Float,
                                     m_outputFormat.sampleRate(), m_outputFormat.channelCount(), m_outputFormat.sampleFormat());
    }
    const double targetAudioTime = seconds - (m_delayMs / 1000.0);
    m_queuedEndSeconds = targetAudioTime;
    if (targetAudioTime < 0.0) {
        m_silenceBytesPending = static_cast<qint64>(-targetAudioTime * AudioDecoder::kOutputSampleRate * AudioDecoder::kOutputChannels * sizeof(float));
        return m_decoder.seek(0.0);
    } else {
        m_silenceBytesPending = 0;
        return m_decoder.seek(targetAudioTime);
    }
}

void AudioPlayer::setVolumePercent(int volumePercent) {
    m_volumePercent = std::clamp(volumePercent, 0, 100);
}

void AudioPlayer::setMuted(bool muted) {
    m_muted = muted;
}

void AudioPlayer::setEffectChain(const QVector<AudioEffectRef> &effects) {
    m_effectChain.setEffects(effects);
}

double AudioPlayer::heardPosition() const {
    if (!m_sink || !m_outputDevice)
        return std::numeric_limits<double>::quiet_NaN();
    const qint64 sinkQueued = std::max<qint64>(0, m_sink->bufferSize() - m_sink->bytesFree());
    const double bytesPerSecond = double(m_outputFormat.sampleRate()) * m_outputFormat.bytesPerFrame();
    const double queuedSeconds = bytesPerSecond > 0.0 ? double(sinkQueued + m_residualBuffer.size()) / bytesPerSecond : 0.0;
    return m_queuedEndSeconds - queuedSeconds * m_decoder.playbackSpeed();
}

bool AudioPlayer::isPlaying() const {
    return m_sink && (m_sink->state() == QAudio::ActiveState || m_sink->state() == QAudio::IdleState);
}

void AudioPlayer::pushAudio() {
    if (!m_sink || !m_outputDevice) return;

    auto writeFromBuffer = [&]() {
        if (m_residualBuffer.isEmpty()) return;
        const qint64 written = m_outputDevice->write(m_residualBuffer.constData(), m_residualBuffer.size());
        if (written > 0) {
            m_residualBuffer.remove(0, static_cast<int>(written));
        }
    };

    // 1. Write what we already have
    writeFromBuffer();

    // 2. Decode more if sink has space
    const int bytesPerFrame = m_outputFormat.bytesPerFrame();

    while (m_sink && m_outputDevice
           && m_sink->bytesFree() >= bytesPerFrame
           && m_residualBuffer.size() < m_sink->bufferSize()) {
        QByteArray chunk;
        const bool silence = m_silenceBytesPending > 0;
        if (silence) {
            const int sizeToPush = static_cast<int>(std::min<qint64>(m_silenceBytesPending, 4096));
            chunk.fill(0, sizeToPush);
            m_silenceBytesPending -= sizeToPush;
        } else {
            if (!m_decoder.decodeNextChunk(chunk)) {
                if (m_decoder.atEnd() && m_residualBuffer.isEmpty()) {
                    if (m_sink && m_sink->state() == QAudio::IdleState)
                        stop();
                }
                break;
            }

            QByteArray processed;
            if (m_effectChain.hasFilters()) {
                if (!m_effectChain.process(chunk, processed))
                    break;
                if (processed.isEmpty())
                    break;
                chunk = std::move(processed);
            }

            applyGain(chunk, m_muted ? 0.0f : static_cast<float>(m_volumePercent) / 100.0f);
        }

        const double chunkSeconds = double(chunk.size())
            / (double(sizeof(float)) * AudioDecoder::kOutputChannels * AudioDecoder::kOutputSampleRate);
        m_queuedEndSeconds += chunkSeconds * (silence ? 1.0 : m_decoder.playbackSpeed());

        if (m_isoPcmTap)
            m_isoPcmTap(chunk);

        applyGain(chunk, m_crossfadeFactor);
        if (m_meter)
            m_meter->feed(chunk);
        if (m_pcmTap)
            m_pcmTap(chunk);

        AudioInputMixRegistry::mixIntoPlaybackChunk(m_deviceId, chunk);

        if (!m_sink || !m_outputDevice)
            break;

        if (m_needsOutputResample)
            chunk = m_outputResampler.convert(chunk);

        if (!chunk.isEmpty()) {
            m_residualBuffer.append(chunk);
            writeFromBuffer();
        }
    }
}

void AudioPlayer::applyGain(QByteArray &pcmChunk, float gain) const {
    if (gain == 1.0f) return;

    auto *samples = reinterpret_cast<float *>(pcmChunk.data());
    const int sampleCount = pcmChunk.size() / static_cast<int>(sizeof(float));
    for (int i = 0; i < sampleCount; ++i)
        samples[i] *= gain;
}
