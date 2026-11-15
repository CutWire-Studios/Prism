#include "core/platform/capture/EvdevTelemetry.h"

#include "core/platform/capture/EvdevKeymap.h"
#include "core/time/MonoClock.h"

#include <QDir>
#include <QSocketNotifier>

#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <sys/inotify.h>
#include <time.h>
#include <unistd.h>

#ifdef PRISM_HAVE_EVDEV
#include <libevdev/libevdev.h>
#endif

namespace {

constexpr const char *kInputDir = "/dev/input";

QString inputHint()
{
    return EvdevTelemetry::tr("Recording clicks and keystrokes needs read access to /dev/input. Add "
                              "your user to the \"input\" group (sudo usermod -aG input $USER), then "
                              "log out and back in.");
}

}

#ifdef PRISM_HAVE_EVDEV

struct EvdevTelemetry::Device {
    QString path;
    int fd = -1;
    libevdev *dev = nullptr;
    bool mouse = false;
    bool keyboard = false;
    bool hiResWheel = false;
    bool monotonic = false;
    std::unique_ptr<QSocketNotifier> notifier;

    ~Device()
    {
        notifier.reset();
        if (dev)
            libevdev_free(dev);
        if (fd >= 0)
            ::close(fd);
    }
};

namespace {

struct Capabilities {
    bool mouse = false;
    bool keyboard = false;
};

Capabilities capabilitiesOf(libevdev *dev)
{
    Capabilities c;
    c.mouse = libevdev_has_event_code(dev, EV_KEY, BTN_LEFT);
    c.keyboard = libevdev_has_event_code(dev, EV_KEY, KEY_A)
        && libevdev_has_event_code(dev, EV_KEY, KEY_ENTER);
    return c;
}

QStringList eventNodes()
{
    return QDir(QLatin1String(kInputDir))
        .entryList({QStringLiteral("event*")}, QDir::System | QDir::Files | QDir::Readable, QDir::Name);
}

}

EvdevTelemetry::EvdevTelemetry(QObject *parent)
    : InputTelemetry(parent)
{
}

EvdevTelemetry::~EvdevTelemetry()
{
    stop();
}

InputTelemetry::Probe EvdevTelemetry::probe()
{
    const QDir dir{QLatin1String(kInputDir)};
    const QStringList all = dir.entryList({QStringLiteral("event*")},
                                          QDir::System | QDir::Files, QDir::Name);
    for (const QString &name : all) {
        const int fd = ::open(dir.filePath(name).toLocal8Bit().constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        libevdev *dev = nullptr;
        bool usable = false;
        if (libevdev_new_from_fd(fd, &dev) == 0) {
            const Capabilities c = capabilitiesOf(dev);
            usable = c.mouse || c.keyboard;
            libevdev_free(dev);
        }
        ::close(fd);
        if (usable)
            return {true, {}};
    }
    return {false, inputHint()};
}

bool EvdevTelemetry::start()
{
    stop();

    m_inotifyFd = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (m_inotifyFd >= 0) {
        ::inotify_add_watch(m_inotifyFd, kInputDir, IN_CREATE | IN_DELETE | IN_ATTRIB);
        m_inotifyNotifier = std::make_unique<QSocketNotifier>(m_inotifyFd, QSocketNotifier::Read);
        connect(m_inotifyNotifier.get(), &QSocketNotifier::activated, this, [this] { onInotify(); });
    }

    m_modifiers = 0;
    scan();
    m_running = !m_devices.isEmpty();
    if (!m_running)
        stop();
    return m_running;
}

void EvdevTelemetry::stop()
{
    m_devices.clear();
    m_inotifyNotifier.reset();
    if (m_inotifyFd >= 0) {
        ::close(m_inotifyFd);
        m_inotifyFd = -1;
    }
    m_running = false;
}

void EvdevTelemetry::scan()
{
    for (const QString &name : eventNodes())
        openDevice(QDir(QLatin1String(kInputDir)).filePath(name));
}

void EvdevTelemetry::openDevice(const QString &path)
{
    if (m_devices.contains(path))
        return;
    const int fd = ::open(path.toLocal8Bit().constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return;
    auto device = std::make_shared<Device>();
    device->fd = fd;
    if (libevdev_new_from_fd(fd, &device->dev) != 0) {
        device->dev = nullptr;
        return;
    }
    const Capabilities c = capabilitiesOf(device->dev);
    if (!c.mouse && !c.keyboard)
        return;

    device->path = path;
    device->mouse = c.mouse;
    device->keyboard = c.keyboard;
    device->hiResWheel = libevdev_has_event_code(device->dev, EV_REL, REL_WHEEL_HI_RES);
    device->monotonic = libevdev_set_clock_id(device->dev, CLOCK_MONOTONIC) == 0;
    device->notifier = std::make_unique<QSocketNotifier>(fd, QSocketNotifier::Read);
    Device *raw = device.get();
    connect(device->notifier.get(), &QSocketNotifier::activated, this, [this, raw] { drain(*raw); });
    m_devices.insert(path, device);
}

void EvdevTelemetry::closeDevice(const QString &path)
{
    m_devices.remove(path);
}

void EvdevTelemetry::onInotify()
{
    alignas(inotify_event) char buffer[4096];
    for (;;) {
        const ssize_t n = ::read(m_inotifyFd, buffer, sizeof(buffer));
        if (n <= 0)
            break;
        for (char *p = buffer; p < buffer + n;) {
            const auto *event = reinterpret_cast<const inotify_event *>(p);
            p += sizeof(inotify_event) + event->len;
            if (event->len == 0)
                continue;
            const QString name = QString::fromLocal8Bit(event->name);
            if (!name.startsWith(QLatin1String("event")))
                continue;
            const QString path = QDir(QLatin1String(kInputDir)).filePath(name);
            if (event->mask & IN_DELETE)
                closeDevice(path);
            else
                openDevice(path);   // IN_ATTRIB covers udev granting access after creation
        }
    }
}

void EvdevTelemetry::drain(Device &device)
{
    input_event ev;
    int flags = LIBEVDEV_READ_FLAG_NORMAL;
    for (;;) {
        const int rc = libevdev_next_event(device.dev, flags, &ev);
        if (rc == -EAGAIN)
            break;
        if (rc < 0) {
            device.notifier->setEnabled(false);
            const QString path = device.path;
            QMetaObject::invokeMethod(this, [this, path] { closeDevice(path); }, Qt::QueuedConnection);
            return;
        }
        if (rc == LIBEVDEV_READ_STATUS_SYNC) {
            flags = LIBEVDEV_READ_FLAG_SYNC;
            continue;
        }
        flags = LIBEVDEV_READ_FLAG_NORMAL;
        const qint64 t = device.monotonic
            ? qint64(ev.time.tv_sec) * 1000000000LL + qint64(ev.time.tv_usec) * 1000LL
            : prism::MonoClock::nowNs();
        handleEvent(device, ev.type, ev.code, ev.value, t);
    }
}

void EvdevTelemetry::handleEvent(Device &device, int type, int code, int value, qint64 tNs)
{
    if (type == EV_REL && device.mouse) {
        if (code == REL_WHEEL_HI_RES || (code == REL_WHEEL && !device.hiResWheel)) {
            CursorEvent e;
            e.tNs = tNs;
            e.kind = CursorEvent::Scroll;
            e.delta = code == REL_WHEEL ? value * 120 : value;
            emit cursorEvent(e);
        }
        return;
    }
    if (type != EV_KEY)
        return;

    if (const int button = EvdevKeymap::mouseButton(code); button != 0 && device.mouse) {
        if (value == 2)
            return;
        CursorEvent e;
        e.tNs = tNs;
        e.kind = value ? CursorEvent::Down : CursorEvent::Up;
        e.button = button;
        emit cursorEvent(e);
        return;
    }

    if (!device.keyboard || value == 2)
        return;
    const int qtKey = EvdevKeymap::qtKey(code);
    if (qtKey == 0)
        return;

    const Qt::KeyboardModifier modifier = EvdevKeymap::modifierFor(code);
    if (modifier != Qt::NoModifier) {
        if (value)
            m_modifiers |= modifier;
        else
            m_modifiers &= ~int(modifier);
    }

    KeyEvent e;
    e.tNs = tNs;
    e.down = value != 0;
    e.key = qtKey;
    e.modifiers = m_modifiers;
    if (!(m_modifiers & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
        e.text = EvdevKeymap::usText(code, m_modifiers & Qt::ShiftModifier);
    emit keyEvent(e);
}

#else

struct EvdevTelemetry::Device {};

EvdevTelemetry::EvdevTelemetry(QObject *parent)
    : InputTelemetry(parent)
{
}

EvdevTelemetry::~EvdevTelemetry() = default;

InputTelemetry::Probe EvdevTelemetry::probe()
{
    return {false, tr("This build has no libevdev support, so clicks and keystrokes cannot be recorded.")};
}

bool EvdevTelemetry::start() { return false; }
void EvdevTelemetry::stop() {}
void EvdevTelemetry::scan() {}
void EvdevTelemetry::openDevice(const QString &) {}
void EvdevTelemetry::closeDevice(const QString &) {}
void EvdevTelemetry::drain(Device &) {}
void EvdevTelemetry::onInotify() {}
void EvdevTelemetry::handleEvent(Device &, int, int, int, qint64) {}

#endif
