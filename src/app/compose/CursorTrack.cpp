#include "app/compose/CursorTrack.h"

#include <algorithm>

CursorTrack::CursorTrack(QVector<CursorEvent> events)
    : m_events(std::move(events))
{
    int down = 0;
    for (const CursorEvent &e : m_events) {
        if (e.kind == CursorEvent::Shape) {
            m_shapes.append(e);
            continue;
        }
        m_samples.append({e.tNs, e.x, e.y});
        if (e.kind == CursorEvent::Down) {
            m_clicks.append(e);
            ++down;
            m_buttons.append({e.tNs, down});
        } else if (e.kind == CursorEvent::Up) {
            down = std::max(0, down - 1);
            m_buttons.append({e.tNs, down});
        }
    }
}

QPointF CursorTrack::positionAt(qint64 tNs) const
{
    if (m_samples.isEmpty())
        return {};
    if (tNs <= m_samples.first().tNs)
        return {m_samples.first().x, m_samples.first().y};
    if (tNs >= m_samples.last().tNs)
        return {m_samples.last().x, m_samples.last().y};
    const auto hi = std::upper_bound(m_samples.begin(), m_samples.end(), tNs,
                                     [](qint64 t, const Sample &s) { return t < s.tNs; });
    const Sample &b = *hi;
    const Sample &a = *(hi - 1);
    if (b.tNs == a.tNs)
        return {b.x, b.y};
    const double f = double(tNs - a.tNs) / double(b.tNs - a.tNs);
    return {a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f};
}

QVector<CursorEvent> CursorTrack::clicksBetween(qint64 t0, qint64 t1) const
{
    const auto lo = std::lower_bound(m_clicks.begin(), m_clicks.end(), t0,
                                     [](const CursorEvent &e, qint64 t) { return e.tNs < t; });
    const auto hi = std::lower_bound(m_clicks.begin(), m_clicks.end(), t1,
                                     [](const CursorEvent &e, qint64 t) { return e.tNs < t; });
    if (lo >= hi)
        return {};
    return QVector<CursorEvent>(lo, hi);
}

CursorTrack::Shape CursorTrack::shapeAt(qint64 tNs) const
{
    const auto hi = std::upper_bound(m_shapes.begin(), m_shapes.end(), tNs,
                                     [](qint64 t, const CursorEvent &e) { return t < e.tNs; });
    if (hi == m_shapes.begin())
        return {};
    return {(hi - 1)->shapeHash, (hi - 1)->hotX, (hi - 1)->hotY};
}

bool CursorTrack::buttonDownAt(qint64 tNs) const
{
    const auto hi = std::upper_bound(m_buttons.begin(), m_buttons.end(), tNs,
                                     [](qint64 t, const ButtonState &s) { return t < s.tNs; });
    return hi != m_buttons.begin() && (hi - 1)->down > 0;
}
