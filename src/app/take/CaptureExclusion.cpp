#include "app/take/CaptureExclusion.h"

#include <QGuiApplication>
#include <QWindow>

#ifdef Q_OS_WIN
#include <windows.h>
#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif
#endif

namespace {

class QtWindowOps : public CaptureExclusion::WindowOps {
public:
    QVector<quintptr> windows() override
    {
        QVector<quintptr> out;
        if (!qGuiApp)
            return out;
        for (QWindow *w : QGuiApplication::topLevelWindows()) {
            if (w->isVisible() && w->flags().testFlag(Qt::Window) && !w->flags().testFlag(Qt::ToolTip)) {
                out.append(quintptr(w));
            }
        }
        return out;
    }

    bool isMinimized(quintptr window) override
    {
        const QWindow *w = find(window);
        return w && (w->windowStates() & Qt::WindowMinimized);
    }

    void setMinimized(quintptr window, bool minimized) override
    {
        QWindow *w = find(window);
        if (!w)
            return;
        if (minimized) {
            w->showMinimized();
        } else {
            w->setWindowStates(w->windowStates() & ~Qt::WindowMinimized);
            w->show();
            w->requestActivate();
        }
    }

    bool setExcludedFromCapture(quintptr window, bool excluded) override
    {
#ifdef Q_OS_WIN
        QWindow *w = find(window);
        if (!w)
            return false;
        return SetWindowDisplayAffinity(reinterpret_cast<HWND>(w->winId()),
                                        excluded ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE) != 0;
#elif defined(Q_OS_MACOS)
        Q_UNUSED(window);
        Q_UNUSED(excluded);
        return true;    // ScreenCaptureKit leaves out Prism's own application
#else
        Q_UNUSED(window);
        Q_UNUSED(excluded);
        return false;
#endif
    }

    bool nativeExclusion() const override { return CaptureExclusion::nativeExclusionAvailable(); }

private:
    QWindow *find(quintptr window)
    {
        for (QWindow *w : QGuiApplication::topLevelWindows()) {
            if (quintptr(w) == window)
                return w;
        }
        return nullptr;
    }
};

}

CaptureExclusion::CaptureExclusion()
    : m_ops(std::make_unique<QtWindowOps>())
{
}

CaptureExclusion::CaptureExclusion(std::unique_ptr<WindowOps> ops)
    : m_ops(std::move(ops))
{
}

CaptureExclusion::~CaptureExclusion() = default;

bool CaptureExclusion::nativeExclusionAvailable()
{
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    return true;
#else
    return false;
#endif
}

void CaptureExclusion::begin(bool minimizeFallback)
{
    if (m_active)
        return;
    m_active = true;
    const bool native = m_ops->nativeExclusion();
    for (const quintptr window : m_ops->windows()) {
        const bool excluded = native && m_ops->setExcludedFromCapture(window, true);
        if (excluded) {
            m_excluded.insert(window);
            continue;
        }
        if (minimizeFallback && !m_ops->isMinimized(window)) {
            m_ops->setMinimized(window, true);
            m_minimized.insert(window);
        }
    }
}

void CaptureExclusion::end()
{
    if (!m_active)
        return;
    m_active = false;
    const QVector<quintptr> live = m_ops->windows();
    for (const quintptr window : std::as_const(m_excluded)) {
        if (live.contains(window))
            m_ops->setExcludedFromCapture(window, false);
    }
    for (const quintptr window : std::as_const(m_minimized)) {
        if (live.contains(window))
            m_ops->setMinimized(window, false);
    }
    m_excluded.clear();
    m_minimized.clear();
}
