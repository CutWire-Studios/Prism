#pragma once

#include "app/take/TakeEvents.h"

#include <QPointF>
#include <QVector>

/// Random access over a take's cursor log. Positions are normalized 0..1 over the captured rect.
class CursorTrack {
public:
    struct Shape {
        QString hash;
        int hotX = 0;
        int hotY = 0;
    };

    CursorTrack() = default;
    /// `events` must be sorted by time.
    explicit CursorTrack(QVector<CursorEvent> events);

    bool isEmpty() const { return m_samples.isEmpty(); }
    qint64 startNs() const { return m_samples.isEmpty() ? 0 : m_samples.first().tNs; }
    qint64 endNs() const { return m_samples.isEmpty() ? 0 : m_samples.last().tNs; }
    const QVector<CursorEvent> &events() const { return m_events; }

    /// Linear between the surrounding samples; clamped to the first and last outside the range.
    QPointF positionAt(qint64 tNs) const;
    /// Button presses with t0 <= t < t1.
    QVector<CursorEvent> clicksBetween(qint64 t0, qint64 t1) const;
    /// The shape in effect at `tNs` (an empty hash before the first shape event).
    Shape shapeAt(qint64 tNs) const;
    bool buttonDownAt(qint64 tNs) const;

    /// Move, Down, Up and Scroll events, which all carry a position.
    struct Sample {
        qint64 tNs;
        double x;
        double y;
    };
    const QVector<Sample> &samples() const { return m_samples; }

private:
    struct ButtonState {
        qint64 tNs;
        int down;
    };

    QVector<CursorEvent> m_events;
    QVector<Sample> m_samples;
    QVector<CursorEvent> m_clicks;
    QVector<CursorEvent> m_shapes;
    QVector<ButtonState> m_buttons;
};
