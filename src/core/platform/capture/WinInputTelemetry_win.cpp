#include "core/platform/capture/WinInputTelemetry.h"

#include "core/platform/capture/InputKeymaps.h"
#include "core/time/MonoClock.h"

#include <QSet>

#include <atomic>
#include <future>
#include <mutex>
#include <thread>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace {

constexpr UINT kToUnicodeNoStateChange = 0x4;

struct RawEvent {
    enum Kind { MouseDown, MouseUp, Wheel, KeyDown, KeyUp };

    Kind     kind = MouseDown;
    qint64   ns = 0;
    POINT    pt{};
    int      button = 0;
    int      delta = 0;
    unsigned vk = 0;
    unsigned scan = 0;
    bool     extended = false;
};

int xButton(DWORD mouseData)
{
    return HIWORD(mouseData) == XBUTTON1 ? int(Qt::BackButton) : int(Qt::ForwardButton);
}

}

struct WinInputTelemetry::Impl {
    WinInputTelemetry *owner = nullptr;

    std::thread thread;
    std::atomic<DWORD> threadId{0};
    std::atomic<bool> running{false};
    std::atomic<bool> drainScheduled{false};

    std::mutex mutex;
    std::vector<RawEvent> queue;

    std::function<CaptureGeometry()> geometry;
    QSet<unsigned> pressed;
    QSet<unsigned> modifierKeys;

    HHOOK mouseHook = nullptr;
    HHOOK keyHook = nullptr;

    void push(const RawEvent &event)
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            queue.push_back(event);
        }
        if (!drainScheduled.exchange(true)) {
            WinInputTelemetry *target = owner;
            QMetaObject::invokeMethod(target, [target] { target->drain(); }, Qt::QueuedConnection);
        }
    }

    void run(std::promise<bool> ready);
};

namespace {

std::atomic<WinInputTelemetry::Impl *> g_impl{nullptr};

LRESULT CALLBACK mouseProc(int code, WPARAM wParam, LPARAM lParam)
{
    if (code == HC_ACTION) {
        const qint64 now = prism::MonoClock::nowNs();
        if (WinInputTelemetry::Impl *impl = g_impl.load()) {
            const auto *info = reinterpret_cast<const MSLLHOOKSTRUCT *>(lParam);
            RawEvent e;
            e.ns = now;
            e.pt = info->pt;
            bool queued = true;
            switch (wParam) {
            case WM_LBUTTONDOWN: e.kind = RawEvent::MouseDown; e.button = Qt::LeftButton; break;
            case WM_LBUTTONUP:   e.kind = RawEvent::MouseUp;   e.button = Qt::LeftButton; break;
            case WM_RBUTTONDOWN: e.kind = RawEvent::MouseDown; e.button = Qt::RightButton; break;
            case WM_RBUTTONUP:   e.kind = RawEvent::MouseUp;   e.button = Qt::RightButton; break;
            case WM_MBUTTONDOWN: e.kind = RawEvent::MouseDown; e.button = Qt::MiddleButton; break;
            case WM_MBUTTONUP:   e.kind = RawEvent::MouseUp;   e.button = Qt::MiddleButton; break;
            case WM_XBUTTONDOWN: e.kind = RawEvent::MouseDown; e.button = xButton(info->mouseData); break;
            case WM_XBUTTONUP:   e.kind = RawEvent::MouseUp;   e.button = xButton(info->mouseData); break;
            case WM_MOUSEWHEEL:
                e.kind = RawEvent::Wheel;
                e.delta = int(short(HIWORD(info->mouseData)));
                break;
            default:
                queued = false;
            }
            if (queued)
                impl->push(e);
        }
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

LRESULT CALLBACK keyProc(int code, WPARAM wParam, LPARAM lParam)
{
    if (code == HC_ACTION) {
        const qint64 now = prism::MonoClock::nowNs();
        if (WinInputTelemetry::Impl *impl = g_impl.load()) {
            const auto *info = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lParam);
            const bool down = wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN;
            const bool up = wParam == WM_KEYUP || wParam == WM_SYSKEYUP;
            if (down || up) {
                RawEvent e;
                e.kind = down ? RawEvent::KeyDown : RawEvent::KeyUp;
                e.ns = now;
                e.vk = info->vkCode;
                e.scan = info->scanCode;
                e.extended = (info->flags & LLKHF_EXTENDED) != 0;
                impl->push(e);
            }
        }
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

QString keyText(unsigned vk, unsigned scan, int modifiers)
{
    BYTE state[256] = {};
    if (modifiers & Qt::ShiftModifier)
        state[VK_SHIFT] = 0x80;
    if (GetKeyState(VK_CAPITAL) & 1)
        state[VK_CAPITAL] = 1;
    const HWND foreground = GetForegroundWindow();
    const DWORD thread = foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
    const HKL layout = GetKeyboardLayout(thread);
    wchar_t buffer[8] = {};
    const int n = ToUnicodeEx(vk, scan, state, buffer, 8, kToUnicodeNoStateChange, layout);
    if (n <= 0 || buffer[0] < 0x20 || buffer[0] == 0x7F)
        return {};
    return QString::fromWCharArray(buffer, n);
}

}

void WinInputTelemetry::Impl::run(std::promise<bool> ready)
{
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    MSG msg;
    PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    threadId = GetCurrentThreadId();

    const HMODULE module = GetModuleHandleW(nullptr);
    mouseHook = SetWindowsHookExW(WH_MOUSE_LL, mouseProc, module, 0);
    keyHook = SetWindowsHookExW(WH_KEYBOARD_LL, keyProc, module, 0);
    const bool ok = mouseHook && keyHook;
    ready.set_value(ok);
    if (ok) {
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (mouseHook)
        UnhookWindowsHookEx(mouseHook);
    if (keyHook)
        UnhookWindowsHookEx(keyHook);
    mouseHook = nullptr;
    keyHook = nullptr;
}

WinInputTelemetry::WinInputTelemetry(QObject *parent)
    : InputTelemetry(parent)
    , m(std::make_unique<Impl>())
{
    m->owner = this;
}

WinInputTelemetry::~WinInputTelemetry()
{
    stop();
}

InputTelemetry::Probe WinInputTelemetry::probe()
{
    return {true, {}};
}

bool WinInputTelemetry::isRunning() const
{
    return m->running;
}

void WinInputTelemetry::setGeometrySource(std::function<CaptureGeometry()> source)
{
    m->geometry = std::move(source);
}

bool WinInputTelemetry::start()
{
    stop();
    m->pressed.clear();
    m->modifierKeys.clear();
    m->drainScheduled = false;
    {
        std::lock_guard<std::mutex> lock(m->mutex);
        m->queue.clear();
    }

    std::promise<bool> ready;
    std::future<bool> result = ready.get_future();
    g_impl = m.get();
    Impl *impl = m.get();
    m->thread = std::thread([impl, p = std::move(ready)]() mutable { impl->run(std::move(p)); });
    if (!result.get()) {
        m->thread.join();
        g_impl = nullptr;
        return false;
    }
    m->running = true;
    return true;
}

void WinInputTelemetry::stop()
{
    if (!m->thread.joinable())
        return;
    PostThreadMessageW(m->threadId, WM_QUIT, 0, 0);
    m->thread.join();
    g_impl = nullptr;
    m->running = false;
    m->threadId = 0;
}

void WinInputTelemetry::drain()
{
    std::vector<RawEvent> events;
    {
        std::lock_guard<std::mutex> lock(m->mutex);
        events.swap(m->queue);
    }
    m->drainScheduled = false;
    if (!m->running)
        return;

    const CaptureGeometry geometry = m->geometry ? m->geometry() : CaptureGeometry{};
    for (const RawEvent &e : events) {
        if (e.kind == RawEvent::KeyDown || e.kind == RawEvent::KeyUp) {
            const bool down = e.kind == RawEvent::KeyDown;
            if (down && m->pressed.contains(e.vk))
                continue;
            const int qtKey = InputKeymaps::qtKeyFromVirtualKey(e.vk, e.extended);
            if (down)
                m->pressed.insert(e.vk);
            else
                m->pressed.remove(e.vk);
            if (InputKeymaps::modifierForVirtualKey(e.vk) != Qt::NoModifier) {
                if (down)
                    m->modifierKeys.insert(e.vk);
                else
                    m->modifierKeys.remove(e.vk);
            }
            if (qtKey == 0)
                continue;

            int modifiers = 0;
            for (const unsigned vk : std::as_const(m->modifierKeys))
                modifiers |= InputKeymaps::modifierForVirtualKey(vk);

            KeyEvent key;
            key.tNs = e.ns;
            key.down = down;
            key.key = qtKey;
            key.modifiers = modifiers;
            if (down && !(modifiers & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
                key.text = keyText(e.vk, e.scan, modifiers);
            emit keyEvent(key);
            continue;
        }

        CursorEvent event;
        event.tNs = e.ns;
        const FramePoint fp = CaptureCoords::screenToFrame(QPointF(e.pt.x, e.pt.y), geometry);
        event.x = fp.x;
        event.y = fp.y;
        event.px = fp.px;
        event.py = fp.py;
        if (e.kind == RawEvent::Wheel) {
            event.kind = CursorEvent::Scroll;
            event.delta = e.delta;
        } else {
            event.kind = e.kind == RawEvent::MouseDown ? CursorEvent::Down : CursorEvent::Up;
            event.button = e.button;
        }
        emit cursorEvent(event);
    }
}
