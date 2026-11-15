#pragma once

#include "app/recording/ProgramAudioRecorder.h"

#include <QObject>
#include <QString>

/// One audio stem of a take: FLAC (44.1 kHz stereo float input) whose first sample sits at `t0Ns`
/// on the take's timeline. Gaps are not padded, so callers write only contiguous audio.
class AudioStemWriter : public QObject {
    Q_OBJECT

public:
    explicit AudioStemWriter(QObject *parent = nullptr);
    ~AudioStemWriter() override;

    bool open(const QString &path, qint64 t0Ns);
    bool isOpen() const { return m_recorder.isRecording(); }
    void write(const QByteArray &pcm);
    /// Finishes the file; it is removed when no samples were written.
    void close();

    qint64 t0Ns() const { return m_t0Ns; }
    qint64 durationNs() const;
    bool hasSamples() const { return m_frames > 0; }

signals:
    void errorOccurred(const QString &message);

private:
    ProgramAudioRecorder m_recorder;
    qint64 m_t0Ns = 0;
    qint64 m_frames = 0;
};
