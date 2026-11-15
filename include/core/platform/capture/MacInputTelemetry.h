#pragma once

#include "core/platform/capture/InputTelemetry.h"

#include <memory>

/// macOS mouse buttons, wheel and keys from a listen-only CGEventTap on its own run-loop thread.
/// Needs the Input Monitoring permission. Key text follows the active layout; macOS withholds keys
/// typed into password fields (secure input).
class MacInputTelemetry : public InputTelemetry {
    Q_OBJECT

public:
    struct Impl;

    explicit MacInputTelemetry(QObject *parent = nullptr);
    ~MacInputTelemetry() override;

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
