#pragma once

#include <QList>
#include <QVariantList>

struct TimeSegment {
    qint64 srcStartNs = 0;
    qint64 srcEndNs = 0;
    double speed = 1.0;

    bool operator==(const TimeSegment &) const = default;
};

/// A piecewise map between output time and take time. Output time is the segments laid end to
/// end, each lasting its source length divided by its speed; take time between segments is cut.
class TimeMap {
public:
    TimeMap() = default;
    /// Sorts by start, drops empty or non-positive-speed segments and trims overlaps.
    explicit TimeMap(QList<TimeSegment> segments);

    static TimeMap wholeTake(qint64 startNs, qint64 endNs);

    const QList<TimeSegment> &segments() const { return m_segments; }
    bool isEmpty() const { return m_segments.isEmpty(); }
    qint64 outputDurationNs() const { return m_duration; }
    qint64 outputStartOf(int segment) const { return m_outStart.at(segment); }

    /// Clamped to [0, duration].
    qint64 outputToSource(qint64 outNs) const;
    double speedAt(qint64 outNs) const;
    /// A time in a cut maps to the start of the next segment (the end when there is none).
    qint64 sourceToOutput(qint64 srcNs) const;
    bool containsSource(qint64 srcNs) const;

    QVariantList toVariant() const;
    static QList<TimeSegment> fromVariant(const QVariantList &list);

private:
    int segmentAtOutput(qint64 outNs) const;

    QList<TimeSegment> m_segments;
    QList<qint64> m_outStart;
    qint64 m_duration = 0;
};
