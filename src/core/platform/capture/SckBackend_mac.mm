#include "core/platform/capture/SckBackend.h"

#include "core/media/PcmResampler.h"
#include "core/platform/capture/MacClock.h"
#include "core/time/MonoClock.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>

#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>

#include <unistd.h>

namespace {

constexpr int kCursorIntervalMs = 8;
constexpr qint64 kShapeIntervalNs = 100'000'000LL;
constexpr int kMaxPendingFrames = 8;
constexpr int kCaptureAudioRate = 48000;
constexpr int kOutputAudioRate = 44100;

struct StartResult {
    bool    ok = false;
    QString error;
    quint32 displayId = 0;
    quint32 windowId = 0;
    QSize   framePx;
};

struct Shared {
    std::mutex mutex;
    SckBackend *owner = nullptr;
    bool active = false;
    std::atomic<int> pending{0};
    PcmResampler resampler;
    bool resamplerReady = false;
    std::function<void(const QString &)> onStopped;
    id stream = nil;
    id output = nil;
    dispatch_queue_t queue = nil;
};
using SharedPtr = std::shared_ptr<Shared>;

void post(const SharedPtr &shared, std::function<void()> fn)
{
    std::lock_guard<std::mutex> lock(shared->mutex);
    if (!shared->owner)
        return;
    QMetaObject::invokeMethod(shared->owner, [fn = std::move(fn)] { fn(); }, Qt::QueuedConnection);
}

QString toQString(NSString *s)
{
    return s ? QString::fromNSString(s) : QString();
}

double displayScale(CGDirectDisplayID id, CGSize *pixels = nullptr)
{
    double scale = 1.0;
    if (CGDisplayModeRef mode = CGDisplayCopyDisplayMode(id)) {
        const size_t pointW = CGDisplayModeGetWidth(mode);
        const size_t pixelW = CGDisplayModeGetPixelWidth(mode);
        if (pointW > 0)
            scale = double(pixelW) / double(pointW);
        if (pixels)
            *pixels = CGSizeMake(double(pixelW), double(CGDisplayModeGetPixelHeight(mode)));
        CGDisplayModeRelease(mode);
    }
    return scale;
}

double scaleAtPoint(CGPoint point)
{
    CGDirectDisplayID display = CGMainDisplayID();
    uint32_t count = 0;
    CGGetDisplaysWithPoint(point, 1, &display, &count);
    return displayScale(display);
}

qint64 sampleTimeNs(CMSampleBufferRef sampleBuffer)
{
    const CMTime t = CMSampleBufferGetPresentationTimeStamp(sampleBuffer);
    if (!CMTIME_IS_NUMERIC(t))
        return prism::MonoClock::nowNs();
    const CMTime ns = CMTimeConvertScale(t, 1000000000, kCMTimeRoundingMethod_Default);
    return MacClock::absoluteNsToMono(ns.value);
}

QImage cursorImage(NSCursor *cursor, int &hotX, int &hotY)
{
    NSImage *image = cursor.image;
    if (!image)
        return {};
    NSRect rect = NSMakeRect(0, 0, image.size.width, image.size.height);
    CGImageRef cg = [image CGImageForProposedRect:&rect context:nil hints:nil];
    if (!cg)
        return {};
    const int w = int(CGImageGetWidth(cg));
    const int h = int(CGImageGetHeight(cg));
    if (w <= 0 || h <= 0)
        return {};
    QImage out(w, h, QImage::Format_ARGB32_Premultiplied);
    out.fill(0);
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(out.bits(), size_t(w), size_t(h), 8, size_t(out.bytesPerLine()),
                                             space, kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Host);
    CGColorSpaceRelease(space);
    if (!ctx)
        return {};
    CGContextDrawImage(ctx, CGRectMake(0, 0, w, h), cg);
    CGContextRelease(ctx);
    const double sx = image.size.width > 0 ? w / image.size.width : 1.0;
    const double sy = image.size.height > 0 ? h / image.size.height : 1.0;
    hotX = int(cursor.hotSpot.x * sx);
    hotY = int(cursor.hotSpot.y * sy);
    return out.convertToFormat(QImage::Format_ARGB32);
}

API_AVAILABLE(macos(12.3))
QVector<CaptureTargetInfo> targetsOf(SCShareableContent *content)
{
    QVector<CaptureTargetInfo> out;
    int index = 0;
    for (SCDisplay *display in content.displays) {
        ++index;
        CGSize pixels = CGSizeZero;
        displayScale(display.displayID, &pixels);
        QString label = SckBackend::tr("Display %1 (%2 x %3)").arg(index).arg(int(pixels.width)).arg(int(pixels.height));
        if (CGDisplayIsMain(display.displayID))
            label += SckBackend::tr(", main");
        out.append({QStringLiteral("display:%1").arg(display.displayID), label, CaptureTarget::Monitor});
    }
    for (SCWindow *window in content.windows) {
        if (!window.onScreen || window.windowLayer != 0 || window.title.length == 0)
            continue;
        if (window.frame.size.width < 64 || window.frame.size.height < 64)
            continue;
        SCRunningApplication *app = window.owningApplication;
        if (app && app.processID == getpid())
            continue;
        QString label = toQString(window.title);
        if (app && app.applicationName.length > 0)
            label += QStringLiteral(" (%1)").arg(toQString(app.applicationName));
        out.append({QStringLiteral("window:%1").arg(window.windowID), label, CaptureTarget::Window});
    }
    return out;
}

}

API_AVAILABLE(macos(12.3))
@interface PrismSckOutput : NSObject <SCStreamOutput, SCStreamDelegate>
- (instancetype)initWithShared:(SharedPtr)shared;
@end

@implementation PrismSckOutput {
    SharedPtr _shared;
}

- (instancetype)initWithShared:(SharedPtr)shared
{
    if ((self = [super init]))
        _shared = std::move(shared);
    return self;
}

- (void)stream:(SCStream *)stream didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer ofType:(SCStreamOutputType)type
{
    if (!CMSampleBufferIsValid(sampleBuffer))
        return;
    if (type == SCStreamOutputTypeScreen) {
        [self handleScreen:sampleBuffer];
    } else if (@available(macOS 13.0, *)) {
        if (type == SCStreamOutputTypeAudio)
            [self handleAudio:sampleBuffer];
    }
}

- (void)stream:(SCStream *)stream didStopWithError:(NSError *)error
{
    const QString message = toQString(error.localizedDescription);
    SharedPtr shared = _shared;
    post(shared, [shared, message] {
        if (shared->onStopped)
            shared->onStopped(message);
    });
}

- (void)handleScreen:(CMSampleBufferRef)sampleBuffer
{
    CFArrayRef attachments = CMSampleBufferGetSampleAttachmentsArray(sampleBuffer, false);
    if (!attachments || CFArrayGetCount(attachments) == 0)
        return;
    NSDictionary *info = (__bridge NSDictionary *)CFArrayGetValueAtIndex(attachments, 0);
    NSNumber *status = info[SCStreamFrameInfoStatus];
    if (!status || status.integerValue != SCFrameStatusComplete)
        return;
    CVImageBufferRef pixels = CMSampleBufferGetImageBuffer(sampleBuffer);
    if (!pixels)
        return;
    if (_shared->pending.load() >= kMaxPendingFrames)
        return;

    const qint64 pts = sampleTimeNs(sampleBuffer);
    CVPixelBufferLockBaseAddress(pixels, kCVPixelBufferLock_ReadOnly);
    const int w = int(CVPixelBufferGetWidth(pixels));
    const int h = int(CVPixelBufferGetHeight(pixels));
    const QImage image = QImage(static_cast<const uchar *>(CVPixelBufferGetBaseAddress(pixels)), w, h,
                                int(CVPixelBufferGetBytesPerRow(pixels)), QImage::Format_RGB32).copy();
    CVPixelBufferUnlockBaseAddress(pixels, kCVPixelBufferLock_ReadOnly);

    SharedPtr shared = _shared;
    std::lock_guard<std::mutex> lock(shared->mutex);
    if (!shared->owner || !shared->active)
        return;
    ++shared->pending;
    SckBackend *owner = shared->owner;
    QMetaObject::invokeMethod(owner, [owner, shared, image, pts] {
        --shared->pending;
        emit owner->frameReady(image, pts);
    }, Qt::QueuedConnection);
}

- (void)handleAudio:(CMSampleBufferRef)sampleBuffer
{
    CMFormatDescriptionRef format = CMSampleBufferGetFormatDescription(sampleBuffer);
    const AudioStreamBasicDescription *asbd = format ? CMAudioFormatDescriptionGetStreamBasicDescription(format) : nullptr;
    if (!asbd || asbd->mFormatID != kAudioFormatLinearPCM || !(asbd->mFormatFlags & kAudioFormatFlagIsFloat)
        || asbd->mBitsPerChannel != 32)
        return;

    size_t listSize = 0;
    CMSampleBufferGetAudioBufferListWithRetainedBlockBuffer(sampleBuffer, &listSize, nullptr, 0, nullptr, nullptr, 0, nullptr);
    if (listSize == 0)
        return;
    std::unique_ptr<void, decltype(&free)> storage(malloc(listSize), &free);
    auto *list = static_cast<AudioBufferList *>(storage.get());
    CMBlockBufferRef block = nullptr;
    const OSStatus status = CMSampleBufferGetAudioBufferListWithRetainedBlockBuffer(
        sampleBuffer, nullptr, list, listSize, kCFAllocatorSystemDefault, kCFAllocatorSystemDefault,
        kCMSampleBufferFlag_AudioBufferList_Assure16ByteAlignment, &block);
    if (status != noErr || list->mNumberBuffers == 0)
        return;

    const bool planar = asbd->mFormatFlags & kAudioFormatFlagIsNonInterleaved;
    const int channels = int(asbd->mChannelsPerFrame);
    qint64 frames = 0;
    QByteArray pcm;
    if (planar) {
        frames = qint64(list->mBuffers[0].mDataByteSize / sizeof(float));
        pcm.resize(qsizetype(frames * 2 * sizeof(float)));
        auto *out = reinterpret_cast<float *>(pcm.data());
        const auto *left = static_cast<const float *>(list->mBuffers[0].mData);
        const auto *right = list->mNumberBuffers > 1 ? static_cast<const float *>(list->mBuffers[1].mData) : left;
        for (qint64 i = 0; i < frames; ++i) {
            out[2 * i] = left[i];
            out[2 * i + 1] = right[i];
        }
    } else if (channels > 0) {
        frames = qint64(list->mBuffers[0].mDataByteSize / (sizeof(float) * size_t(channels)));
        pcm.resize(qsizetype(frames * 2 * sizeof(float)));
        auto *out = reinterpret_cast<float *>(pcm.data());
        const auto *in = static_cast<const float *>(list->mBuffers[0].mData);
        for (qint64 i = 0; i < frames; ++i) {
            out[2 * i] = in[i * channels];
            out[2 * i + 1] = in[i * channels + (channels > 1 ? 1 : 0)];
        }
    }
    if (block)
        CFRelease(block);
    if (frames <= 0)
        return;

    const qint64 endNs = sampleTimeNs(sampleBuffer) + frames * 1'000'000'000LL / qint64(asbd->mSampleRate);

    SharedPtr shared = _shared;
    std::lock_guard<std::mutex> lock(shared->mutex);
    if (!shared->owner || !shared->active)
        return;
    if (!shared->resamplerReady) {
        shared->resamplerReady = shared->resampler.configure(
            int(asbd->mSampleRate), 2, QAudioFormat::Float, kOutputAudioRate, 2, QAudioFormat::Float);
        if (!shared->resamplerReady)
            return;
    }
    const QByteArray converted = shared->resampler.convert(pcm);
    if (converted.isEmpty())
        return;
    SckBackend *owner = shared->owner;
    QMetaObject::invokeMethod(owner, [owner, converted, endNs] {
        emit owner->audioReady(converted, endNs);
    }, Qt::QueuedConnection);
}

@end

namespace {

API_AVAILABLE(macos(12.3))
void beginCapture(SharedPtr shared, QString targetId, int fps, bool audio, std::function<void(StartResult)> done)
{
    [SCShareableContent getShareableContentExcludingDesktopWindows:YES
                                               onScreenWindowsOnly:YES
                                                 completionHandler:^(SCShareableContent *content, NSError *error) {
        StartResult result;
        if (!content) {
            result.error = SckBackend::tr("Could not read the list of displays and windows. Check the Screen "
                                          "Recording permission. %1").arg(toQString(error.localizedDescription));
            done(result);
            return;
        }

        SCContentFilter *filter = nil;
        SCStreamConfiguration *config = [[SCStreamConfiguration alloc] init];
        size_t width = 0;
        size_t height = 0;

        if (targetId.startsWith(QLatin1String("display:"))) {
            const CGDirectDisplayID id = CGDirectDisplayID(targetId.mid(8).toUInt());
            SCDisplay *display = nil;
            for (SCDisplay *d in content.displays) {
                if (d.displayID == id)
                    display = d;
            }
            if (!display) {
                result.error = SckBackend::tr("The selected display is no longer connected.");
                done(result);
                return;
            }
            SCRunningApplication *me = nil;
            for (SCRunningApplication *app in content.applications) {
                if (app.processID == getpid())
                    me = app;
            }
            filter = [[SCContentFilter alloc] initWithDisplay:display
                                        excludingApplications:me ? @[me] : @[]
                                             exceptingWindows:@[]];
            CGSize pixels = CGSizeZero;
            displayScale(id, &pixels);
            width = size_t(pixels.width);
            height = size_t(pixels.height);
            result.displayId = id;
        } else if (targetId.startsWith(QLatin1String("window:"))) {
            const CGWindowID id = CGWindowID(targetId.mid(7).toUInt());
            SCWindow *window = nil;
            for (SCWindow *w in content.windows) {
                if (w.windowID == id)
                    window = w;
            }
            if (!window) {
                result.error = SckBackend::tr("The selected window is no longer open.");
                done(result);
                return;
            }
            filter = [[SCContentFilter alloc] initWithDesktopIndependentWindow:window];
            const double scale = scaleAtPoint(CGPointMake(CGRectGetMidX(window.frame), CGRectGetMidY(window.frame)));
            width = size_t(window.frame.size.width * scale);
            height = size_t(window.frame.size.height * scale);
            result.windowId = id;
        } else {
            result.error = SckBackend::tr("Choose a display or window to record.");
            done(result);
            return;
        }

        config.width = width;
        config.height = height;
        config.minimumFrameInterval = CMTimeMake(1, std::max(1, fps));
        config.pixelFormat = kCVPixelFormatType_32BGRA;
        config.showsCursor = NO;
        config.queueDepth = 6;
        if (@available(macOS 13.0, *)) {
            config.capturesAudio = audio;
            config.sampleRate = kCaptureAudioRate;
            config.channelCount = 2;
            config.excludesCurrentProcessAudio = YES;
        }
        result.framePx = QSize(int(width), int(height));

        dispatch_queue_t queue = dispatch_queue_create("com.cutwire.prism.sck", DISPATCH_QUEUE_SERIAL);
        PrismSckOutput *output = [[PrismSckOutput alloc] initWithShared:shared];
        SCStream *stream = [[SCStream alloc] initWithFilter:filter configuration:config delegate:output];
        NSError *addError = nil;
        BOOL added = [stream addStreamOutput:output type:SCStreamOutputTypeScreen sampleHandlerQueue:queue error:&addError];
        if (added && audio) {
            if (@available(macOS 13.0, *))
                added = [stream addStreamOutput:output type:SCStreamOutputTypeAudio sampleHandlerQueue:queue error:&addError];
        }
        if (!added) {
            result.error = SckBackend::tr("Could not set up screen capture: %1").arg(toQString(addError.localizedDescription));
            done(result);
            return;
        }

        {
            std::lock_guard<std::mutex> lock(shared->mutex);
            if (!shared->owner)
                return;
            shared->stream = stream;
            shared->output = output;
            shared->queue = queue;
            shared->active = true;
        }

        [stream startCaptureWithCompletionHandler:^(NSError *startError) {
            StartResult finished = result;
            if (startError) {
                finished.error = SckBackend::tr("Could not start screen capture: %1. If Screen Recording was "
                                              "just allowed, quit and reopen Prism.")
                                   .arg(toQString(startError.localizedDescription));
            } else {
                finished.ok = true;
            }
            done(finished);
        }];
    }];
}

}

struct SckBackend::Impl {
    SharedPtr shared;
    QVector<CaptureTargetInfo> targets;
    bool audio = false;
    quint32 displayId = 0;
    quint32 windowId = 0;
    QSize framePx;
    QRectF windowRect;
    QElapsedTimer windowClock;

    QTimer *cursorTimer = nullptr;
    qint64 lastShapeNs = 0;
    size_t lastShapeHash = 0;
    bool haveLast = false;
    bool lastVisible = false;
    int lastPx = -1;
    int lastPy = -1;
};

SckBackend::SckBackend(QObject *parent)
    : ScreenCaptureBackend(parent)
    , m(std::make_unique<Impl>())
{
    m->cursorTimer = new QTimer(this);
    m->cursorTimer->setTimerType(Qt::PreciseTimer);
    m->cursorTimer->setInterval(kCursorIntervalMs);
    connect(m->cursorTimer, &QTimer::timeout, this, [this] {
        @autoreleasepool {
            const CaptureGeometry geometry = this->geometry();
            const NSPoint cocoa = [NSEvent mouseLocation];
            const double primaryHeight = [NSScreen screens].firstObject.frame.size.height;
            const QPointF point = CaptureCoords::cocoaToTopLeft(QPointF(cocoa.x, cocoa.y), primaryHeight);
            const FramePoint fp = CaptureCoords::screenToFrame(point, geometry);
            const bool visible = geometry.isValid() && geometry.screenRect.contains(point);

            CursorSample sample;
            sample.ptsNs = prism::MonoClock::nowNs();
            sample.visible = visible;
            sample.px = fp.px;
            sample.py = fp.py;
            sample.x = fp.x;
            sample.y = fp.y;

            if (sample.ptsNs - m->lastShapeNs >= kShapeIntervalNs) {
                m->lastShapeNs = sample.ptsNs;
                NSCursor *cursor = [NSCursor currentSystemCursor];
                if (!cursor)
                    cursor = [NSCursor currentCursor];
                int hotX = 0;
                int hotY = 0;
                const QImage shape = cursor ? cursorImage(cursor, hotX, hotY) : QImage();
                if (!shape.isNull()) {
                    const size_t hash = qHashBits(shape.constBits(), size_t(shape.sizeInBytes()),
                                                  size_t(hotX * 4099 + hotY));
                    if (hash != m->lastShapeHash) {
                        m->lastShapeHash = hash;
                        sample.shape = shape;
                        sample.hotX = hotX;
                        sample.hotY = hotY;
                    }
                }
            }

            const bool changed = !m->haveLast || visible != m->lastVisible || fp.px != m->lastPx
                || fp.py != m->lastPy || !sample.shape.isNull();
            if (!changed)
                return;
            m->haveLast = true;
            m->lastVisible = visible;
            m->lastPx = fp.px;
            m->lastPy = fp.py;
            emit cursorMeta(sample);
        }
    });
}

SckBackend::~SckBackend()
{
    stop();
}

ScreenCaptureBackend::Probe SckBackend::probe()
{
    if (@available(macOS 12.3, *)) {
        if (!CGPreflightScreenCaptureAccess()) {
            return {false,
                    tr("Prism needs the Screen Recording permission. Allow it in System Settings > Privacy & "
                       "Security > Screen & System Audio Recording, then quit and reopen Prism."),
                    true};
        }
        Probe result{true, {}, true};
        if (!providesSystemAudio())
            result.hint = tr("System audio needs macOS 13 or newer.");
        return result;
    }
    return {false, tr("Screen recording needs macOS 12.3 or newer."), false};
}

bool SckBackend::providesSystemAudio() const
{
    if (@available(macOS 13.0, *))
        return true;
    return false;
}

void SckBackend::setSystemAudioEnabled(bool enabled)
{
    m->audio = enabled;
}

void SckBackend::refreshTargets()
{
    if (@available(macOS 12.3, *)) {
        QPointer<SckBackend> self(this);
        [SCShareableContent getShareableContentExcludingDesktopWindows:YES
                                                   onScreenWindowsOnly:YES
                                                     completionHandler:^(SCShareableContent *content, NSError *) {
            const QVector<CaptureTargetInfo> list = content ? targetsOf(content) : QVector<CaptureTargetInfo>();
            QMetaObject::invokeMethod(qApp, [self, list] {
                if (!self)
                    return;
                self->m->targets = list;
                emit self->targetsChanged();
            }, Qt::QueuedConnection);
        }];
        return;
    }
    emit targetsChanged();
}

QVector<CaptureTargetInfo> SckBackend::targets() const
{
    return m->targets;
}

CaptureGeometry SckBackend::geometry() const
{
    if (!m->displayId && !m->windowId)
        return {};
    CaptureGeometry g;
    g.framePx = m->framePx;
    if (m->displayId) {
        const CGRect bounds = CGDisplayBounds(m->displayId);
        g.screenRect = QRectF(bounds.origin.x, bounds.origin.y, bounds.size.width, bounds.size.height);
        return g;
    }
    if (!m->windowClock.isValid() || m->windowClock.elapsed() > 50) {
        m->windowClock.start();
        if (CFArrayRef list = CGWindowListCopyWindowInfo(kCGWindowListOptionIncludingWindow, m->windowId)) {
            if (CFArrayGetCount(list) > 0) {
                auto info = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(list, 0));
                CGRect bounds;
                if (CGRectMakeWithDictionaryRepresentation(
                        static_cast<CFDictionaryRef>(CFDictionaryGetValue(info, kCGWindowBounds)), &bounds)) {
                    m->windowRect = QRectF(bounds.origin.x, bounds.origin.y, bounds.size.width, bounds.size.height);
                }
            }
            CFRelease(list);
        }
    }
    g.screenRect = m->windowRect;
    return g;
}

void SckBackend::start(const CaptureTarget &target)
{
    stop();
    setState(State::Starting);

    if (@available(macOS 12.3, *)) {
        m->shared = std::make_shared<Shared>();
        m->shared->owner = this;
        m->shared->onStopped = [this](const QString &message) {
            if (state() != State::Idle)
                fail(tr("Screen capture stopped: %1").arg(message));
        };
        SharedPtr shared = m->shared;
        beginCapture(shared, target.targetId, target.fps, m->audio, [this, shared](StartResult result) {
            post(shared, [this, result] {
                if (!result.ok) {
                    fail(result.error);
                    return;
                }
                m->displayId = result.displayId;
                m->windowId = result.windowId;
                m->framePx = result.framePx;
                m->windowClock.invalidate();
                m->haveLast = false;
                m->lastShapeHash = 0;
                m->lastShapeNs = 0;
                m->cursorTimer->start();
                setState(State::Running);
            });
        });
        return;
    }
    fail(tr("Screen recording needs macOS 12.3 or newer."));
}

void SckBackend::stop()
{
    m->cursorTimer->stop();
    m->displayId = 0;
    m->windowId = 0;
    if (m->shared) {
        id stream = nil;
        id output = nil;
        {
            std::lock_guard<std::mutex> lock(m->shared->mutex);
            m->shared->owner = nullptr;
            m->shared->active = false;
            stream = m->shared->stream;
            output = m->shared->output;
            m->shared->stream = nil;
            m->shared->output = nil;
        }
        m->shared.reset();
        if (@available(macOS 12.3, *)) {
            if (stream) {
                [static_cast<SCStream *>(stream) stopCaptureWithCompletionHandler:^(NSError *) {
                    (void)stream;
                    (void)output;
                }];
            }
        }
    }
    setState(State::Idle);
}

void SckBackend::fail(const QString &message)
{
    stop();
    emit error(message);
}
