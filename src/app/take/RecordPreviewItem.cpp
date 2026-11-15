#include "app/take/RecordPreviewItem.h"

#include "app/take/TakeRecorder.h"

#include <QPainter>
#include <QPainterPath>

RecordPreviewItem::RecordPreviewItem(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    TakeRecorder *recorder = TakeRecorder::instance();
    connect(recorder, &TakeRecorder::previewFrameChanged, this, [this](const QString &id) {
        if (id == m_streamId)
            refresh();
    });
    refresh();
}

void RecordPreviewItem::setStreamId(const QString &id)
{
    if (m_streamId == id)
        return;
    m_streamId = id;
    emit streamIdChanged();
    refresh();
}

void RecordPreviewItem::setShape(const QString &shape)
{
    if (m_shape == shape)
        return;
    m_shape = shape;
    emit shapeChanged();
    update();
}

double RecordPreviewItem::frameAspect() const
{
    return m_frame.isNull() ? 16.0 / 9.0 : double(m_frame.width()) / m_frame.height();
}

void RecordPreviewItem::refresh()
{
    const double before = frameAspect();
    m_frame = TakeRecorder::instance()->latestFrame(m_streamId);
    if (frameAspect() != before)
        emit frameAspectChanged();
    update();
}

void RecordPreviewItem::paint(QPainter *painter)
{
    if (m_frame.isNull())
        return;
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);

    if (m_shape.isEmpty()) {
        const QSizeF scaled = QSizeF(m_frame.size()).scaled(size(), Qt::KeepAspectRatio);
        const QRectF target(QPointF((width() - scaled.width()) / 2, (height() - scaled.height()) / 2), scaled);
        painter->drawImage(target, m_frame);
        return;
    }

    QRectF bounds(0, 0, width(), height());
    QPainterPath clip;
    if (m_shape == QLatin1String("circle")) {
        const double side = std::min(width(), height());
        bounds = QRectF((width() - side) / 2, (height() - side) / 2, side, side);
        clip.addEllipse(bounds);
    } else if (m_shape == QLatin1String("rounded")) {
        const double radius = std::min(width(), height()) * 0.12;
        clip.addRoundedRect(bounds, radius, radius);
    } else {
        clip.addRect(bounds);
    }

    const QSizeF cover = QSizeF(m_frame.size()).scaled(bounds.size(), Qt::KeepAspectRatioByExpanding);
    const QRectF target(bounds.center() - QPointF(cover.width() / 2, cover.height() / 2), cover);
    painter->setClipPath(clip);
    painter->drawImage(target, m_frame);
}
