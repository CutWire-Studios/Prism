#include "core/platform/capture/X11GrabBackend.h"

#include "core/time/MonoClock.h"

#include <QByteArray>
#include <QImage>
#include <QMetaObject>
#include <QThread>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>

#include <sys/ipc.h>
#include <sys/shm.h>

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/Xfixes.h>
#include <X11/extensions/Xrandr.h>

namespace {

constexpr const char *kRootId = "root";

struct Monitor {
    QString name;
    QRect rect;
    bool primary = false;
};

QList<Monitor> monitorsOf(Display *dpy)
{
    QList<Monitor> out;
    const Window root = DefaultRootWindow(dpy);
    int count = 0;
    XRRMonitorInfo *info = XRRGetMonitors(dpy, root, True, &count);
    for (int i = 0; i < count; ++i) {
        char *name = XGetAtomName(dpy, info[i].name);
        out.append({QString::fromUtf8(name), QRect(info[i].x, info[i].y, info[i].width, info[i].height),
                    info[i].primary != 0});
        if (name)
            XFree(name);
    }
    if (info)
        XRRFreeMonitors(info);
    return out;
}

QRect rootRect(Display *dpy)
{
    return QRect(0, 0, DisplayWidth(dpy, DefaultScreen(dpy)), DisplayHeight(dpy, DefaultScreen(dpy)));
}

}

class X11GrabThread : public QThread {
public:
    X11GrabThread(X11GrabBackend *owner, quint64 generation, const QString &targetId, int fps)
        : m_owner(owner)
        , m_generation(generation)
        , m_targetId(targetId)
        , m_fps(std::max(1, fps))
    {
    }

    void requestStop() { m_stop = true; }
    QRect rect() const { return m_rect; }

protected:
    void run() override
    {
        Display *dpy = XOpenDisplay(nullptr);
        if (!dpy) {
            fail(QObject::tr("Could not open the X display."));
            return;
        }
        const Window root = DefaultRootWindow(dpy);
        m_rect = resolveRect(dpy);

        XShmSegmentInfo shm{};
        XImage *image = XShmCreateImage(dpy, DefaultVisual(dpy, DefaultScreen(dpy)),
                                        DefaultDepth(dpy, DefaultScreen(dpy)), ZPixmap, nullptr, &shm,
                                        m_rect.width(), m_rect.height());
        if (!image || image->bits_per_pixel != 32) {
            if (image)
                XDestroyImage(image);
            XCloseDisplay(dpy);
            fail(QObject::tr("The X display uses a pixel format Prism cannot capture."));
            return;
        }
        shm.shmid = shmget(IPC_PRIVATE, size_t(image->bytes_per_line) * image->height, IPC_CREAT | 0600);
        shm.shmaddr = image->data = static_cast<char *>(shm.shmid >= 0 ? shmat(shm.shmid, nullptr, 0) : (void *)-1);
        shm.readOnly = False;
        if (shm.shmid < 0 || shm.shmaddr == reinterpret_cast<char *>(-1) || !XShmAttach(dpy, &shm)) {
            if (shm.shmid >= 0)
                shmctl(shm.shmid, IPC_RMID, nullptr);
            image->data = nullptr;
            XDestroyImage(image);
            XCloseDisplay(dpy);
            fail(QObject::tr("Could not set up shared memory for X11 screen capture."));
            return;
        }
        XSync(dpy, False);
        shmctl(shm.shmid, IPC_RMID, nullptr);

        int fixesEvent = 0;
        int fixesError = 0;
        XFixesQueryExtension(dpy, &fixesEvent, &fixesError);
        XFixesSelectCursorInput(dpy, root, XFixesDisplayCursorNotifyMask);

        QMetaObject::invokeMethod(m_owner, [o = m_owner, g = m_generation] { o->onRunning(g); },
                                  Qt::QueuedConnection);

        const qint64 period = 1'000'000'000LL / m_fps;
        qint64 next = prism::MonoClock::nowNs();
        unsigned long shapeSerial = 0;
        bool shapeDirty = true;
        bool sentPosition = false;
        int lastX = 0;
        int lastY = 0;
        bool lastVisible = false;
        QString failure;

        while (!m_stop) {
            const qint64 ptsNs = prism::MonoClock::nowNs();
            if (!XShmGetImage(dpy, root, image, m_rect.x(), m_rect.y(), AllPlanes)) {
                failure = QObject::tr("Capturing the X11 screen failed.");
                break;
            }
            QImage frame(m_rect.size(), QImage::Format_RGB32);
            for (int y = 0; y < image->height; ++y) {
                std::memcpy(frame.scanLine(y), image->data + qsizetype(y) * image->bytes_per_line,
                            size_t(image->width) * 4);
            }
            QMetaObject::invokeMethod(m_owner, [o = m_owner, g = m_generation, frame, ptsNs] {
                if (o->m_generation == g)
                    emit o->frameReady(frame, ptsNs);
            }, Qt::QueuedConnection);

            while (XPending(dpy)) {
                XEvent ev;
                XNextEvent(dpy, &ev);
                if (ev.type == fixesEvent + XFixesCursorNotify)
                    shapeDirty = true;
            }

            CursorSample sample;
            sample.ptsNs = prism::MonoClock::nowNs();
            Window rootReturn, child;
            int rx = 0, ry = 0, wx = 0, wy = 0;
            unsigned mask = 0;
            XQueryPointer(dpy, root, &rootReturn, &child, &rx, &ry, &wx, &wy, &mask);
            sample.visible = m_rect.contains(rx, ry);
            sample.px = std::clamp(rx - m_rect.x(), 0, m_rect.width() - 1);
            sample.py = std::clamp(ry - m_rect.y(), 0, m_rect.height() - 1);
            sample.x = double(sample.px) / m_rect.width();
            sample.y = double(sample.py) / m_rect.height();
            if (shapeDirty) {
                shapeDirty = false;
                if (XFixesCursorImage *ci = XFixesGetCursorImage(dpy)) {
                    if (ci->cursor_serial != shapeSerial || !sentPosition) {
                        shapeSerial = ci->cursor_serial;
                        QImage shape(ci->width, ci->height, QImage::Format_ARGB32_Premultiplied);
                        for (int y = 0; y < int(ci->height); ++y) {
                            auto *line = reinterpret_cast<quint32 *>(shape.scanLine(y));
                            for (int x = 0; x < int(ci->width); ++x)
                                line[x] = quint32(ci->pixels[y * ci->width + x]);
                        }
                        sample.shape = shape.convertToFormat(QImage::Format_ARGB32);
                        sample.hotX = ci->xhot;
                        sample.hotY = ci->yhot;
                    }
                    XFree(ci);
                }
            }
            if (!sentPosition || !sample.shape.isNull() || sample.px != lastX || sample.py != lastY
                || sample.visible != lastVisible) {
                sentPosition = true;
                lastX = sample.px;
                lastY = sample.py;
                lastVisible = sample.visible;
                QMetaObject::invokeMethod(m_owner, [o = m_owner, g = m_generation, sample] {
                    if (o->m_generation == g)
                        emit o->cursorMeta(sample);
                }, Qt::QueuedConnection);
            }

            next += period;
            const qint64 now = prism::MonoClock::nowNs();
            if (next <= now) {
                next = now;
                continue;
            }
            while (!m_stop && prism::MonoClock::nowNs() < next)
                QThread::usleep(std::min<qint64>((next - prism::MonoClock::nowNs()) / 1000, 5000));
        }

        XShmDetach(dpy, &shm);
        image->data = nullptr;
        XDestroyImage(image);
        shmdt(shm.shmaddr);
        XCloseDisplay(dpy);
        if (!failure.isEmpty())
            fail(failure);
    }

private:
    QRect resolveRect(Display *dpy) const
    {
        const QRect full = rootRect(dpy);
        if (m_targetId == QLatin1String(kRootId))
            return full;
        const QList<Monitor> monitors = monitorsOf(dpy);
        const Monitor *chosen = nullptr;
        for (const Monitor &m : monitors) {
            if (m.name == m_targetId)
                chosen = &m;
        }
        if (!chosen) {
            for (const Monitor &m : monitors) {
                if (m.primary)
                    chosen = &m;
            }
        }
        if (!chosen && !monitors.isEmpty())
            chosen = &monitors.first();
        const QRect rect = chosen ? chosen->rect.intersected(full) : full;
        return QRect(rect.x(), rect.y(), rect.width() & ~1, rect.height() & ~1);
    }

    void fail(const QString &message)
    {
        QMetaObject::invokeMethod(m_owner, [o = m_owner, g = m_generation, message] { o->onFailed(g, message); },
                                  Qt::QueuedConnection);
    }

    X11GrabBackend *m_owner;
    quint64 m_generation;
    QString m_targetId;
    int m_fps;
    std::atomic<bool> m_stop{false};
    QRect m_rect;
};

X11GrabBackend::X11GrabBackend(QObject *parent)
    : ScreenCaptureBackend(parent)
{
}

X11GrabBackend::~X11GrabBackend()
{
    stop();
}

bool X11GrabBackend::sessionIsX11()
{
    const QByteArray type = qgetenv("XDG_SESSION_TYPE").toLower();
    if (type == "wayland" || !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"))
        return false;
    return !qEnvironmentVariableIsEmpty("DISPLAY");
}

ScreenCaptureBackend::Probe X11GrabBackend::probe()
{
    if (!sessionIsX11())
        return {false, tr("X11 screen capture needs an X11 session."), false};
    Display *dpy = XOpenDisplay(nullptr);
    if (!dpy)
        return {false, tr("Could not open the X display."), false};
    int major = 0;
    int minor = 0;
    Bool pixmaps = False;
    const bool shm = XShmQueryVersion(dpy, &major, &minor, &pixmaps);
    int eventBase = 0;
    int errorBase = 0;
    const bool fixes = XFixesQueryExtension(dpy, &eventBase, &errorBase);
    XCloseDisplay(dpy);
    if (!shm || !fixes)
        return {false, tr("The X server lacks the MIT-SHM or XFixes extension needed for screen capture."), false};
    return {true, tr("Recording through X11: only whole displays can be captured, not single windows."), true};
}

void X11GrabBackend::start(const CaptureTarget &target)
{
    static std::once_flag threadsInit;
    std::call_once(threadsInit, [] { XInitThreads(); });
    stop();
    setState(State::Starting);
    m_thread = new X11GrabThread(this, ++m_generation, target.targetId, target.fps);
    m_thread->start();
}

void X11GrabBackend::stop()
{
    ++m_generation;
    if (m_thread) {
        m_thread->requestStop();
        m_thread->wait();
        delete m_thread;
        m_thread = nullptr;
    }
    setState(State::Idle);
}

void X11GrabBackend::refreshTargets()
{
    m_targets.clear();
    if (Display *dpy = XOpenDisplay(nullptr)) {
        const QList<Monitor> monitors = monitorsOf(dpy);
        for (const Monitor &m : monitors) {
            m_targets.append({m.name, tr("%1 (%2x%3)").arg(m.name).arg(m.rect.width()).arg(m.rect.height()),
                              CaptureTarget::Monitor});
        }
        const QRect full = rootRect(dpy);
        if (monitors.size() != 1) {
            m_targets.append({QLatin1String(kRootId),
                              tr("All screens (%1x%2)").arg(full.width()).arg(full.height()),
                              CaptureTarget::Monitor});
        }
        XCloseDisplay(dpy);
    }
    emit targetsChanged();
}

CaptureGeometry X11GrabBackend::geometry() const
{
    if (!m_thread || state() != State::Running || m_thread->rect().isEmpty())
        return {};
    return {QRectF(m_thread->rect()), m_thread->rect().size()};
}

void X11GrabBackend::onRunning(quint64 generation)
{
    if (generation == m_generation && state() == State::Starting)
        setState(State::Running);
}

void X11GrabBackend::onFailed(quint64 generation, const QString &message)
{
    if (generation != m_generation)
        return;
    stop();
    emit error(message);
}
