#pragma once

#include <QSet>
#include <QVector>
#include <QtGlobal>

#include <memory>

/// Keeps Prism's own windows out of a recording. Where the OS can exclude them from capture
/// (Windows display affinity) that is all it does; elsewhere the windows are minimized for the
/// duration if asked, and put back afterwards. macOS excludes the app inside ScreenCaptureKit, so
/// there is nothing to do here.
class CaptureExclusion {
public:
    /// The window system, behind an interface so the logic can be tested with a fake window list.
    class WindowOps {
    public:
        virtual ~WindowOps() = default;
        virtual QVector<quintptr> windows() = 0;
        virtual bool isMinimized(quintptr window) = 0;
        virtual void setMinimized(quintptr window, bool minimized) = 0;
        /// False when the OS refuses.
        virtual bool setExcludedFromCapture(quintptr window, bool excluded) = 0;
        virtual bool nativeExclusion() const = 0;
    };

    CaptureExclusion();
    explicit CaptureExclusion(std::unique_ptr<WindowOps> ops);
    ~CaptureExclusion();

    /// Excludes every window the OS can, and minimizes the rest when `minimizeFallback`.
    void begin(bool minimizeFallback);
    /// Undoes begin(). Windows closed in the meantime are skipped.
    void end();
    bool active() const { return m_active; }

    static bool nativeExclusionAvailable();

private:
    std::unique_ptr<WindowOps> m_ops;
    QSet<quintptr> m_excluded;
    QSet<quintptr> m_minimized;
    bool m_active = false;
};
