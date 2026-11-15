#pragma once

#include "core/platform/capture/InputTelemetry.h"

#include <memory>

/// Windows mouse buttons, wheel and keys from low-level hooks (WH_MOUSE_LL and WH_KEYBOARD_LL) on
/// their own message-loop thread. Each event is stamped with MonoClock inside the hook callback and
/// queued; the owner's thread turns it into frame positions and key text. Windows running with
/// higher privileges than Prism do not deliver input to the hooks.
class WinInputTelemetry : public InputTelemetry {
    Q_OBJECT

public:
    struct Impl;

    explicit WinInputTelemetry(QObject *parent = nullptr);
    ~WinInputTelemetry() override;

    Probe probe() override;
    bool start() override;
    void stop() override;
    bool isRunning() const override;
    bool reportsPosition() const override { return true; }
    void setGeometrySource(std::function<CaptureGeometry()> source) override;

private:
    void drain();

    std::unique_ptr<Impl> m;
};
