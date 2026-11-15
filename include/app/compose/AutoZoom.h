#pragma once

#include "app/compose/CursorTrack.h"

#include <QList>

/// A camera target over [startNs, endNs): the view is centred on (cx, cy), normalized, at `scale`
/// times magnification (1 shows the whole screen).
struct ZoomRegion {
    qint64 startNs = 0;
    qint64 endNs = 0;
    double cx = 0.5;
    double cy = 0.5;
    double scale = 1.0;
    bool   locked = false;
    bool   edited = false;

    bool operator==(const ZoomRegion &) const = default;
};

struct AutoZoomParams {
    double clusterRadius = 0.22;        // of the normalized diagonal
    qint64 clusterGapNs = 1'600'000'000;
    qint64 leadNs = 350'000'000;        // region starts this long before its first event
    qint64 holdNs = 1'200'000'000;      // and ends this long after its last
    double minScale = 1.2;
    double maxScale = 3.0;
    double margin = 0.25;               // of the full width, kept around the cluster's bounding box
    qint64 mergeGapNs = 500'000'000;    // nearby regions closer than this in time become one
    bool   includeHovers = false;       // let dwell alone seed a region
    double dwellSpeed = 0.05;           // normalized units per second below which the cursor is still
    qint64 dwellMinNs = 800'000'000;
    int    minClicks = 1;
};

namespace AutoZoom {

/// Regions in `existing` that are locked or edited are kept as they are; everything else in
/// `existing` is replaced. Generated regions never overlap a kept one. Sorted by start time.
QList<ZoomRegion> generate(const CursorTrack &track, const AutoZoomParams &params,
                           const QList<ZoomRegion> &existing = {});

}
