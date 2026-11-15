#include "app/compose/AutoZoom.h"
#include "app/compose/SpringCamera.h"

#include <QtTest>

namespace {

constexpr qint64 kSec = 1'000'000'000;

qint64 sec(double s) { return qint64(s * 1e9); }

CursorEvent ev(double tS, CursorEvent::Kind kind, double x, double y)
{
    CursorEvent e;
    e.tNs = sec(tS);
    e.kind = kind;
    e.x = x;
    e.y = y;
    return e;
}

void click(QVector<CursorEvent> &events, double tS, double x, double y)
{
    events.append(ev(tS - 0.1, CursorEvent::Move, x, y));
    events.append(ev(tS, CursorEvent::Down, x, y));
    events.append(ev(tS + 0.05, CursorEvent::Up, x, y));
}

}

class TestAutoZoom : public QObject {
    Q_OBJECT

private slots:
    void singleClick() {
        QVector<CursorEvent> events;
        click(events, 3.0, 0.5, 0.5);
        const auto regions = AutoZoom::generate(CursorTrack(events), {});
        QCOMPARE(regions.size(), 1);
        QCOMPARE(regions[0].startNs, sec(2.65));
        QCOMPARE(regions[0].endNs, sec(4.2));
        QCOMPARE(regions[0].cx, 0.5);
        QCOMPARE(regions[0].cy, 0.5);
        QVERIFY(qFuzzyCompare(regions[0].scale, 2.0));
        QVERIFY(!regions[0].locked);
    }

    void singleClickInCornerStaysInBounds() {
        QVector<CursorEvent> events;
        click(events, 3.0, 0.02, 0.98);
        const auto r = AutoZoom::generate(CursorTrack(events), {}).value(0);
        QVERIFY(r.cx - 0.5 / r.scale >= -1e-12);
        QVERIFY(r.cy + 0.5 / r.scale <= 1 + 1e-12);
    }

    void burstClusters() {
        QVector<CursorEvent> events;
        click(events, 3.0, 0.4, 0.4);
        click(events, 3.4, 0.5, 0.45);
        click(events, 3.8, 0.6, 0.5);
        const auto regions = AutoZoom::generate(CursorTrack(events), {});
        QCOMPARE(regions.size(), 1);
        QCOMPARE(regions[0].startNs, sec(2.65));
        QCOMPARE(regions[0].endNs, sec(5.0));
        QVERIFY(qAbs(regions[0].cx - 0.5) < 1e-9);
        QVERIFY(qAbs(regions[0].cy - 0.45) < 1e-9);
        QVERIFY(qAbs(regions[0].scale - 1.0 / 0.7) < 1e-9);
    }

    void minClicksFilters() {
        QVector<CursorEvent> events;
        click(events, 3.0, 0.5, 0.5);
        AutoZoomParams p;
        p.minClicks = 2;
        QVERIFY(AutoZoom::generate(CursorTrack(events), p).isEmpty());
    }

    void distantClustersStaySeparate() {
        QVector<CursorEvent> events;
        click(events, 2.0, 0.2, 0.2);
        click(events, 10.0, 0.8, 0.8);
        const auto regions = AutoZoom::generate(CursorTrack(events), {});
        QCOMPARE(regions.size(), 2);
        QVERIFY(regions[0].endNs <= regions[1].startNs);
        QVERIFY(regions[0].cx < 0.5);
        QVERIFY(regions[1].cx > 0.5);
    }

    void nearbyRegionsMergeWithinGap() {
        QVector<CursorEvent> events;
        click(events, 3.0, 0.5, 0.5);
        events.append(ev(3.5, CursorEvent::Move, 0.7, 0.5));
        events.append(ev(4.6, CursorEvent::Move, 0.5, 0.5));
        click(events, 4.9, 0.5, 0.5);

        const auto merged = AutoZoom::generate(CursorTrack(events), {});
        QCOMPARE(merged.size(), 1);
        QCOMPARE(merged[0].startNs, sec(2.65));

        AutoZoomParams p;
        p.mergeGapNs = sec(0.1);
        QCOMPARE(AutoZoom::generate(CursorTrack(events), p).size(), 2);
    }

    void lockedRegionsSurviveRegenerate() {
        QVector<CursorEvent> events;
        click(events, 3.0, 0.5, 0.5);
        click(events, 10.0, 0.8, 0.8);
        const CursorTrack track(events);

        ZoomRegion locked;
        locked.startNs = sec(2.0);
        locked.endNs = sec(3.5);
        locked.cx = 0.3;
        locked.cy = 0.6;
        locked.scale = 2.5;
        locked.locked = true;
        ZoomRegion stale;
        stale.startNs = sec(20);
        stale.endNs = sec(21);
        ZoomRegion edited;
        edited.startNs = sec(30);
        edited.endNs = sec(31);
        edited.edited = true;

        const auto regions = AutoZoom::generate(track, {}, {locked, stale, edited});
        QCOMPARE(regions.size(), 4);
        QCOMPARE(regions[0].startNs, locked.startNs);
        QCOMPARE(regions[0].endNs, locked.endNs);
        QCOMPARE(regions[0].cx, 0.3);
        QCOMPARE(regions[0].scale, 2.5);
        QVERIFY(regions[0].locked);
        QCOMPARE(regions[1].startNs, locked.endNs);
        QCOMPARE(regions[1].endNs, sec(4.2));
        QVERIFY(!regions[1].locked);
        QVERIFY(regions[3].edited);
        for (const ZoomRegion &r : regions)
            QVERIFY(r.startNs != stale.startNs);
        for (qsizetype i = 0; i + 1 < regions.size(); ++i)
            QVERIFY(regions[i].endNs <= regions[i + 1].startNs);

        QCOMPARE(AutoZoom::generate(track, {}, regions), regions);
    }

    void dwellSeedsOnlyWithIncludeHovers() {
        QVector<CursorEvent> events;
        events.append(ev(1.0, CursorEvent::Move, 0.1, 0.1));
        events.append(ev(2.0, CursorEvent::Move, 0.3, 0.3));
        events.append(ev(4.5, CursorEvent::Move, 0.3, 0.3));
        events.append(ev(5.0, CursorEvent::Move, 0.9, 0.9));
        const CursorTrack track(events);

        QVERIFY(AutoZoom::generate(track, {}).isEmpty());

        AutoZoomParams p;
        p.includeHovers = true;
        const auto regions = AutoZoom::generate(track, p);
        QCOMPARE(regions.size(), 1);
        QCOMPARE(regions[0].startNs, sec(1.65));
        QCOMPARE(regions[0].endNs, sec(5.7));
        QVERIFY(qAbs(regions[0].cx - 0.3) < 1e-9);
        QVERIFY(qAbs(regions[0].cy - 0.3) < 1e-9);
    }

    void deterministic() {
        QVector<CursorEvent> events;
        click(events, 3.0, 0.4, 0.4);
        click(events, 8.0, 0.7, 0.2);
        const CursorTrack track(events);
        QCOMPARE(AutoZoom::generate(track, {}), AutoZoom::generate(track, {}));
    }

    void springIndependentOfSampling() {
        QVector<CursorEvent> events;
        click(events, 3.0, 0.7, 0.4);
        const CursorTrack track(events);
        const auto regions = AutoZoom::generate(track, {});

        auto frameNs = [](int k, int fps) { return qint64(std::llround(double(k) * 1e9 / fps)); };

        SpringCamera cam60(regions, track);
        SpringCamera cam30(regions, track);
        QList<CameraState> at60;
        for (int k = 0; k <= 60 * 8; ++k)
            at60.append(cam60.stateAt(frameNs(k, 60)));
        for (int j = 0; j <= 30 * 8; ++j) {
            const CameraState a = cam30.stateAt(frameNs(2 * j, 60));
            const CameraState &b = at60[2 * j];
            QCOMPARE(a.cx, b.cx);
            QCOMPARE(a.cy, b.cy);
            QCOMPARE(a.scale, b.scale);
        }

        SpringCamera fresh(regions, track);
        const qint64 t = frameNs(200, 60);
        const CameraState direct = fresh.stateAt(t);
        QCOMPARE(direct.cx, at60[200].cx);
        QCOMPARE(direct.scale, at60[200].scale);

        const CameraState back = cam60.stateAt(frameNs(50, 60));
        QCOMPARE(back.cx, at60[50].cx);
        QCOMPARE(back.scale, at60[50].scale);
        const CameraState forward = cam60.stateAt(t);
        QCOMPARE(forward.cx, at60[200].cx);
        QCOMPARE(forward.cy, at60[200].cy);
    }

    void springConverges() {
        ZoomRegion r;
        r.startNs = 1 * kSec;
        r.endNs = 20 * kSec;
        r.cx = 0.3;
        r.cy = 0.4;
        r.scale = 2.0;
        SpringCamera cam({r});

        const CameraState before = cam.stateAt(0);
        QCOMPARE(before.cx, 0.5);
        QCOMPARE(before.scale, 1.0);

        const CameraState mid = cam.stateAt(10 * kSec);
        QVERIFY(qAbs(mid.cx - 0.3) < 1e-3);
        QVERIFY(qAbs(mid.cy - 0.4) < 1e-3);
        QVERIFY(qAbs(mid.scale - 2.0) < 1e-3);

        const CameraState after = cam.stateAt(40 * kSec);
        QVERIFY(qAbs(after.cx - 0.5) < 1e-3);
        QVERIFY(qAbs(after.cy - 0.5) < 1e-3);
        QVERIFY(qAbs(after.scale - 1.0) < 1e-3);
    }

    void springScaleMovesInLogSpace() {
        ZoomRegion r;
        r.startNs = 0;
        r.endNs = 100 * kSec;
        r.scale = 4.0;
        SpringCamera cam({r});
        const CameraState s = cam.stateAt(sec(0.3));
        QVERIFY(s.scale > 1.0 && s.scale < 4.0);
    }

    void springViewStaysInBounds() {
        ZoomRegion r;
        r.startNs = sec(1);
        r.endNs = sec(10);
        r.cx = 0.02;
        r.cy = 0.98;
        r.scale = 3.0;
        QVector<CursorEvent> events;
        events.append(ev(0, CursorEvent::Move, 0.0, 1.0));
        events.append(ev(12, CursorEvent::Move, 1.0, 0.0));
        SpringCamera cam({r}, CursorTrack(events));
        for (int k = 0; k < 15 * 60; ++k) {
            const CameraState s = cam.stateAt(qint64(std::llround(double(k) * 1e9 / 60)));
            const double half = 0.5 / s.scale;
            QVERIFY(s.scale >= 1.0);
            QVERIFY(s.cx - half >= -1e-12);
            QVERIFY(s.cx + half <= 1 + 1e-12);
            QVERIFY(s.cy - half >= -1e-12);
            QVERIFY(s.cy + half <= 1 + 1e-12);
        }
    }

    void springSafeZoneFollow() {
        ZoomRegion r;
        r.startNs = 0;
        r.endNs = 100 * kSec;
        r.cx = 0.5;
        r.cy = 0.5;
        r.scale = 2.0;

        QVector<CursorEvent> inside;
        inside.append(ev(0, CursorEvent::Move, 0.55, 0.5));
        SpringCamera still({r}, CursorTrack(inside));
        QVERIFY(qAbs(still.stateAt(30 * kSec).cx - 0.5) < 1e-3);

        QVector<CursorEvent> outside;
        outside.append(ev(0, CursorEvent::Move, 0.8, 0.5));
        SpringCamera pushed({r}, CursorTrack(outside));
        QVERIFY(qAbs(pushed.stateAt(30 * kSec).cx - 0.65) < 1e-3);
    }
};

QTEST_APPLESS_MAIN(TestAutoZoom)
#include "test_autozoom.moc"
