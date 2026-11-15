#pragma once

#include "core/platform/capture/ScreenCaptureBackend.h"

#include <QImage>
#include <QObject>

#include <memory>

/// A direct libpipewire consumer of a portal screencast stream. Frames are copied out of
/// shared-memory buffers (no dmabuf yet) and stamped with the producer's CLOCK_MONOTONIC
/// presentation time, which is MonoClock on Linux. Cursor position and image come from
/// SPA_META_Cursor when the portal session asked for cursor_mode metadata.
class PipeWireStream : public QObject {
    Q_OBJECT

public:
    explicit PipeWireStream(QObject *parent = nullptr);
    ~PipeWireStream() override;

    /// Takes ownership of `fd`. Failure is reported through failed().
    bool start(int fd, quint32 nodeId);
    void stop();
    bool isActive() const { return m_pw != nullptr; }

signals:
    void streaming();
    void frameReady(const QImage &frame, qint64 ptsNs);
    void cursorMeta(const CursorSample &sample);
    void failed(const QString &message);

private:
    struct Pw;

    std::unique_ptr<Pw> m_pw;
    quint64 m_generation = 0;
};
