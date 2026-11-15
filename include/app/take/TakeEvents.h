#pragma once

#include <QJsonObject>
#include <QString>

/// Event times are nanoseconds from the take's clock origin.
struct CursorEvent {
    enum Kind { Move = 0, Down = 1, Up = 2, Scroll = 3, Shape = 4 };

    qint64  tNs = 0;
    Kind    kind = Move;
    double  x = 0;          // normalized 0..1 over the captured rect
    double  y = 0;
    int     px = 0;         // device pixels within the captured rect
    int     py = 0;
    int     button = 0;     // Qt::MouseButton value for Down/Up
    int     delta = 0;      // scroll amount for Scroll
    QString shapeHash;      // Shape: file stem under cursor_shapes/
    int     hotX = 0;
    int     hotY = 0;

    QJsonObject toJson() const;
    static CursorEvent fromJson(const QJsonObject &o);
};

struct KeyEvent {
    qint64  tNs = 0;
    bool    down = true;
    int     key = 0;        // Qt::Key
    int     modifiers = 0;  // Qt::KeyboardModifiers
    QString text;

    QJsonObject toJson() const;
    static KeyEvent fromJson(const QJsonObject &o);
};
