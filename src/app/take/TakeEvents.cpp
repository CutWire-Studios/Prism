#include "app/take/TakeEvents.h"

QJsonObject CursorEvent::toJson() const
{
    QJsonObject o;
    o.insert(QStringLiteral("t"), tNs);
    o.insert(QStringLiteral("k"), int(kind));
    if (kind == Shape) {
        o.insert(QStringLiteral("h"), shapeHash);
        o.insert(QStringLiteral("hx"), hotX);
        o.insert(QStringLiteral("hy"), hotY);
        return o;
    }
    o.insert(QStringLiteral("x"), x);
    o.insert(QStringLiteral("y"), y);
    o.insert(QStringLiteral("px"), px);
    o.insert(QStringLiteral("py"), py);
    if (kind == Down || kind == Up)
        o.insert(QStringLiteral("b"), button);
    if (kind == Scroll)
        o.insert(QStringLiteral("d"), delta);
    return o;
}

CursorEvent CursorEvent::fromJson(const QJsonObject &o)
{
    CursorEvent e;
    e.tNs = qint64(o.value(QStringLiteral("t")).toDouble());
    e.kind = Kind(o.value(QStringLiteral("k")).toInt());
    e.x = o.value(QStringLiteral("x")).toDouble();
    e.y = o.value(QStringLiteral("y")).toDouble();
    e.px = o.value(QStringLiteral("px")).toInt();
    e.py = o.value(QStringLiteral("py")).toInt();
    e.button = o.value(QStringLiteral("b")).toInt();
    e.delta = o.value(QStringLiteral("d")).toInt();
    e.shapeHash = o.value(QStringLiteral("h")).toString();
    e.hotX = o.value(QStringLiteral("hx")).toInt();
    e.hotY = o.value(QStringLiteral("hy")).toInt();
    return e;
}

QJsonObject KeyEvent::toJson() const
{
    QJsonObject o;
    o.insert(QStringLiteral("t"), tNs);
    o.insert(QStringLiteral("d"), down ? 1 : 0);
    o.insert(QStringLiteral("k"), key);
    o.insert(QStringLiteral("m"), modifiers);
    if (!text.isEmpty())
        o.insert(QStringLiteral("s"), text);
    return o;
}

KeyEvent KeyEvent::fromJson(const QJsonObject &o)
{
    KeyEvent e;
    e.tNs = qint64(o.value(QStringLiteral("t")).toDouble());
    e.down = o.value(QStringLiteral("d")).toInt(1) != 0;
    e.key = o.value(QStringLiteral("k")).toInt();
    e.modifiers = o.value(QStringLiteral("m")).toInt();
    e.text = o.value(QStringLiteral("s")).toString();
    return e;
}
