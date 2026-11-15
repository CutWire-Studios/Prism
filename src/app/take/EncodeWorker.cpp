#include "app/take/EncodeWorker.h"

EncodeWorker::EncodeWorker(const VideoEncoder::Config &config, int capacity, QObject *parent)
    : QThread(parent)
    , m_config(config)
    , m_capacity(capacity)
{
}

EncodeWorker::~EncodeWorker()
{
    finish();
    setHeld(false);
    wait();
}

bool EncodeWorker::enqueue(const QImage &frame, qint64 ptsIndex)
{
    std::lock_guard lock(m_mutex);
    if (m_failed || m_closing)
        return false;
    if (int(m_queue.size()) >= m_capacity) {
        ++m_dropped;
        return false;
    }
    m_queue.push_back({frame, ptsIndex});
    m_wake.notify_one();
    return true;
}

void EncodeWorker::finish()
{
    std::lock_guard lock(m_mutex);
    m_closing = true;
    m_wake.notify_all();
}

void EncodeWorker::setHeld(bool held)
{
    std::lock_guard lock(m_mutex);
    m_held = held;
    m_wake.notify_all();
}

bool EncodeWorker::isDone() const
{
    std::lock_guard lock(m_mutex);
    return m_done;
}

int EncodeWorker::droppedFrames() const
{
    std::lock_guard lock(m_mutex);
    return m_dropped;
}

int EncodeWorker::failedFrames() const
{
    std::lock_guard lock(m_mutex);
    return m_rejected;
}

int EncodeWorker::framesWritten() const
{
    std::lock_guard lock(m_mutex);
    return m_written;
}

QStringList EncodeWorker::errors() const
{
    std::lock_guard lock(m_mutex);
    return m_errors;
}

void EncodeWorker::run()
{
    VideoEncoder encoder;
    connect(&encoder, &VideoEncoder::errorOccurred, this, [this](const QString &message) {
        std::lock_guard lock(m_mutex);
        if (!m_errors.contains(message))
            m_errors.append(message);
    }, Qt::DirectConnection);

    for (;;) {
        Job job;
        {
            std::unique_lock lock(m_mutex);
            m_wake.wait(lock, [this] { return !m_held && (!m_queue.empty() || m_closing); });
            if (m_queue.empty())
                break;
            job = std::move(m_queue.front());
            m_queue.pop_front();
        }
        if (!encoder.isOpen() && !encoder.open(m_config)) {
            {
                std::lock_guard lock(m_mutex);
                m_failed = true;
                m_queue.clear();
            }
            emit openFailed();
            break;
        }
        if (!encoder.submitFrame(job.frame, job.ptsIndex)) {
            std::lock_guard lock(m_mutex);
            ++m_rejected;
        }
    }

    const int written = encoder.isOpen() ? encoder.close() : 0;
    {
        std::lock_guard lock(m_mutex);
        m_written = written;
        m_done = true;
    }
    emit done();
}
