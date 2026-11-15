#pragma once

#include <QImage>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

/// The raw capture the recorder is receiving, scaled to fit.
class RecordPreviewItem : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT

public:
    explicit RecordPreviewItem(QQuickItem *parent = nullptr);

    void paint(QPainter *painter) override;

private:
    QImage m_frame;
};
