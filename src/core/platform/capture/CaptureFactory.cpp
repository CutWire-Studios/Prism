#include "core/platform/capture/InputTelemetry.h"
#include "core/platform/capture/ScreenCaptureBackend.h"

#if defined(Q_OS_LINUX)
#include "core/platform/capture/EvdevTelemetry.h"
#include "core/platform/capture/PortalScreenBackend.h"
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
    return new PortalScreenBackend(parent);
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
