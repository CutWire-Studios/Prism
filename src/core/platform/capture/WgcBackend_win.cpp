#include "core/platform/capture/WgcBackend.h"

#include "core/time/MonoClock.h"

#include <QFileInfo>
#include <QHash>
#include <QOperatingSystemVersion>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <unknwn.h>
#include <d3d11.h>
#include <d3d11_4.h>
#include <dwmapi.h>
#include <dxgi.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

namespace wgc = winrt::Windows::Graphics::Capture;
namespace wdx = winrt::Windows::Graphics::DirectX;
namespace wd3d = winrt::Windows::Graphics::DirectX::Direct3D11;

namespace {

constexpr int kPoolBuffers = 6;
constexpr int kCursorIntervalMs = 8;
constexpr int kMaxPendingFrames = 8;
constexpr qint64 kClockSkewNs = 2'000'000'000LL;

QString hresultText(const winrt::hresult_error &e)
{
    return QString::fromWCharArray(e.message().c_str()).trimmed();
}

QString idFor(const char *prefix, const void *handle)
{
    return QStringLiteral("%1:%2").arg(QLatin1String(prefix)).arg(quintptr(handle), 0, 16);
}

quintptr handleOf(const QString &id, const char *prefix)
{
    const QString head = QLatin1String(prefix) + QLatin1Char(':');
    if (!id.startsWith(head))
        return 0;
    return quintptr(id.mid(head.size()).toULongLong(nullptr, 16));
}

QString processName(DWORD pid)
{
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return {};
    wchar_t path[MAX_PATH];
    DWORD size = MAX_PATH;
    QString name;
    if (QueryFullProcessImageNameW(process, 0, path, &size))
        name = QFileInfo(QString::fromWCharArray(path, int(size))).completeBaseName();
    CloseHandle(process);
    return name;
}

QRectF windowRect(HWND hwnd)
{
    RECT r{};
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r)))
        || GetWindowRect(hwnd, &r)) {
        return QRectF(r.left, r.top, r.right - r.left, r.bottom - r.top);
    }
    return {};
}

bool capturableWindow(HWND hwnd)
{
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd))
        return false;
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((ex & WS_EX_TOOLWINDOW) && !(ex & WS_EX_APPWINDOW))
        return false;
    if (GetWindow(hwnd, GW_OWNER) && !(ex & WS_EX_APPWINDOW))
        return false;
    if (GetWindowTextLengthW(hwnd) == 0)
        return false;
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked)
        return false;
    wchar_t cls[64];
    if (GetClassNameW(hwnd, cls, 64) && (!wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW")))
        return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    return pid != GetCurrentProcessId();
}

struct MonitorEnum {
    QVector<CaptureTargetInfo> *out;
    int index = 0;
};

BOOL CALLBACK onMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM param)
{
    auto *e = reinterpret_cast<MonitorEnum *>(param);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info))
        return TRUE;
    ++e->index;
    const int w = info.rcMonitor.right - info.rcMonitor.left;
    const int h = info.rcMonitor.bottom - info.rcMonitor.top;
    QString label = WgcBackend::tr("Display %1 (%2 x %3)").arg(e->index).arg(w).arg(h);
    if (info.dwFlags & MONITORINFOF_PRIMARY)
        label += WgcBackend::tr(", main");
    e->out->append({idFor("monitor", monitor), label, CaptureTarget::Monitor});
    return TRUE;
}

BOOL CALLBACK onWindow(HWND hwnd, LPARAM param)
{
    if (!capturableWindow(hwnd))
        return TRUE;
    wchar_t title[256];
    const int n = GetWindowTextW(hwnd, title, 256);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    QString label = QString::fromWCharArray(title, n);
    if (const QString app = processName(pid); !app.isEmpty())
        label += QStringLiteral(" (%1)").arg(app);
    reinterpret_cast<QVector<CaptureTargetInfo> *>(param)->append(
        {idFor("window", hwnd), label, CaptureTarget::Window});
    return TRUE;
}

/// Renders the cursor over black and over white; the difference gives the alpha, which also covers
/// monochrome and old-style masked cursors. Pixels that invert the background come out white.
QImage renderCursor(HCURSOR cursor, int &hotX, int &hotY)
{
    ICONINFO info{};
    if (!GetIconInfo(cursor, &info))
        return {};
    BITMAP bm{};
    const bool colour = info.hbmColor != nullptr;
    GetObjectW(colour ? info.hbmColor : info.hbmMask, sizeof(bm), &bm);
    const int w = bm.bmWidth;
    const int h = colour ? bm.bmHeight : bm.bmHeight / 2;
    hotX = int(info.xHotspot);
    hotY = int(info.yHotspot);
    if (info.hbmMask)
        DeleteObject(info.hbmMask);
    if (info.hbmColor)
        DeleteObject(info.hbmColor);
    if (w <= 0 || h <= 0)
        return {};

    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    void *bits = nullptr;
    HBITMAP dib = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    QImage result;
    if (dib && bits) {
        HGDIOBJ previous = SelectObject(dc, dib);
        const size_t bytes = size_t(w) * size_t(h) * 4;
        auto draw = [&](int fill) {
            std::memset(bits, fill, bytes);
            DrawIconEx(dc, 0, 0, cursor, w, h, 0, nullptr, DI_NORMAL);
            GdiFlush();
            return QByteArray(static_cast<const char *>(bits), qsizetype(bytes));
        };
        const QByteArray onBlack = draw(0x00);
        const QByteArray onWhite = draw(0xFF);
        SelectObject(dc, previous);

        result = QImage(w, h, QImage::Format_ARGB32);
        for (int y = 0; y < h; ++y) {
            auto *out = reinterpret_cast<QRgb *>(result.scanLine(y));
            for (int x = 0; x < w; ++x) {
                const auto *b = reinterpret_cast<const uchar *>(onBlack.constData()) + (size_t(y) * w + x) * 4;
                const auto *wt = reinterpret_cast<const uchar *>(onWhite.constData()) + (size_t(y) * w + x) * 4;
                const int diff = (int(wt[0]) - b[0] + int(wt[1]) - b[1] + int(wt[2]) - b[2]) / 3;
                const int alpha = std::clamp(255 - diff, 0, 255);
                if (alpha == 0) {
                    out[x] = 0;
                    continue;
                }
                auto unpremultiply = [&](int c) { return std::min(255, c * 255 / alpha); };
                out[x] = qRgba(unpremultiply(b[2]), unpremultiply(b[1]), unpremultiply(b[0]), alpha);
            }
        }
    }
    if (dib)
        DeleteObject(dib);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
    return result;
}

}

struct WgcBackend::Impl {
    WgcBackend *owner = nullptr;

    std::mutex mutex;
    bool active = false;

    winrt::com_ptr<ID3D11Device> device;
    winrt::com_ptr<ID3D11DeviceContext> context;
    winrt::com_ptr<ID3D11Texture2D> staging;
    D3D11_TEXTURE2D_DESC stagingDesc{};
    wd3d::IDirect3DDevice winrtDevice{nullptr};
    wgc::GraphicsCaptureItem item{nullptr};
    wgc::Direct3D11CaptureFramePool pool{nullptr};
    wgc::GraphicsCaptureSession session{nullptr};
    winrt::event_token frameToken{};
    winrt::event_token closedToken{};
    winrt::Windows::Graphics::SizeInt32 poolSize{};

    HWND window = nullptr;
    HMONITOR monitor = nullptr;
    QRectF monitorRect;
    std::atomic<int> frameW{0};
    std::atomic<int> frameH{0};
    std::atomic<int> pending{0};

    QTimer *cursorTimer = nullptr;
    HCURSOR lastCursor = nullptr;
    size_t lastShapeHash = 0;
    bool haveLast = false;
    bool lastVisible = false;
    int lastPx = -1;
    int lastPy = -1;

    QVector<CaptureTargetInfo> targets;

    QRectF rect() const { return window ? windowRect(window) : monitorRect; }

    void ensureStaging(const D3D11_TEXTURE2D_DESC &src)
    {
        if (staging && stagingDesc.Width == src.Width && stagingDesc.Height == src.Height
            && stagingDesc.Format == src.Format)
            return;
        D3D11_TEXTURE2D_DESC desc = src;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        desc.MiscFlags = 0;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.SampleDesc = {1, 0};
        staging = nullptr;
        winrt::check_hresult(device->CreateTexture2D(&desc, nullptr, staging.put()));
        stagingDesc = desc;
    }

    void onFrame(const wgc::Direct3D11CaptureFramePool &sender)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!active)
            return;
        try {
            const wgc::Direct3D11CaptureFrame frame = sender.TryGetNextFrame();
            if (!frame)
                return;

            const auto content = frame.ContentSize();
            if (content.Width != poolSize.Width || content.Height != poolSize.Height) {
                poolSize = content;
                pool.Recreate(winrtDevice, wdx::DirectXPixelFormat::B8G8R8A8UIntNormalized,
                              kPoolBuffers, content);
            }
            if (pending.load() >= kMaxPendingFrames)
                return;

            auto access = frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
            winrt::com_ptr<ID3D11Texture2D> texture;
            winrt::check_hresult(access->GetInterface(winrt::guid_of<ID3D11Texture2D>(), texture.put_void()));
            D3D11_TEXTURE2D_DESC desc{};
            texture->GetDesc(&desc);
            ensureStaging(desc);
            context->CopyResource(staging.get(), texture.get());

            D3D11_MAPPED_SUBRESOURCE mapped{};
            winrt::check_hresult(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped));
            const int w = int(std::min<UINT>(UINT(content.Width), desc.Width));
            const int h = int(std::min<UINT>(UINT(content.Height), desc.Height));
            QImage image(w, h, QImage::Format_RGB32);
            for (int y = 0; y < h; ++y) {
                std::memcpy(image.scanLine(y), static_cast<const uchar *>(mapped.pData) + size_t(y) * mapped.RowPitch,
                            size_t(w) * 4);
            }
            context->Unmap(staging.get(), 0);

            qint64 pts = frame.SystemRelativeTime().count() * 100;
            const qint64 now = prism::MonoClock::nowNs();
            if (qAbs(now - pts) > kClockSkewNs)
                pts = now;
            frameW = w;
            frameH = h;

            ++pending;
            WgcBackend *backend = owner;
            QMetaObject::invokeMethod(backend, [this, backend, image, pts] {
                --pending;
                emit backend->frameReady(image, pts);
            }, Qt::QueuedConnection);
        } catch (const winrt::hresult_error &) {
        }
    }

    void sampleCursor()
    {
        CURSORINFO ci{};
        ci.cbSize = sizeof(ci);
        if (!GetCursorInfo(&ci))
            return;
        const qint64 now = prism::MonoClock::nowNs();
        CaptureGeometry geometry = owner->geometry();
        const QPointF pt(ci.ptScreenPos.x, ci.ptScreenPos.y);
        const bool showing = (ci.flags & CURSOR_SHOWING) != 0;
        const bool visible = showing && geometry.isValid() && geometry.screenRect.contains(pt);
        const FramePoint fp = CaptureCoords::screenToFrame(pt, geometry);

        CursorSample sample;
        sample.ptsNs = now;
        sample.visible = visible;
        sample.px = fp.px;
        sample.py = fp.py;
        sample.x = fp.x;
        sample.y = fp.y;
        if (showing && ci.hCursor && ci.hCursor != lastCursor) {
            lastCursor = ci.hCursor;
            int hotX = 0;
            int hotY = 0;
            QImage shape = renderCursor(ci.hCursor, hotX, hotY);
            if (!shape.isNull()) {
                const size_t hash = qHashBits(shape.constBits(), size_t(shape.sizeInBytes()), size_t(hotX * 4099 + hotY));
                if (hash != lastShapeHash) {
                    lastShapeHash = hash;
                    sample.shape = shape;
                    sample.hotX = hotX;
                    sample.hotY = hotY;
                }
            }
        }

        const bool changed = !haveLast || visible != lastVisible || fp.px != lastPx || fp.py != lastPy
            || !sample.shape.isNull();
        if (!changed)
            return;
        haveLast = true;
        lastVisible = visible;
        lastPx = fp.px;
        lastPy = fp.py;
        emit owner->cursorMeta(sample);
    }

    void release()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            active = false;
        }
        if (cursorTimer)
            cursorTimer->stop();
        try {
            if (pool && frameToken.value)
                pool.FrameArrived(frameToken);
            if (item && closedToken.value)
                item.Closed(closedToken);
            if (session)
                session.Close();
            if (pool)
                pool.Close();
        } catch (const winrt::hresult_error &) {
        }
        frameToken = {};
        closedToken = {};
        session = nullptr;
        pool = nullptr;
        item = nullptr;
        winrtDevice = nullptr;
        staging = nullptr;
        context = nullptr;
        device = nullptr;
        stagingDesc = {};
        window = nullptr;
        monitor = nullptr;
        lastCursor = nullptr;
        lastShapeHash = 0;
        haveLast = false;
        frameW = 0;
        frameH = 0;
        pending = 0;
    }
};

WgcBackend::WgcBackend(QObject *parent)
    : ScreenCaptureBackend(parent)
    , m(std::make_unique<Impl>())
{
    m->owner = this;
    m->cursorTimer = new QTimer(this);
    m->cursorTimer->setTimerType(Qt::PreciseTimer);
    m->cursorTimer->setInterval(kCursorIntervalMs);
    connect(m->cursorTimer, &QTimer::timeout, this, [this] { m->sampleCursor(); });
}

WgcBackend::~WgcBackend()
{
    stop();
}

ScreenCaptureBackend::Probe WgcBackend::probe()
{
    const QOperatingSystemVersion os = QOperatingSystemVersion::current();
    if (os < QOperatingSystemVersion::Windows10 || os.microVersion() < 19041) {
        return {false,
                tr("Screen recording needs Windows 10 version 2004 (build 19041) or newer. Update Windows to use it."),
                false};
    }
    try {
        if (!wgc::GraphicsCaptureSession::IsSupported())
            return {false, tr("Windows Graphics Capture is not supported on this system."), false};
    } catch (const winrt::hresult_error &) {
        return {false, tr("Windows Graphics Capture is not available on this system."), false};
    }
    return {true, {}, true};
}

void WgcBackend::refreshTargets()
{
    QVector<CaptureTargetInfo> list;
    MonitorEnum monitors{&list};
    EnumDisplayMonitors(nullptr, nullptr, onMonitor, reinterpret_cast<LPARAM>(&monitors));
    EnumWindows(onWindow, reinterpret_cast<LPARAM>(&list));
    m->targets = list;
    emit targetsChanged();
}

QVector<CaptureTargetInfo> WgcBackend::targets() const
{
    return m->targets;
}

CaptureGeometry WgcBackend::geometry() const
{
    if (!m->window && !m->monitor)
        return {};
    CaptureGeometry g;
    g.screenRect = m->rect();
    g.framePx = QSize(m->frameW, m->frameH);
    if (g.framePx.isEmpty())
        g.framePx = g.screenRect.size().toSize();
    return g;
}

void WgcBackend::start(const CaptureTarget &target)
{
    stop();
    setState(State::Starting);

    try {
        const auto interop = winrt::get_activation_factory<wgc::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        const GUID itemId = winrt::guid_of<ABI::Windows::Graphics::Capture::IGraphicsCaptureItem>();

        if (const quintptr h = handleOf(target.targetId, "window")) {
            HWND hwnd = reinterpret_cast<HWND>(h);
            if (!IsWindow(hwnd)) {
                fail(tr("The selected window is no longer open."));
                return;
            }
            m->window = hwnd;
            winrt::check_hresult(interop->CreateForWindow(hwnd, itemId, winrt::put_abi(m->item)));
        } else if (const quintptr h = handleOf(target.targetId, "monitor")) {
            HMONITOR monitor = reinterpret_cast<HMONITOR>(h);
            MONITORINFO info{};
            info.cbSize = sizeof(info);
            if (!GetMonitorInfoW(monitor, &info)) {
                fail(tr("The selected display is no longer connected."));
                return;
            }
            m->monitor = monitor;
            m->monitorRect = QRectF(info.rcMonitor.left, info.rcMonitor.top,
                                    info.rcMonitor.right - info.rcMonitor.left,
                                    info.rcMonitor.bottom - info.rcMonitor.top);
            winrt::check_hresult(interop->CreateForMonitor(monitor, itemId, winrt::put_abi(m->item)));
        } else {
            fail(tr("Choose a display or window to record."));
            return;
        }

        winrt::check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                               D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                               D3D11_SDK_VERSION, m->device.put(), nullptr, m->context.put()));
        if (auto multithread = m->context.try_as<ID3D11Multithread>())
            multithread->SetMultithreadProtected(TRUE);
        const auto dxgi = m->device.as<IDXGIDevice>();
        winrt::com_ptr<::IInspectable> inspectable;
        winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgi.get(), inspectable.put()));
        m->winrtDevice = inspectable.as<wd3d::IDirect3DDevice>();

        m->poolSize = m->item.Size();
        m->frameW = m->poolSize.Width;
        m->frameH = m->poolSize.Height;
        m->pool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(
            m->winrtDevice, wdx::DirectXPixelFormat::B8G8R8A8UIntNormalized, kPoolBuffers, m->poolSize);
        m->session = m->pool.CreateCaptureSession(m->item);

        using winrt::Windows::Foundation::Metadata::ApiInformation;
        if (ApiInformation::IsPropertyPresent(L"Windows.Graphics.Capture.GraphicsCaptureSession", L"IsCursorCaptureEnabled"))
            m->session.IsCursorCaptureEnabled(false);
        if (ApiInformation::IsPropertyPresent(L"Windows.Graphics.Capture.GraphicsCaptureSession", L"IsBorderRequired")) {
            try {
                m->session.IsBorderRequired(false);
            } catch (const winrt::hresult_error &) {
            }
        }

        {
            std::lock_guard<std::mutex> lock(m->mutex);
            m->active = true;
        }
        Impl *impl = m.get();
        m->frameToken = m->pool.FrameArrived([impl](const wgc::Direct3D11CaptureFramePool &sender,
                                                    const winrt::Windows::Foundation::IInspectable &) {
            impl->onFrame(sender);
        });
        m->closedToken = m->item.Closed([this](const wgc::GraphicsCaptureItem &,
                                               const winrt::Windows::Foundation::IInspectable &) {
            QMetaObject::invokeMethod(this, [this] {
                if (state() != State::Idle)
                    fail(tr("The captured window or display was closed."));
            }, Qt::QueuedConnection);
        });

        m->session.StartCapture();
        m->cursorTimer->start();
        QMetaObject::invokeMethod(this, [this] {
            if (state() == State::Starting)
                setState(State::Running);
        }, Qt::QueuedConnection);
    } catch (const winrt::hresult_error &e) {
        fail(tr("Could not start Windows screen capture: %1").arg(hresultText(e)));
    }
}

void WgcBackend::stop()
{
    m->release();
    setState(State::Idle);
}

void WgcBackend::fail(const QString &message)
{
    stop();
    emit error(message);
}
