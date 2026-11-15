#include "app/take/RecordPreviewItem.h"

#include "app/take/TakeRecorder.h"

#include <QPainter>

RecordPreviewItem::RecordPreviewItem(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(false);
    TakeRecorder *recorder = TakeRecorder::instance();
    connect(recorder, &TakeRecorder::previewFrameChanged, this, [this, recorder] {
        m_frame = recorder->latestFrame();
        update();
    });
    m_frame = recorder->latestFrame();
}

void RecordPreviewItem::paint(QPainter *painter)
{
    if (m_frame.isNull())
        return;
    const QSizeF scaled = QSizeF(m_frame.size()).scaled(size(), Qt::KeepAspectRatio);
    const QRectF target(QPointF((width() - scaled.width()) / 2, (height() - scaled.height()) / 2), scaled);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter->drawImage(target, m_frame);
}
