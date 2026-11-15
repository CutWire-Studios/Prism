#pragma once

#include <QColor>
#include <QList>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QVariantMap>

struct PipKey {
    qint64 tNs = 0;     // take time
    QRectF rect;        // normalized to the canvas
};

struct PipStyle {
    QRectF  rect{0.7, 0.7, 0.25, 0.25};     // normalized to the canvas
    QString shape = QStringLiteral("rounded");  // rect, rounded or circle
    double  cornerRadius = 16;              // pixels at 1080 output height
    double  sizeScale = 1.0;
    QString snap = QStringLiteral("none");  // none, tl, tr, bl or br
    double  margin = 0.03;                  // of the shorter canvas side
    bool    mirror = false;
    QColor  borderColor = Qt::white;
    double  borderWidth = 0;
    double  shadowSize = 20;
    bool    reactToZoom = false;
    QList<PipKey> keyframes;
};

namespace PipPlacement {

PipStyle fromParams(const QVariantMap &params);

/// The picture's rectangle in canvas pixels at take time `srcNs`: the keyframed (or fixed) rect,
/// scaled about its centre, snapped to a corner, shrunk while the camera is zoomed, and sized to
/// the source aspect (a circle takes the square inside the rect). `zoom` is the camera scale.
QRectF rectAt(const PipStyle &style, qint64 srcNs, double zoom, double sourceAspect, QSizeF canvas);

}
