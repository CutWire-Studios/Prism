#pragma once

#include "core/platform/capture/ScreenCaptureBackend.h"

#include <memory>

/// macOS capture through ScreenCaptureKit (12.3+): one display with Prism's own application left
/// out, or one window. The system cursor is not drawn into the frames; it is sampled separately
/// from NSEvent and NSCursor at about 120 Hz. With system audio on (macOS 13+) the app's mix of
/// everything except Prism itself arrives through audioReady().
class SckBackend : public ScreenCaptureBackend {
    Q_OBJECT

public:
    explicit SckBackend(QObject *parent = nullptr);
    ~SckBackend() override;

    Probe probe() override;
    void start(const CaptureTarget &target) override;
    void stop() override;

    bool hasTargetList() const override { return true; }
    void refreshTargets() override;
    QVector<CaptureTargetInfo> targets() const override;
    CaptureGeometry geometry() const override;
    bool providesSystemAudio() const override;
    void setSystemAudioEnabled(bool enabled) override;

private:
    struct Impl;

    void fail(const QString &message);

    std::unique_ptr<Impl> m;
};
