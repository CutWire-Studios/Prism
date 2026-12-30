#include "core/platform/capture/PipeWireStream.h"

#include "core/time/MonoClock.h"

#include <QMetaObject>
#include <QTransform>

#include <unistd.h>

#include <pipewire/pipewire.h>
#include <spa/buffer/meta.h>
#include <spa/param/video/format-utils.h>
#include <spa/param/video/type-info.h>
#include <spa/pod/builder.h>

#include <atomic>
#include <functional>
#include <vector>

namespace {

constexpr int kMaxPendingFrames = 3;

constexpr uint32_t cursorMetaSize(uint32_t w, uint32_t h)
{
    return uint32_t(sizeof(spa_meta_cursor) + sizeof(spa_meta_bitmap) + w * h * 4);
}

// The transform says what was applied to the buffer, so the inverse is applied here. KWin sends
// its vertically flipped frames as Flipped180. The 90 and 270 cases follow the header's
// description and are not checked against a compositor that produces them.
QImage undoTransform(QImage image, uint32_t transform)
{
    switch (transform) {
    case SPA_META_TRANSFORMATION_90:
        return image.transformed(QTransform().rotate(90));
    case SPA_META_TRANSFORMATION_180:
        return image.flipped(Qt::Horizontal | Qt::Vertical);
    case SPA_META_TRANSFORMATION_270:
        return image.transformed(QTransform().rotate(270));
    case SPA_META_TRANSFORMATION_Flipped:
        return image.flipped(Qt::Horizontal);
    case SPA_META_TRANSFORMATION_Flipped90:
        return image.transformed(QTransform().rotate(90)).flipped(Qt::Horizontal);
    case SPA_META_TRANSFORMATION_Flipped180:
        return image.flipped(Qt::Vertical);
    case SPA_META_TRANSFORMATION_Flipped270:
        return image.transformed(QTransform().rotate(270)).flipped(Qt::Horizontal);
    default:
        return image;
    }
}

bool frameFormat(uint32_t spaFormat, QImage::Format *out)
{
    switch (spaFormat) {
    case SPA_VIDEO_FORMAT_BGRx:
    case SPA_VIDEO_FORMAT_BGRA:
        *out = QImage::Format_RGB32;
        return true;
    case SPA_VIDEO_FORMAT_RGBx:
    case SPA_VIDEO_FORMAT_RGBA:
        *out = QImage::Format_RGBX8888;
        return true;
    default:
        return false;
    }
}

bool cursorFormat(uint32_t spaFormat, QImage::Format *out)
{
    switch (spaFormat) {
    case SPA_VIDEO_FORMAT_BGRA:
        *out = QImage::Format_ARGB32;
        return true;
    case SPA_VIDEO_FORMAT_RGBA:
        *out = QImage::Format_RGBA8888;
        return true;
    default:
        return false;
    }
}

}

struct PipeWireStream::Pw {
    PipeWireStream *owner = nullptr;
    quint64 generation = 0;
    quint32 nodeId = 0;

    pw_thread_loop *loop = nullptr;
    pw_context *context = nullptr;
    pw_core *core = nullptr;
    pw_stream *stream = nullptr;
    spa_hook coreListener{};
    spa_hook streamListener{};

    spa_video_info_raw format{};
    bool formatKnown = false;
    bool wasStreaming = false;
    uint32_t lastCursorId = 0;
    std::atomic<int> pending{0};

    static const pw_core_events coreEvents;
    static const pw_stream_events streamEvents;

    void post(std::function<void()> fn)
    {
        PipeWireStream *self = owner;
        const quint64 gen = generation;
        QMetaObject::invokeMethod(self, [self, gen, fn = std::move(fn)] {
            if (self->m_generation == gen)
                fn();
        }, Qt::QueuedConnection);
    }

    void fail(const QString &message)
    {
        PipeWireStream *self = owner;
        post([self, message] { emit self->failed(message); });
    }

    void onStateChanged(pw_stream_state state, const char *error)
    {
        PipeWireStream *self = owner;
        if (state == PW_STREAM_STATE_STREAMING) {
            wasStreaming = true;
            post([self] { emit self->streaming(); });
        } else if (state == PW_STREAM_STATE_ERROR) {
            fail(QString::fromUtf8(error ? error : "PipeWire stream error"));
        } else if (state == PW_STREAM_STATE_UNCONNECTED && wasStreaming) {
            fail(PipeWireStream::tr("Screen capture stream ended."));
        }
    }

    void onParamChanged(uint32_t id, const spa_pod *param)
    {
        if (!param || id != SPA_PARAM_Format)
            return;
        uint32_t mediaType = 0, mediaSubtype = 0;
        if (spa_format_parse(param, &mediaType, &mediaSubtype) < 0
            || mediaType != SPA_MEDIA_TYPE_video || mediaSubtype != SPA_MEDIA_SUBTYPE_raw)
            return;
        spa_format_video_raw_parse(param, &format);
        formatKnown = true;

        uint8_t storage[1024];
        spa_pod_builder b = SPA_POD_BUILDER_INIT(storage, sizeof(storage));
        const spa_pod *params[4];
        params[0] = static_cast<const spa_pod *>(spa_pod_builder_add_object(&b,
            SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers,
            SPA_PARAM_BUFFERS_buffers, SPA_POD_CHOICE_RANGE_Int(4, 2, 16),
            SPA_PARAM_BUFFERS_blocks, SPA_POD_Int(1),
            SPA_PARAM_BUFFERS_dataType,
            SPA_POD_CHOICE_FLAGS_Int((1 << SPA_DATA_MemPtr) | (1 << SPA_DATA_MemFd))));
        params[1] = static_cast<const spa_pod *>(spa_pod_builder_add_object(&b,
            SPA_TYPE_OBJECT_ParamMeta, SPA_PARAM_Meta,
            SPA_PARAM_META_type, SPA_POD_Id(SPA_META_Header),
            SPA_PARAM_META_size, SPA_POD_Int(sizeof(spa_meta_header))));
        params[2] = static_cast<const spa_pod *>(spa_pod_builder_add_object(&b,
            SPA_TYPE_OBJECT_ParamMeta, SPA_PARAM_Meta,
            SPA_PARAM_META_type, SPA_POD_Id(SPA_META_Cursor),
            SPA_PARAM_META_size, SPA_POD_CHOICE_RANGE_Int(int(cursorMetaSize(64, 64)),
                                                           int(cursorMetaSize(1, 1)),
                                                           int(cursorMetaSize(512, 512)))));
        params[3] = static_cast<const spa_pod *>(spa_pod_builder_add_object(&b,
            SPA_TYPE_OBJECT_ParamMeta, SPA_PARAM_Meta,
            SPA_PARAM_META_type, SPA_POD_Id(SPA_META_VideoTransform),
            SPA_PARAM_META_size, SPA_POD_Int(sizeof(spa_meta_videotransform))));
        pw_stream_update_params(stream, params, 4);
    }

    static qint64 presentationNs(spa_buffer *buf)
    {
        const qint64 now = prism::MonoClock::nowNs();
        auto *header = static_cast<spa_meta_header *>(
            spa_buffer_find_meta_data(buf, SPA_META_Header, sizeof(spa_meta_header)));
        if (!header || header->pts <= 0)
            return now;
        constexpr qint64 kSanityNs = 10'000'000'000LL;
        const qint64 pts = header->pts;
        return (pts > now + kSanityNs || pts < now - kSanityNs) ? now : pts;
    }

    void handleCursor(spa_buffer *buf, qint64 ptsNs)
    {
        auto *cursor = static_cast<spa_meta_cursor *>(
            spa_buffer_find_meta_data(buf, SPA_META_Cursor, sizeof(spa_meta_cursor)));
        if (!cursor || !formatKnown)
            return;

        CursorSample sample;
        sample.ptsNs = ptsNs;
        sample.visible = spa_meta_cursor_is_valid(cursor);
        if (!sample.visible) {
            post([self = owner, sample] { emit self->cursorMeta(sample); });
            return;
        }

        sample.px = cursor->position.x;
        sample.py = cursor->position.y;
        const int w = int(format.size.width), h = int(format.size.height);
        sample.x = w > 0 ? double(sample.px) / w : 0;
        sample.y = h > 0 ? double(sample.py) / h : 0;
        sample.hotX = cursor->hotspot.x;
        sample.hotY = cursor->hotspot.y;

        if (cursor->id != lastCursorId && cursor->bitmap_offset >= sizeof(spa_meta_cursor)) {
            auto *bitmap = SPA_PTROFF(cursor, cursor->bitmap_offset, spa_meta_bitmap);
            QImage::Format fmt;
            if (spa_meta_bitmap_is_valid(bitmap) && bitmap->offset >= sizeof(spa_meta_bitmap)
                && bitmap->size.width > 0 && bitmap->size.height > 0
                && cursorFormat(bitmap->format, &fmt)) {
                const auto *pixels = SPA_PTROFF(bitmap, bitmap->offset, const uchar);
                sample.shape = QImage(pixels, int(bitmap->size.width), int(bitmap->size.height),
                                      bitmap->stride, fmt).copy();
                lastCursorId = cursor->id;
            }
        }
        post([self = owner, sample] { emit self->cursorMeta(sample); });
    }

    void handleFrame(spa_buffer *buf, qint64 ptsNs)
    {
        QImage::Format fmt;
        if (!formatKnown || !frameFormat(format.format, &fmt) || buf->n_datas < 1)
            return;
        const spa_data &data = buf->datas[0];
        if (!data.data || !data.chunk || data.chunk->size == 0
            || (data.chunk->flags & SPA_CHUNK_FLAG_CORRUPTED))
            return;
        auto *header = static_cast<spa_meta_header *>(
            spa_buffer_find_meta_data(buf, SPA_META_Header, sizeof(spa_meta_header)));
        if (header && (header->flags & SPA_META_HEADER_FLAG_CORRUPTED))
            return;

        const int w = int(format.size.width), h = int(format.size.height);
        const int stride = data.chunk->stride > 0 ? data.chunk->stride : w * 4;
        if (w <= 0 || h <= 0 || stride < w * 4
            || qint64(data.chunk->offset) + qint64(stride) * (h - 1) + qint64(w) * 4 > qint64(data.maxsize))
            return;

        if (pending.load() >= kMaxPendingFrames)
            return;

        // The row stride is the producer's, padded past w * 4; QImage honours it.
        QImage image = QImage(static_cast<const uchar *>(data.data) + data.chunk->offset,
                              w, h, stride, fmt).copy();

        auto *transform = static_cast<spa_meta_videotransform *>(
            spa_buffer_find_meta_data(buf, SPA_META_VideoTransform, sizeof(spa_meta_videotransform)));
        if (transform && transform->transform != SPA_META_TRANSFORMATION_None)
            image = undoTransform(std::move(image), transform->transform);

        pending.fetch_add(1);
        post([self = owner, this, image = std::move(image), ptsNs] {
            pending.fetch_sub(1);
            emit self->frameReady(image, ptsNs);
        });
    }

    void onProcess()
    {
        std::vector<pw_buffer *> buffers;
        while (pw_buffer *b = pw_stream_dequeue_buffer(stream))
            buffers.push_back(b);
        if (buffers.empty())
            return;

        for (pw_buffer *b : buffers)
            handleCursor(b->buffer, presentationNs(b->buffer));
        for (auto it = buffers.rbegin(); it != buffers.rend(); ++it) {
            spa_buffer *buf = (*it)->buffer;
            if (buf->n_datas > 0 && buf->datas[0].chunk && buf->datas[0].chunk->size > 0) {
                handleFrame(buf, presentationNs(buf));
                break;
            }
        }
        for (pw_buffer *b : buffers)
            pw_stream_queue_buffer(stream, b);
    }

    void onCoreError(uint32_t id, int res, const char *message)
    {
        if (id == PW_ID_CORE && res == -EPIPE)
            fail(PipeWireStream::tr("The PipeWire connection was lost."));
        else if (id == PW_ID_CORE)
            fail(QString::fromUtf8(message ? message : "PipeWire error"));
    }
};

const pw_core_events PipeWireStream::Pw::coreEvents = [] {
    pw_core_events e{};
    e.version = PW_VERSION_CORE_EVENTS;
    e.error = [](void *data, uint32_t id, int, int res, const char *message) {
        static_cast<Pw *>(data)->onCoreError(id, res, message);
    };
    return e;
}();

const pw_stream_events PipeWireStream::Pw::streamEvents = [] {
    pw_stream_events e{};
    e.version = PW_VERSION_STREAM_EVENTS;
    e.state_changed = [](void *data, pw_stream_state, pw_stream_state state, const char *error) {
        static_cast<Pw *>(data)->onStateChanged(state, error);
    };
    e.param_changed = [](void *data, uint32_t id, const spa_pod *param) {
        static_cast<Pw *>(data)->onParamChanged(id, param);
    };
    e.process = [](void *data) { static_cast<Pw *>(data)->onProcess(); };
    return e;
}();

PipeWireStream::PipeWireStream(QObject *parent)
    : QObject(parent)
{
}

PipeWireStream::~PipeWireStream()
{
    stop();
}

bool PipeWireStream::start(int fd, quint32 nodeId)
{
    stop();

    static const bool initialised = [] { pw_init(nullptr, nullptr); return true; }();
    Q_UNUSED(initialised);

    auto pw = std::make_unique<Pw>();
    pw->owner = this;
    pw->generation = ++m_generation;
    pw->nodeId = nodeId;

    pw->loop = pw_thread_loop_new("prism-screen-capture", nullptr);
    if (!pw->loop) {
        ::close(fd);
        emit failed(tr("Could not start the PipeWire loop."));
        return false;
    }
    pw->context = pw_context_new(pw_thread_loop_get_loop(pw->loop), nullptr, 0);
    if (!pw->context || pw_thread_loop_start(pw->loop) < 0) {
        ::close(fd);
        if (pw->context)
            pw_context_destroy(pw->context);
        pw_thread_loop_destroy(pw->loop);
        emit failed(tr("Could not start the PipeWire loop."));
        return false;
    }

    pw_thread_loop_lock(pw->loop);
    pw->core = pw_context_connect_fd(pw->context, fd, nullptr, 0);
    if (!pw->core) {
        pw_thread_loop_unlock(pw->loop);
        pw_thread_loop_stop(pw->loop);
        pw_context_destroy(pw->context);
        pw_thread_loop_destroy(pw->loop);
        emit failed(tr("Could not connect to the PipeWire screen capture stream."));
        return false;
    }
    pw_core_add_listener(pw->core, &pw->coreListener, &Pw::coreEvents, pw.get());

    pw->stream = pw_stream_new(pw->core, "prism-record",
                               pw_properties_new(PW_KEY_MEDIA_TYPE, "Video",
                                                 PW_KEY_MEDIA_CATEGORY, "Capture",
                                                 PW_KEY_MEDIA_ROLE, "Screen", nullptr));
    pw_stream_add_listener(pw->stream, &pw->streamListener, &Pw::streamEvents, pw.get());

    uint8_t storage[1024];
    spa_pod_builder b = SPA_POD_BUILDER_INIT(storage, sizeof(storage));
    const spa_rectangle defSize = SPA_RECTANGLE(1920, 1080);
    const spa_rectangle minSize = SPA_RECTANGLE(1, 1);
    const spa_rectangle maxSize = SPA_RECTANGLE(8192, 8192);
    const spa_fraction defRate = SPA_FRACTION(60, 1);
    const spa_fraction minRate = SPA_FRACTION(0, 1);
    const spa_fraction maxRate = SPA_FRACTION(1000, 1);
    const spa_pod *params[1];
    params[0] = static_cast<const spa_pod *>(spa_pod_builder_add_object(&b,
        SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat,
        SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_video),
        SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
        SPA_FORMAT_VIDEO_format,
        SPA_POD_CHOICE_ENUM_Id(5, SPA_VIDEO_FORMAT_BGRx, SPA_VIDEO_FORMAT_BGRx,
                               SPA_VIDEO_FORMAT_BGRA, SPA_VIDEO_FORMAT_RGBx, SPA_VIDEO_FORMAT_RGBA),
        SPA_FORMAT_VIDEO_size, SPA_POD_CHOICE_RANGE_Rectangle(&defSize, &minSize, &maxSize),
        SPA_FORMAT_VIDEO_framerate, SPA_POD_CHOICE_RANGE_Fraction(&defRate, &minRate, &maxRate)));

    const int res = pw_stream_connect(pw->stream, PW_DIRECTION_INPUT, nodeId,
                                      pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS),
                                      params, 1);
    pw_thread_loop_unlock(pw->loop);

    m_pw = std::move(pw);
    if (res < 0) {
        stop();
        emit failed(tr("Could not connect to the screen capture stream."));
        return false;
    }
    return true;
}

void PipeWireStream::stop()
{
    if (!m_pw)
        return;
    ++m_generation;

    Pw *pw = m_pw.get();
    pw_thread_loop_lock(pw->loop);
    spa_hook_remove(&pw->streamListener);
    spa_hook_remove(&pw->coreListener);
    pw_stream_destroy(pw->stream);
    pw_core_disconnect(pw->core);
    pw_thread_loop_unlock(pw->loop);
    pw_thread_loop_stop(pw->loop);
    pw_context_destroy(pw->context);
    pw_thread_loop_destroy(pw->loop);
    m_pw.reset();
}
