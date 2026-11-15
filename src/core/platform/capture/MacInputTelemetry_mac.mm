#include "core/platform/capture/MacInputTelemetry.h"

#include "core/platform/capture/InputKeymaps.h"
#include "core/platform/capture/MacClock.h"

#include <QSet>

#include <atomic>
#include <future>
#include <mutex>
#include <thread>
#include <vector>

#import <ApplicationServices/ApplicationServices.h>
#import <CoreFoundation/CoreFoundation.h>
#import <CoreGraphics/CoreGraphics.h>

namespace {

struct RawEvent {
    enum Kind { MouseDown, MouseUp, Wheel, KeyDown, KeyUp, FlagsChanged };

    Kind    kind = MouseDown;
    qint64  ns = 0;
    CGPoint location{};
    int     button = 0;
    int     delta = 0;
    unsigned keyCode = 0;
    bool    modifierActive = false;
    QString text;
};

int qtButton(CGEventType type, int64_t number)
{
    if (type == kCGEventLeftMouseDown || type == kCGEventLeftMouseUp)
        return Qt::LeftButton;
    if (type == kCGEventRightMouseDown || type == kCGEventRightMouseUp)
        return Qt::RightButton;
    switch (number) {
    case 2: return Qt::MiddleButton;
    case 3: return Qt::BackButton;
    case 4: return Qt::ForwardButton;
    default: return Qt::ExtraButton1;
    }
}

CGEventMask maskOf(CGEventType type)
{
    return CGEventMask(1) << type;
}

}

struct MacInputTelemetry::Impl {
    MacInputTelemetry *owner = nullptr;

    std::thread thread;
    std::atomic<bool> running{false};
    std::atomic<bool> drainScheduled{false};
    CFRunLoopRef runLoop = nullptr;
    CFMachPortRef tap = nullptr;

    std::mutex mutex;
    std::vector<RawEvent> queue;

    std::function<CaptureGeometry()> geometry;
    QSet<unsigned> pressed;
    QSet<unsigned> modifierKeys;

    void push(RawEvent event)
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            queue.push_back(std::move(event));
        }
        if (!drainScheduled.exchange(true)) {
            MacInputTelemetry *target = owner;
            QMetaObject::invokeMethod(target, [target] { target->drain(); }, Qt::QueuedConnection);
        }
    }

    void handle(CGEventType type, CGEventRef event);
    void run(std::promise<bool> ready);
};

namespace {

CGEventRef tapCallback(CGEventTapProxy, CGEventType type, CGEventRef event, void *info)
{
    auto *impl = static_cast<MacInputTelemetry::Impl *>(info);
    if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) {
        if (impl->tap)
            CGEventTapEnable(impl->tap, true);
        return event;
    }
    impl->handle(type, event);
    return event;
}

}

void MacInputTelemetry::Impl::handle(CGEventType type, CGEventRef event)
{
    RawEvent e;
    e.ns = MacClock::absoluteTicksToMono(CGEventGetTimestamp(event));
    e.location = CGEventGetLocation(event);

    switch (type) {
    case kCGEventLeftMouseDown:
    case kCGEventRightMouseDown:
    case kCGEventOtherMouseDown:
        e.kind = RawEvent::MouseDown;
        e.button = qtButton(type, CGEventGetIntegerValueField(event, kCGMouseEventButtonNumber));
        break;
    case kCGEventLeftMouseUp:
    case kCGEventRightMouseUp:
    case kCGEventOtherMouseUp:
        e.kind = RawEvent::MouseUp;
        e.button = qtButton(type, CGEventGetIntegerValueField(event, kCGMouseEventButtonNumber));
        break;
    case kCGEventScrollWheel: {
        e.kind = RawEvent::Wheel;
        const double lines = CGEventGetDoubleValueField(event, kCGScrollWheelEventFixedPtDeltaAxis1);
        e.delta = int(lines * 120.0);
        if (e.delta == 0)
            return;
        break;
    }
    case kCGEventKeyDown:
    case kCGEventKeyUp:
        if (CGEventGetIntegerValueField(event, kCGKeyboardEventAutorepeat) != 0)
            return;
        e.kind = type == kCGEventKeyDown ? RawEvent::KeyDown : RawEvent::KeyUp;
        e.keyCode = unsigned(CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode));
        if (type == kCGEventKeyDown) {
            const CGEventFlags flags = CGEventGetFlags(event);
            if (!(flags & (kCGEventFlagMaskControl | kCGEventFlagMaskCommand))) {
                UniChar chars[4];
                UniCharCount length = 0;
                CGEventKeyboardGetUnicodeString(event, 4, &length, chars);
                if (length > 0 && chars[0] >= 0x20 && chars[0] != 0x7F
                    && !(chars[0] >= 0xF700 && chars[0] <= 0xF8FF))
                    e.text = QString(reinterpret_cast<const QChar *>(chars), int(length));
            }
        }
        break;
    case kCGEventFlagsChanged: {
        e.kind = RawEvent::FlagsChanged;
        e.keyCode = unsigned(CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode));
        const CGEventFlags flags = CGEventGetFlags(event);
        switch (e.keyCode) {
        case 0x38: case 0x3C: e.modifierActive = flags & kCGEventFlagMaskShift; break;
        case 0x3B: case 0x3E: e.modifierActive = flags & kCGEventFlagMaskControl; break;
        case 0x3A: case 0x3D: e.modifierActive = flags & kCGEventFlagMaskAlternate; break;
        case 0x36: case 0x37: e.modifierActive = flags & kCGEventFlagMaskCommand; break;
        case 0x39:            e.modifierActive = flags & kCGEventFlagMaskAlphaShift; break;
        default:
            return;
        }
        break;
    }
    default:
        return;
    }
    push(std::move(e));
}

void MacInputTelemetry::Impl::run(std::promise<bool> ready)
{
    const CGEventMask mask = maskOf(kCGEventLeftMouseDown) | maskOf(kCGEventLeftMouseUp)
        | maskOf(kCGEventRightMouseDown) | maskOf(kCGEventRightMouseUp)
        | maskOf(kCGEventOtherMouseDown) | maskOf(kCGEventOtherMouseUp)
        | maskOf(kCGEventScrollWheel) | maskOf(kCGEventKeyDown) | maskOf(kCGEventKeyUp)
        | maskOf(kCGEventFlagsChanged);

    tap = CGEventTapCreate(kCGSessionEventTap, kCGHeadInsertEventTap, kCGEventTapOptionListenOnly,
                           mask, tapCallback, this);
    if (!tap) {
        ready.set_value(false);
        return;
    }
    CFRunLoopSourceRef source = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, tap, 0);
    runLoop = CFRunLoopGetCurrent();
    CFRunLoopAddSource(runLoop, source, kCFRunLoopCommonModes);
    CGEventTapEnable(tap, true);
    ready.set_value(true);

    CFRunLoopRun();

    CGEventTapEnable(tap, false);
    CFRunLoopRemoveSource(runLoop, source, kCFRunLoopCommonModes);
    CFRelease(source);
    CFMachPortInvalidate(tap);
    CFRelease(tap);
    tap = nullptr;
    runLoop = nullptr;
}

MacInputTelemetry::MacInputTelemetry(QObject *parent)
    : InputTelemetry(parent)
    , m(std::make_unique<Impl>())
{
    m->owner = this;
}

MacInputTelemetry::~MacInputTelemetry()
{
    stop();
}

InputTelemetry::Probe MacInputTelemetry::probe()
{
    if (CGPreflightListenEventAccess())
        return {true, {}};
    return {false,
            tr("Recording clicks and keystrokes needs the Input Monitoring permission. Allow Prism in "
               "System Settings > Privacy & Security > Input Monitoring, then quit and reopen Prism.")};
}

bool MacInputTelemetry::isRunning() const
{
    return m->running;
}

void MacInputTelemetry::setGeometrySource(std::function<CaptureGeometry()> source)
{
    m->geometry = std::move(source);
}

bool MacInputTelemetry::start()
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
    Impl *impl = m.get();
    m->thread = std::thread([impl, p = std::move(ready)]() mutable { impl->run(std::move(p)); });
    if (!result.get()) {
        m->thread.join();
        return false;
    }
    m->running = true;
    return true;
}

void MacInputTelemetry::stop()
{
    if (!m->thread.joinable())
        return;
    if (m->runLoop)
        CFRunLoopStop(m->runLoop);
    m->thread.join();
    m->running = false;
}

void MacInputTelemetry::drain()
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
        if (e.kind == RawEvent::KeyDown || e.kind == RawEvent::KeyUp || e.kind == RawEvent::FlagsChanged) {
            bool down = e.kind == RawEvent::KeyDown;
            if (e.kind == RawEvent::FlagsChanged)
                down = e.modifierActive && !m->pressed.contains(e.keyCode);
            const bool alreadyDown = m->pressed.contains(e.keyCode);
            if (e.kind == RawEvent::FlagsChanged && e.keyCode != 0x39 && !e.modifierActive && !alreadyDown)
                continue;
            if (down)
                m->pressed.insert(e.keyCode);
            else
                m->pressed.remove(e.keyCode);

            if (InputKeymaps::modifierForMacKeyCode(e.keyCode) != Qt::NoModifier) {
                if (down)
                    m->modifierKeys.insert(e.keyCode);
                else
                    m->modifierKeys.remove(e.keyCode);
            }
            const int qtKey = InputKeymaps::qtKeyFromMacKeyCode(e.keyCode);
            if (qtKey == 0)
                continue;

            int modifiers = 0;
            for (const unsigned code : std::as_const(m->modifierKeys))
                modifiers |= InputKeymaps::modifierForMacKeyCode(code);

            KeyEvent key;
            key.tNs = e.ns;
            key.down = down;
            key.key = qtKey;
            key.modifiers = modifiers;
            key.text = e.text;
            emit keyEvent(key);
            continue;
        }

        CursorEvent event;
        event.tNs = e.ns;
        const FramePoint fp = CaptureCoords::screenToFrame(QPointF(e.location.x, e.location.y), geometry);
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
