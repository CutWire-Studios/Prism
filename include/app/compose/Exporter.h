#pragma once

#include "app/compose/OfflineRenderer.h"

#include <QObject>
#include <QPointer>

#include <atomic>
#include <memory>

class QOffscreenSurface;
class QThread;

/// Runs one OfflineRenderer job on a worker thread. Created and used on the GUI thread, which is
/// where the offscreen surface the worker renders with has to be made.
class Exporter : public QObject {
    Q_OBJECT

public:
    explicit Exporter(QObject *parent = nullptr);
    ~Exporter() override;

    bool isRunning() const { return m_thread != nullptr; }
    /// False when a job is already running or no surface can be made (finished() is not emitted).
    bool start(const OfflineJob &job);
    /// The worker stops at the next frame; finished() reports `cancelled`.
    void cancel();

signals:
    void progress(double fraction);
    void finished(const OfflineResult &result);

private:
    QThread *m_thread = nullptr;
    std::atomic_bool m_cancel{false};
    std::unique_ptr<QOffscreenSurface> m_surface;
};

Q_DECLARE_METATYPE(OfflineResult)
