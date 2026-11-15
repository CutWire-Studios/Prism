#include "app/recording/AudioStemWriter.h"

AudioStemWriter::AudioStemWriter(QObject *parent)
    : QObject(parent)
    , m_recorder(this)
{
    connect(&m_recorder, &ProgramAudioRecorder::errorOccurred, this, &AudioStemWriter::errorOccurred);
}

AudioStemWriter::~AudioStemWriter()
{
    close();
}

bool AudioStemWriter::open(const QString &path, qint64 t0Ns)
{
    m_t0Ns = t0Ns;
    m_frames = 0;
    return m_recorder.startRecording(path, {}, false);
}

void AudioStemWriter::write(const QByteArray &pcm)
{
    if (!m_recorder.isRecording())
        return;
    m_frames += pcm.size() / (ProgramAudioRecorder::kChannels * qint64(sizeof(float)));
    m_recorder.submitPcm(pcm);
}

void AudioStemWriter::close()
{
    m_recorder.stopRecording();
}

qint64 AudioStemWriter::durationNs() const
{
    return m_frames * 1'000'000'000LL / ProgramAudioRecorder::kSampleRate;
}
