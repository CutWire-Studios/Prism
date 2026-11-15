#pragma once

#include "core/platform/capture/ScreenCaptureBackend.h"

class X11GrabThread;

/// Linux fallback for X11 sessions with no usable ScreenCast portal. Grabs the root window (or one
/// XRandR monitor) with XShm at the configured rate on a worker thread. XShmGetImage leaves the
/// cursor out of the frames, so the cursor's position and shape come from XQueryPointer and XFixes.
class X11GrabBackend : public ScreenCaptureBackend {
    Q_OBJECT

public:
    explicit X11GrabBackend(QObject *parent = nullptr);
    ~X11GrabBackend() override;

    /// True on an X11 session (not Wayland, where XWayland would only show X clients).
    static bool sessionIsX11();

    Probe probe() override;
    void start(const CaptureTarget &target) override;
    void stop() override;

    bool hasTargetList() const override { return true; }
    void refreshTargets() override;
    QVector<CaptureTargetInfo> targets() const override { return m_targets; }
    CaptureGeometry geometry() const override;

private:
    friend class X11GrabThread;

    void onRunning(quint64 generation);
    void onFailed(quint64 generation, const QString &message);

    QVector<CaptureTargetInfo> m_targets;
    X11GrabThread *m_thread = nullptr;
    quint64 m_generation = 0;
};
