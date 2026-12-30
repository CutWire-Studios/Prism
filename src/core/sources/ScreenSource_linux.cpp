#include "core/sources/ScreenSource.h"
#include "core/platform/ErrorReporter.h"
#include "core/platform/capture/PortalSession.h"
#include <QTransform>
#include <QDebug>

// Corrects a frame for the compositor's advertised image-orientation. The tag
// values match GStreamer's videoflip directions; some compositors (notably
// KWin) deliver screencast frames vertically flipped ("flip-rotate-180").
static QImage applyOrientation(QImage img, const QString &orientation) {
    if (orientation.isEmpty() || orientation == QLatin1String("rotate-0"))
        return img;
    if (orientation == QLatin1String("flip-rotate-180"))   // vertical flip
        return img.flipped(Qt::Vertical);
    if (orientation == QLatin1String("flip-rotate-0"))     // horizontal flip
        return img.flipped(Qt::Horizontal);
    if (orientation == QLatin1String("rotate-180"))
        return img.flipped(Qt::Horizontal | Qt::Vertical);

    QTransform t;
    if (orientation == QLatin1String("rotate-90"))
        return img.transformed(t.rotate(90));
    if (orientation == QLatin1String("rotate-270"))
        return img.transformed(t.rotate(270));
    if (orientation == QLatin1String("flip-rotate-90"))
        return img.flipped(Qt::Vertical).transformed(t.rotate(90));
    if (orientation == QLatin1String("flip-rotate-270"))
        return img.flipped(Qt::Vertical).transformed(t.rotate(270));
    return img;
}

ScreenSource::ScreenSource() {
    if (!gst_is_initialized())
        gst_init(nullptr, nullptr);
    m_portal = new PortalSession(this);
    connect(m_portal, &PortalSession::configured, this, &ScreenSource::onPortalConfigured);
    connect(m_portal, &PortalSession::streamReady, this, [this](int fd, quint32 nodeId) {
        buildGstPipeline(fd, nodeId);
    });
    connect(m_portal, &PortalSession::streamFailed, this, [this](const QString &) {
        m_state = State::Idle;
    });
}

ScreenSource::~ScreenSource() {
    stop();
}

bool ScreenSource::start(int screenIndex) {
    Q_UNUSED(screenIndex);
    return start(CaptureType::Monitor);
}

bool ScreenSource::start(CaptureType type) {
    if (m_state != State::Idle)
        stop();

    m_captureType = type;

    PortalSession::Options options;
    options.sourceTypes = static_cast<uint>(m_captureType);
    options.cursorMode  = PortalSession::CursorEmbedded;
    options.captureId   = m_captureId;
    // Re-selecting via the clip node's Edit button forces a fresh pick, so it
    // deliberately does not pass a restore token.
    options.forcePick   = m_pickOnly;
    options.pickOnly    = m_pickOnly;
    if (!m_portal->start(options))
        return false;

    m_state = State::Pending;
    return true;
}

void ScreenSource::stop() {
    if (m_pipeline) {
        gst_element_set_state(m_pipeline, GST_STATE_NULL);
        if (m_appsink) {
            gst_object_unref(m_appsink);
            m_appsink = nullptr;
        }
        gst_object_unref(m_pipeline);
        m_pipeline = nullptr;
    }

    m_portal->close();

    m_frame = {};
    m_dirty = false;
    m_state = State::Idle;
    m_name.clear();
    m_orientation.clear();
}

bool ScreenSource::isCapturing() const {
    return m_state == State::Capturing;
}

bool ScreenSource::isPending() const {
    return m_state == State::Pending;
}

bool ScreenSource::nextFrame() {
    if (!m_dirty) return false;
    m_dirty = false;
    return true;
}

void ScreenSource::onPortalConfigured(bool ok, const QString &restoreToken) {
    if (!ok) {
        m_state = State::Idle;
        emit captureConfigured(false, {});
        return;
    }
    emit captureConfigured(true, restoreToken);

    // Pick-only runs (clip node Edit) just needed the selection/token; tear the
    // portal session down instead of opening a capture pipeline.
    if (m_pickOnly) {
        m_state = State::Idle;
        stop();
    }
}

void ScreenSource::buildGstPipeline(int fd, uint32_t nodeId) {
    QString desc = QStringLiteral(
        "pipewiresrc fd=%1 path=%2 do-timestamp=true ! "
        "videoconvert ! video/x-raw,format=RGB ! "
        "appsink name=sink emit-signals=true sync=false max-buffers=2 drop=true"
    ).arg(fd).arg(nodeId);

    GError *err = nullptr;
    m_pipeline = gst_parse_launch(desc.toUtf8().constData(), &err);
    if (!m_pipeline || err) {
        qWarning() << "ScreenSource: pipeline parse error:" << (err ? err->message : "unknown");
        if (err) g_error_free(err);
        m_state = State::Idle;
        return;
    }

    m_appsink = gst_bin_get_by_name(GST_BIN(m_pipeline), "sink");
    g_signal_connect(m_appsink, "new-sample", G_CALLBACK(onNewSample), this);

    GstBus *bus = gst_element_get_bus(m_pipeline);
    gst_bus_add_watch(bus, onBusMessage, this);
    gst_object_unref(bus);

    gst_element_set_state(m_pipeline, GST_STATE_PLAYING);
    m_state = State::Capturing;
    m_name  = "Portal Screen";
}

GstFlowReturn ScreenSource::onNewSample(GstAppSink *sink, gpointer userData) {
    auto *self = static_cast<ScreenSource *>(userData);

    GstSample *sample = gst_app_sink_pull_sample(sink);
    if (!sample) return GST_FLOW_ERROR;

    GstBuffer *buffer = gst_sample_get_buffer(sample);
    GstCaps   *caps   = gst_sample_get_caps(sample);

    // Map through GstVideoFrame so we use the buffer's real row stride. PipeWire
    // pads each row to an alignment; assuming a tightly packed width*3 stride
    // shears the image for windows whose width isn't already aligned (monitors
    // usually are, which is why full-screen looked fine).
    GstVideoInfo info;
    if (gst_video_info_from_caps(&info, caps)) {
        GstVideoFrame vframe;
        if (gst_video_frame_map(&vframe, &info, buffer, GST_MAP_READ)) {
            const int w      = GST_VIDEO_FRAME_WIDTH(&vframe);
            const int h      = GST_VIDEO_FRAME_HEIGHT(&vframe);
            const int stride = GST_VIDEO_FRAME_PLANE_STRIDE(&vframe, 0);
            const auto *data = static_cast<const uchar *>(
                GST_VIDEO_FRAME_PLANE_DATA(&vframe, 0));

            if (w > 0 && h > 0 && data) {
                QImage img(data, w, h, stride, QImage::Format_RGB888);
                QImage copy = img.copy();  // detach from the mapped buffer
                gst_video_frame_unmap(&vframe);

                // Orientation is applied on the object's thread (where m_orientation
                // is also updated from bus tag messages) to avoid a data race.
                QMetaObject::invokeMethod(self, [self, frame = std::move(copy)]() mutable {
                    self->m_frame = applyOrientation(std::move(frame), self->m_orientation);
                    self->m_dirty = true;
                    ++self->m_gen;
                }, Qt::QueuedConnection);
            } else {
                gst_video_frame_unmap(&vframe);
            }
        }
    }

    gst_sample_unref(sample);
    return GST_FLOW_OK;
}

gboolean ScreenSource::onBusMessage(GstBus *bus, GstMessage *msg, gpointer userData) {
    Q_UNUSED(bus);
    auto *self = static_cast<ScreenSource *>(userData);

    switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_TAG: {
        GstTagList *tags = nullptr;
        gst_message_parse_tag(msg, &tags);
        if (tags) {
            gchar *orient = nullptr;
            if (gst_tag_list_get_string(tags, GST_TAG_IMAGE_ORIENTATION, &orient) && orient) {
                const QString o = QString::fromUtf8(orient);
                g_free(orient);
                qDebug() << "ScreenSource: image-orientation" << o;
                QMetaObject::invokeMethod(self, [self, o]() {
                    self->m_orientation = o;
                }, Qt::QueuedConnection);
            }
            gst_tag_list_unref(tags);
        }
        break;
    }
    case GST_MESSAGE_ERROR: {
        GError *err = nullptr;
        gchar *debug = nullptr;
        gst_message_parse_error(msg, &err, &debug);
        const QString detail = QStringLiteral("%1 (%2)")
            .arg(QString::fromUtf8(err ? err->message : "unknown"),
                 QString::fromUtf8(debug ? debug : ""));
        if (err) g_error_free(err);
        g_free(debug);
        QMetaObject::invokeMethod(self, [self, detail]() {
            self->handlePipelineError(detail);
        }, Qt::QueuedConnection);
        break;
    }
    case GST_MESSAGE_EOS:
        QMetaObject::invokeMethod(self, [self]() {
            self->handlePipelineError(ScreenSource::tr("Screen capture stream ended."));
        }, Qt::QueuedConnection);
        break;
    default:
        break;
    }
    return TRUE;
}

void ScreenSource::handlePipelineError(const QString &detail) {
    qWarning() << "ScreenSource: pipeline error:" << detail;
    if (m_state == State::Capturing || m_state == State::Pending) {
        ErrorReporter::report(
            tr("Screen capture failed.\n\n"
               "Try selecting the source again in the portal picker, "
               "or check that PipeWire and xdg-desktop-portal are running.\n\n"
               "Technical detail: %1").arg(detail));
    }
    stop();
}
