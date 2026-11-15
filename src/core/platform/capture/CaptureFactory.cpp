#include "core/platform/capture/InputTelemetry.h"
#include "core/platform/capture/ScreenCaptureBackend.h"

#if defined(Q_OS_LINUX)
#include "core/platform/capture/EvdevTelemetry.h"
#include "core/platform/capture/PortalScreenBackend.h"
#ifdef PRISM_HAVE_X11GRAB
#include "core/platform/capture/X11GrabBackend.h"
#endif
#elif defined(Q_OS_WIN)
#include "core/platform/capture/WgcBackend.h"
#include "core/platform/capture/WinInputTelemetry.h"
#elif defined(Q_OS_MACOS)
#include "core/platform/capture/MacInputTelemetry.h"
#include "core/platform/capture/SckBackend.h"
#endif

namespace {

#if !defined(Q_OS_LINUX) && !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
class UnsupportedScreenBackend : public ScreenCaptureBackend {
public:
    Probe probe() override
    {
        return {false, tr("Screen recording is not available on this platform yet."), false};
    }
    void start(const CaptureTarget &) override
    {
        emit error(probe().hint);
    }
    void stop() override {}
};

class UnsupportedInputTelemetry : public InputTelemetry {
public:
    Probe probe() override
    {
        return {false, tr("Click and key capture is not available on this platform yet.")};
    }
    bool start() override { return false; }
    void stop() override {}
    bool isRunning() const override { return false; }
};
#endif

}

ScreenCaptureBackend *createScreenCaptureBackend(QObject *parent)
{
#if defined(Q_OS_LINUX)
    auto *portal = new PortalScreenBackend(parent);
#ifdef PRISM_HAVE_X11GRAB
    if (X11GrabBackend::sessionIsX11() && !portal->probe().ok) {
        auto *x11 = new X11GrabBackend(parent);
        if (x11->probe().ok) {
            delete portal;
            return x11;
        }
        delete x11;
    }
#endif
    return portal;
#elif defined(Q_OS_WIN)
    return new WgcBackend(parent);
#elif defined(Q_OS_MACOS)
    return new SckBackend(parent);
#else
    return new UnsupportedScreenBackend(parent);
#endif
}

InputTelemetry *createInputTelemetry(QObject *parent)
{
#if defined(Q_OS_LINUX)
    return new EvdevTelemetry(parent);
#elif defined(Q_OS_WIN)
    return new WinInputTelemetry(parent);
#elif defined(Q_OS_MACOS)
    return new MacInputTelemetry(parent);
#else
    return new UnsupportedInputTelemetry(parent);
#endif
}
