#pragma once

#include "app/recording/VideoEncoder.h"

#include <QImage>
#include <QStringList>
#include <QThread>

#include <condition_variable>
#include <deque>
#include <mutex>

/// Runs one VideoEncoder on its own thread behind a bounded queue. enqueue() never blocks: when
/// the queue is full the frame is dropped and counted. The thread exits once finish() was called
/// and the queue is empty.
class EncodeWorker : public QThread {
    Q_OBJECT

public:
    EncodeWorker(const VideoEncoder::Config &config, int capacity, QObject *parent = nullptr);
    ~EncodeWorker() override;

    /// False when the queue is full (the drop is counted) or the encoder failed to open.
    bool enqueue(const QImage &frame, qint64 ptsIndex);
    void finish();
    /// While held the thread takes no frames off the queue, so it fills up.
    void setHeld(bool held);

    bool isDone() const;
    int droppedFrames() const;
    /// Frames the encoder refused.
    int failedFrames() const;
    int framesWritten() const;
    QStringList errors() const;

signals:
    void openFailed();
    void done();

protected:
    void run() override;

private:
    struct Job {
        QImage frame;
        qint64 ptsIndex;
    };

    VideoEncoder::Config m_config;
    int m_capacity;

    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<Job> m_queue;
    bool m_closing = false;
    bool m_held = false;
    bool m_failed = false;
    bool m_done = false;
    int m_dropped = 0;
    int m_rejected = 0;
    int m_written = 0;
    QStringList m_errors;
};
