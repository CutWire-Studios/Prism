#include "core/platform/capture/InputTelemetry.h"
#include "core/platform/capture/ScreenCaptureBackend.h"

#ifdef Q_OS_LINUX
#include "core/platform/capture/EvdevTelemetry.h"
#include "core/platform/capture/PortalScreenBackend.h"
#endif

namespace {

#ifndef Q_OS_LINUX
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
#ifdef Q_OS_LINUX
    return new PortalScreenBackend(parent);
#else
    return new UnsupportedScreenBackend(parent);
#endif
}

InputTelemetry *createInputTelemetry(QObject *parent)
{
#ifdef Q_OS_LINUX
    return new EvdevTelemetry(parent);
#else
    return new UnsupportedInputTelemetry(parent);
#endif
}
