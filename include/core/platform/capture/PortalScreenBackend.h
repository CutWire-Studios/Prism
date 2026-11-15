#pragma once

#include "core/platform/capture/ScreenCaptureBackend.h"

class PipeWireStream;
class PortalSession;

/// Linux capture: the ScreenCast portal picks the source and hands over a PipeWire stream. Asks for
/// cursor_mode metadata (cursor drawn out of the frames) and falls back to a hidden cursor when
/// the compositor does not offer it.
class PortalScreenBackend : public ScreenCaptureBackend {
    Q_OBJECT

public:
    explicit PortalScreenBackend(QObject *parent = nullptr);
    ~PortalScreenBackend() override;

    Probe probe() override;
    void start(const CaptureTarget &target) override;
    void stop() override;

private:
    void fail(const QString &message);

    PortalSession  *m_portal = nullptr;
    PipeWireStream *m_stream = nullptr;
};
