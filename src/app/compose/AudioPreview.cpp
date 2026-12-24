#include "app/compose/AudioPreview.h"

#include <QAudioDevice>
#include <QAudioSink>
#include <QDebug>
#include <QIODevice>
#include <QMediaDevices>

#include <algorithm>
#include <vector>

namespace {

constexpr int kChunkFrames = 2048;

}

AudioPreview::AudioPreview(QObject *parent)
    : QObject(parent)
{
    m_timer.setInterval(15);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &AudioPreview::pump);
}

AudioPreview::~AudioPreview()
{
    stop();
}

void AudioPreview::setMixdown(std::shared_ptr<AudioMixdown> mixdown)
{
    stop();
    m_mixdown = std::move(mixdown);
}

bool AudioPreview::start(qint64 outputNs)
{
    stop();
    if (!hasAudio())
        return false;
    QAudioFormat format;
    format.setSampleRate(AudioMixdown::kSampleRate);
    format.setChannelCount(2);
    format.setSampleFormat(QAudioFormat::Float);
    const QAudioDevice device = QMediaDevices::defaultAudioOutput();
    if (device.isNull())
        return false;
    m_resample = false;
    if (!device.isFormatSupported(format)) {
        const QAudioFormat preferred = device.preferredFormat();
        if (!preferred.isValid() || !m_resampler.configure(AudioMixdown::kSampleRate, 2, QAudioFormat::Float,
                                                           preferred.sampleRate(), preferred.channelCount(),
                                                           preferred.sampleFormat()))
            return false;
        format = preferred;
        m_resample = true;
    }
    m_format = format;
    m_sink = std::make_unique<QAudioSink>(device, format, this);
    m_sink->setBufferSize(format.sampleRate() * format.bytesPerFrame() * 200 / 1000);
    // A device that goes away stops the sink with an error and nothing else. positionNs() is what
    // the playhead follows, so without this the preview runs on with a frozen playhead until
    // someone hits pause. Unlike the live decks this does not reopen: at a desk, losing the sound
    // of a preview is not worth guessing a device for, and the picture keeps playing.
    connect(m_sink.get(), &QAudioSink::stateChanged, this, [this](QAudio::State state) {
        if (state != QAudio::StoppedState || !m_sink || m_sink->error() == QAudio::NoError)
            return;
        qWarning() << "AudioPreview: output stopped with error" << m_sink->error();
        // Deferred: stop() destroys the sink, and doing that inside its own signal emission is a
        // use-after-free. `this` is the context, so the call is dropped if the preview goes first.
        QMetaObject::invokeMethod(this, [this] {
            if (!m_sink)
                return;
            stop();
            emit deviceLost();
        }, Qt::QueuedConnection);
    });
    m_device = m_sink->start();
    if (!m_device) {
        m_sink.reset();
        return false;
    }
    m_startFrame = AudioMixdown::nsToFrame(outputNs);
    m_pushedFrames = 0;
    m_residual.clear();
    m_mixdown->seekFrame(m_startFrame);
    m_timer.start();
    pump();
    return true;
}

void AudioPreview::stop()
{
    m_timer.stop();
    m_device = nullptr;
    if (m_sink) {
        m_sink->stop();
        m_sink.reset();
    }
    m_resampler.reset();
    m_residual.clear();
}

qint64 AudioPreview::positionNs() const
{
    if (!m_sink)
        return AudioMixdown::frameToNs(m_startFrame);
    const double bytesPerSecond = double(m_format.sampleRate()) * m_format.bytesPerFrame();
    const qint64 queuedBytes = std::max<qint64>(0, m_sink->bufferSize() - m_sink->bytesFree()) + m_residual.size();
    const double queuedFrames = bytesPerSecond > 0 ? double(queuedBytes) / bytesPerSecond * AudioMixdown::kSampleRate : 0;
    const qint64 heard = std::max<qint64>(0, qint64(double(m_pushedFrames) - queuedFrames));
    return AudioMixdown::frameToNs(m_startFrame + heard);
}

bool AudioPreview::finished() const
{
    return m_mixdown && m_mixdown->position() >= m_mixdown->totalFrames() && m_residual.isEmpty()
           && (!m_sink || m_sink->bytesFree() >= m_sink->bufferSize());
}

void AudioPreview::pump()
{
    if (!m_sink || !m_device)
        return;
    const auto flush = [this] {
        if (m_residual.isEmpty())
            return;
        const qint64 written = m_device->write(m_residual.constData(), m_residual.size());
        if (written > 0)
            m_residual.remove(0, int(written));
    };
    flush();
    const int bytesPerFrame = m_format.bytesPerFrame();
    std::vector<float> block(size_t(kChunkFrames) * 2);
    while (m_sink->bytesFree() >= bytesPerFrame && m_residual.size() < m_sink->bufferSize()) {
        const qint64 got = m_mixdown->read(block.data(), kChunkFrames);
        if (got <= 0)
            break;
        QByteArray chunk(reinterpret_cast<const char *>(block.data()), qsizetype(got * 8));
        m_pushedFrames += got;
        if (m_resample)
            chunk = m_resampler.convert(chunk);
        m_residual.append(chunk);
        flush();
    }
}
