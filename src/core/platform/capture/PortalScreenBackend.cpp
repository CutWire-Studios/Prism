#include "core/platform/capture/PortalScreenBackend.h"

#include "core/platform/capture/PortalSession.h"

#ifdef PRISM_HAVE_PIPEWIRE
#include "core/platform/capture/PipeWireStream.h"
#endif

PortalScreenBackend::PortalScreenBackend(QObject *parent)
    : ScreenCaptureBackend(parent)
    , m_portal(new PortalSession(this))
{
#ifdef PRISM_HAVE_PIPEWIRE
    m_stream = new PipeWireStream(this);
    connect(m_portal, &PortalSession::configured, this, [this](bool ok, const QString &) {
        if (!ok)
            fail(tr("Screen capture was cancelled or refused by the desktop portal."));
    });
    connect(m_portal, &PortalSession::streamReady, this, [this](int fd, quint32 nodeId) {
        m_stream->start(fd, nodeId);
    });
    connect(m_portal, &PortalSession::streamFailed, this, &PortalScreenBackend::fail);
    connect(m_stream, &PipeWireStream::streaming, this, [this] { setState(State::Running); });
    connect(m_stream, &PipeWireStream::frameReady, this, &ScreenCaptureBackend::frameReady);
    connect(m_stream, &PipeWireStream::cursorMeta, this, &ScreenCaptureBackend::cursorMeta);
    connect(m_stream, &PipeWireStream::failed, this, &PortalScreenBackend::fail);
#endif
}

PortalScreenBackend::~PortalScreenBackend()
{
    stop();
}

ScreenCaptureBackend::Probe PortalScreenBackend::probe()
{
#ifndef PRISM_HAVE_PIPEWIRE
    return {false, tr("This build has no PipeWire support, so screen recording is unavailable."), false};
#else
    if (!PortalSession::isAvailable()) {
        return {false,
                tr("The xdg-desktop-portal screen cast service was not found. Install "
                   "xdg-desktop-portal and a backend for your desktop, and make sure PipeWire is running."),
                false};
    }
    const bool metadata = PortalSession::availableCursorModes() & PortalSession::CursorMetadata;
    Probe result{true, {}, metadata};
    if (!metadata) {
        result.hint = tr("This desktop cannot report the cursor separately, so the cursor will not "
                         "be recorded and cursor effects will be unavailable.");
    }
    return result;
#endif
}

void PortalScreenBackend::start(const CaptureTarget &target)
{
#ifndef PRISM_HAVE_PIPEWIRE
    Q_UNUSED(target);
    emit error(probe().hint);
#else
    stop();
    setState(State::Starting);

    const bool metadata = PortalSession::availableCursorModes() & PortalSession::CursorMetadata;
    PortalSession::Options options;
    options.sourceTypes = uint(target.kind);
    options.cursorMode = metadata ? PortalSession::CursorMetadata : PortalSession::CursorHidden;
    options.captureId = target.restoreKey;
    options.forcePick = target.forcePick;
    if (!m_portal->start(options))
        fail(tr("Could not reach the desktop portal for screen capture."));
#endif
}

void PortalScreenBackend::stop()
{
#ifdef PRISM_HAVE_PIPEWIRE
    // Only this build has the full PipeWireStream type; without it the header's forward
    // declaration is all there is, and m_stream is never set in the first place.
    if (m_stream)
        m_stream->stop();
#endif
    m_portal->close();
    setState(State::Idle);
}

void PortalScreenBackend::fail(const QString &message)
{
    stop();
    emit error(message);
}
