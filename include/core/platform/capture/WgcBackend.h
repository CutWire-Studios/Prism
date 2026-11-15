#pragma once

#include "core/platform/capture/ScreenCaptureBackend.h"

#include <memory>

/// Windows capture: Windows.Graphics.Capture on a display or a top-level window, read back to the
/// CPU. The cursor is left out of the frames and sampled separately at about 120 Hz with
/// GetCursorInfo, so it is reported even while the picture does not change.
class WgcBackend : public ScreenCaptureBackend {
    Q_OBJECT

public:
    explicit WgcBackend(QObject *parent = nullptr);
    ~WgcBackend() override;

    Probe probe() override;
    void start(const CaptureTarget &target) override;
    void stop() override;

    bool hasTargetList() const override { return true; }
    void refreshTargets() override;
    QVector<CaptureTargetInfo> targets() const override;
    CaptureGeometry geometry() const override;

private:
    struct Impl;

    void fail(const QString &message);

    std::unique_ptr<Impl> m;
};
