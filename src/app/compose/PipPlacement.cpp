#include "app/compose/PipPlacement.h"

#include <algorithm>
#include <cmath>

namespace {

QRectF keyed(const PipStyle &style, qint64 t)
{
    const QList<PipKey> &k = style.keyframes;
    if (k.isEmpty())
        return style.rect;
    if (t <= k.first().tNs)
        return k.first().rect;
    if (t >= k.last().tNs)
        return k.last().rect;
    int i = 1;
    while (k.at(i).tNs < t)
        ++i;
    const PipKey &a = k.at(i - 1);
    const PipKey &b = k.at(i);
    const double f = double(t - a.tNs) / double(std::max<qint64>(1, b.tNs - a.tNs));
    const auto mix = [f](double x, double y) { return x + (y - x) * f; };
    return QRectF(mix(a.rect.x(), b.rect.x()), mix(a.rect.y(), b.rect.y()),
                  mix(a.rect.width(), b.rect.width()), mix(a.rect.height(), b.rect.height()));
}

}

namespace PipPlacement {

PipStyle fromParams(const QVariantMap &p)
{
    PipStyle s;
    const auto num = [&p](const char *key, double def) { return p.value(QLatin1String(key), def).toDouble(); };
    s.rect = QRectF(num("x", s.rect.x()), num("y", s.rect.y()), num("w", s.rect.width()), num("h", s.rect.height()));
    s.shape = p.value(QStringLiteral("shape"), s.shape).toString();
    s.cornerRadius = num("cornerRadius", s.cornerRadius);
    s.sizeScale = num("sizeScale", s.sizeScale);
    s.snap = p.value(QStringLiteral("snap"), s.snap).toString();
    s.margin = num("margin", s.margin);
    s.mirror = p.value(QStringLiteral("mirror"), s.mirror).toBool();
    const QColor border(p.value(QStringLiteral("borderColor")).toString());
    if (border.isValid())
        s.borderColor = border;
    s.borderWidth = num("borderWidth", s.borderWidth);
    s.shadowSize = num("shadowSize", s.shadowSize);
    s.reactToZoom = p.value(QStringLiteral("reactToZoom"), s.reactToZoom).toBool();
    for (const QVariant &v : p.value(QStringLiteral("keyframes")).toList()) {
        const QVariantMap m = v.toMap();
        const QVariantMap r = m.value(QStringLiteral("rect")).toMap();
        PipKey k;
        k.tNs = m.value(QStringLiteral("tNs")).toLongLong();
        k.rect = QRectF(r.value(QStringLiteral("x")).toDouble(), r.value(QStringLiteral("y")).toDouble(),
                        r.value(QStringLiteral("w")).toDouble(), r.value(QStringLiteral("h")).toDouble());
        s.keyframes << k;
    }
    std::stable_sort(s.keyframes.begin(), s.keyframes.end(),
                     [](const PipKey &a, const PipKey &b) { return a.tNs < b.tNs; });
    return s;
}

QRectF rectAt(const PipStyle &style, qint64 srcNs, double zoom, double sourceAspect, QSizeF canvas)
{
    const QRectF n = keyed(style, srcNs);
    QRectF box(n.x() * canvas.width(), n.y() * canvas.height(), n.width() * canvas.width(),
               n.height() * canvas.height());
    double scale = std::max(0.05, style.sizeScale);
    if (style.reactToZoom)
        scale *= 1.0 - 0.3 * std::clamp((zoom - 1.0) / 2.0, 0.0, 1.0);
    const QPointF centre = box.center();
    box = QRectF(centre.x() - box.width() * scale / 2, centre.y() - box.height() * scale / 2,
                 box.width() * scale, box.height() * scale);

    double w = box.width();
    double h = box.height();
    if (style.shape == QLatin1String("circle")) {
        w = h = std::min(w, h);
    } else if (sourceAspect > 0) {
        w = std::min(box.width(), box.height() * sourceAspect);
        h = w / sourceAspect;
    }
    QPointF c = box.center();
    if (style.snap != QLatin1String("none")) {
        const double m = style.margin * std::min(canvas.width(), canvas.height());
        c.setX(style.snap.endsWith(QLatin1Char('l')) ? m + w / 2 : canvas.width() - m - w / 2);
        c.setY(style.snap.startsWith(QLatin1Char('t')) ? m + h / 2 : canvas.height() - m - h / 2);
    }
    return QRectF(c.x() - w / 2, c.y() - h / 2, w, h);
}

}
