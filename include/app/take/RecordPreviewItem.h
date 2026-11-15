#pragma once

#include <QImage>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

/// A raw stream the recorder is receiving. The screen is scaled to fit; with a `shape` the frame
/// is cropped to fill it, as a PiP.
class RecordPreviewItem : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QString streamId READ streamId WRITE setStreamId NOTIFY streamIdChanged)
    /// "" (fit, no clip), "rect", "rounded" or "circle".
    Q_PROPERTY(QString shape READ shape WRITE setShape NOTIFY shapeChanged)
    Q_PROPERTY(double frameAspect READ frameAspect NOTIFY frameAspectChanged)

public:
    explicit RecordPreviewItem(QQuickItem *parent = nullptr);

    void paint(QPainter *painter) override;

    QString streamId() const { return m_streamId; }
    void setStreamId(const QString &id);
    QString shape() const { return m_shape; }
    void setShape(const QString &shape);
    /// Width over height of the latest frame, 16:9 until one arrives.
    double frameAspect() const;

signals:
    void streamIdChanged();
    void shapeChanged();
    void frameAspectChanged();

private:
    void refresh();

    QString m_streamId = QStringLiteral("screen");
    QString m_shape;
    QImage m_frame;
};
