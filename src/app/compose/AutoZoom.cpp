#include "app/compose/AutoZoom.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr qint64 kMinPieceNs = 250'000'000;

struct Point {
    qint64 tNs;
    qint64 tEndNs;
    double x;
    double y;
    bool   click;
};

struct Cluster {
    QList<Point> points;
    double sumX = 0;
    double sumY = 0;
    qint64 lastNs = 0;
    int    clicks = 0;

    void add(const Point &p)
    {
        points.append(p);
        sumX += p.x;
        sumY += p.y;
        lastNs = std::max(lastNs, p.tEndNs);
        clicks += p.click ? 1 : 0;
    }
    double meanX() const { return sumX / points.size(); }
    double meanY() const { return sumY / points.size(); }
};

struct Box {
    double x0, y0, x1, y1;
};

Box boundsOf(const Cluster &c)
{
    Box b{1, 1, 0, 0};
    for (const Point &p : c.points) {
        b.x0 = std::min(b.x0, p.x);
        b.y0 = std::min(b.y0, p.y);
        b.x1 = std::max(b.x1, p.x);
        b.y1 = std::max(b.y1, p.y);
    }
    return b;
}

struct Candidate {
    qint64 startNs;
    qint64 endNs;
    Box box;
};

ZoomRegion regionFor(const Candidate &c, const AutoZoomParams &p)
{
    const double extent = std::max(c.box.x1 - c.box.x0, c.box.y1 - c.box.y0) + 2 * p.margin;
    const double scale = std::clamp(1.0 / extent, p.minScale, p.maxScale);
    const double half = 0.5 / scale;
    ZoomRegion r;
    r.startNs = c.startNs;
    r.endNs = c.endNs;
    r.cx = std::clamp((c.box.x0 + c.box.x1) / 2, half, 1 - half);
    r.cy = std::clamp((c.box.y0 + c.box.y1) / 2, half, 1 - half);
    r.scale = scale;
    return r;
}

QList<Point> dwellPoints(const CursorTrack &track, const AutoZoomParams &p)
{
    QList<Point> out;
    const auto &s = track.samples();
    qsizetype i = 0;
    while (i + 1 < s.size()) {
        qsizetype j = i;
        while (j + 1 < s.size()) {
            const double dt = double(s[j + 1].tNs - s[j].tNs) / 1e9;
            const double dist = std::hypot(s[j + 1].x - s[j].x, s[j + 1].y - s[j].y);
            if (dt > 0 ? dist / dt >= p.dwellSpeed : dist > 0)
                break;
            ++j;
        }
        if (j > i && s[j].tNs - s[i].tNs >= p.dwellMinNs)
            out.append({s[i].tNs, s[j].tNs, s[i].x, s[i].y, false});
        i = j > i ? j : i + 1;
    }
    return out;
}

}

QList<ZoomRegion> AutoZoom::generate(const CursorTrack &track, const AutoZoomParams &params,
                                     const QList<ZoomRegion> &existing)
{
    QList<ZoomRegion> kept;
    for (const ZoomRegion &r : existing) {
        if (r.locked || r.edited)
            kept.append(r);
    }

    QList<Point> points = dwellPoints(track, params);
    for (const CursorEvent &e : track.events()) {
        if (e.kind == CursorEvent::Down)
            points.append({e.tNs, e.tNs, e.x, e.y, true});
    }
    std::stable_sort(points.begin(), points.end(),
                     [](const Point &a, const Point &b) { return a.tNs < b.tNs; });

    const double radius = params.clusterRadius * std::sqrt(2.0);
    QList<Cluster> clusters;
    for (const Point &pt : points) {
        if (!clusters.isEmpty()) {
            Cluster &c = clusters.last();
            if (pt.tNs - c.lastNs <= params.clusterGapNs
                && std::hypot(pt.x - c.meanX(), pt.y - c.meanY()) <= radius) {
                c.add(pt);
                continue;
            }
        }
        clusters.emplaceBack();
        clusters.last().add(pt);
    }

    QList<Candidate> candidates;
    for (const Cluster &c : clusters) {
        const bool seeded = c.clicks >= params.minClicks || (params.includeHovers && c.clicks == 0);
        if (!seeded)
            continue;
        candidates.append({std::max<qint64>(0, c.points.first().tNs - params.leadNs),
                           c.lastNs + params.holdNs, boundsOf(c)});
    }

    QList<Candidate> merged;
    for (const Candidate &c : candidates) {
        if (!merged.isEmpty()) {
            Candidate &m = merged.last();
            const double dist = std::hypot((c.box.x0 + c.box.x1 - m.box.x0 - m.box.x1) / 2,
                                           (c.box.y0 + c.box.y1 - m.box.y0 - m.box.y1) / 2);
            if (c.startNs - m.endNs <= params.mergeGapNs && dist <= params.clusterRadius * std::sqrt(2.0)) {
                m.endNs = std::max(m.endNs, c.endNs);
                m.box = {std::min(m.box.x0, c.box.x0), std::min(m.box.y0, c.box.y0),
                         std::max(m.box.x1, c.box.x1), std::max(m.box.y1, c.box.y1)};
                continue;
            }
        }
        merged.append(c);
    }

    for (qsizetype i = 0; i + 1 < merged.size(); ++i) {
        if (merged[i].endNs > merged[i + 1].startNs) {
            const qint64 mid = (merged[i].endNs + merged[i + 1].startNs) / 2;
            merged[i].endNs = mid;
            merged[i + 1].startNs = mid;
        }
    }

    QList<ZoomRegion> out = kept;
    for (const Candidate &c : merged) {
        QList<std::pair<qint64, qint64>> pieces{{c.startNs, c.endNs}};
        for (const ZoomRegion &k : kept) {
            QList<std::pair<qint64, qint64>> next;
            for (const auto &[s, e] : pieces) {
                if (k.endNs <= s || k.startNs >= e) {
                    next.append({s, e});
                    continue;
                }
                if (k.startNs > s)
                    next.append({s, k.startNs});
                if (k.endNs < e)
                    next.append({k.endNs, e});
            }
            pieces = next;
        }
        const ZoomRegion base = regionFor(c, params);
        for (const auto &[s, e] : pieces) {
            if (e - s < kMinPieceNs)
                continue;
            ZoomRegion r = base;
            r.startNs = s;
            r.endNs = e;
            out.append(r);
        }
    }

    std::stable_sort(out.begin(), out.end(), [](const ZoomRegion &a, const ZoomRegion &b) {
        return a.startNs != b.startNs ? a.startNs < b.startNs : a.endNs < b.endNs;
    });
    return out;
}
