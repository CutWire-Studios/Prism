#include "app/compose/TimeMap.h"

#include <QVariantMap>

#include <algorithm>
#include <cmath>

namespace {

qint64 outLength(const TimeSegment &s)
{
    return qint64(std::llround(double(s.srcEndNs - s.srcStartNs) / s.speed));
}

}

TimeMap::TimeMap(QList<TimeSegment> segments)
{
    std::stable_sort(segments.begin(), segments.end(),
                     [](const TimeSegment &a, const TimeSegment &b) { return a.srcStartNs < b.srcStartNs; });
    qint64 cursor = std::numeric_limits<qint64>::min();
    for (TimeSegment s : segments) {
        if (s.speed <= 0.0)
            continue;
        s.srcStartNs = std::max(s.srcStartNs, cursor);
        if (s.srcEndNs <= s.srcStartNs)
            continue;
        cursor = s.srcEndNs;
        m_outStart.append(m_duration);
        m_duration += outLength(s);
        m_segments.append(s);
    }
}

TimeMap TimeMap::wholeTake(qint64 startNs, qint64 endNs)
{
    return TimeMap({{startNs, endNs, 1.0}});
}

int TimeMap::segmentAtOutput(qint64 outNs) const
{
    const auto it = std::upper_bound(m_outStart.begin(), m_outStart.end(), outNs);
    return std::max<qsizetype>(0, (it - m_outStart.begin()) - 1);
}

qint64 TimeMap::outputToSource(qint64 outNs) const
{
    if (m_segments.isEmpty())
        return 0;
    outNs = std::clamp<qint64>(outNs, 0, m_duration);
    const int i = segmentAtOutput(outNs);
    const TimeSegment &s = m_segments.at(i);
    const qint64 src = s.srcStartNs + qint64(std::llround(double(outNs - m_outStart.at(i)) * s.speed));
    return std::min(src, s.srcEndNs);
}

double TimeMap::speedAt(qint64 outNs) const
{
    if (m_segments.isEmpty())
        return 1.0;
    return m_segments.at(segmentAtOutput(std::clamp<qint64>(outNs, 0, m_duration))).speed;
}

qint64 TimeMap::sourceToOutput(qint64 srcNs) const
{
    for (int i = 0; i < m_segments.size(); ++i) {
        const TimeSegment &s = m_segments.at(i);
        if (srcNs < s.srcStartNs)
            return m_outStart.at(i);
        if (srcNs < s.srcEndNs)
            return m_outStart.at(i) + qint64(std::llround(double(srcNs - s.srcStartNs) / s.speed));
    }
    return m_duration;
}

bool TimeMap::containsSource(qint64 srcNs) const
{
    return std::any_of(m_segments.begin(), m_segments.end(),
                       [srcNs](const TimeSegment &s) { return srcNs >= s.srcStartNs && srcNs < s.srcEndNs; });
}

QVariantList TimeMap::toVariant() const
{
    QVariantList out;
    for (const TimeSegment &s : m_segments)
        out << QVariantMap{{QStringLiteral("srcStartNs"), s.srcStartNs},
                           {QStringLiteral("srcEndNs"), s.srcEndNs},
                           {QStringLiteral("speed"), s.speed}};
    return out;
}

QList<TimeSegment> TimeMap::fromVariant(const QVariantList &list)
{
    QList<TimeSegment> out;
    for (const QVariant &v : list) {
        const QVariantMap m = v.toMap();
        out.append({m.value(QStringLiteral("srcStartNs")).toLongLong(),
                    m.value(QStringLiteral("srcEndNs")).toLongLong(),
                    m.value(QStringLiteral("speed"), 1.0).toDouble()});
    }
    return out;
}
