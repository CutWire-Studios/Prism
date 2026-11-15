#include "app/compose/CursorTrack.h"

#include <QtTest>

namespace {

CursorEvent ev(qint64 tNs, CursorEvent::Kind kind, double x, double y)
{
    CursorEvent e;
    e.tNs = tNs;
    e.kind = kind;
    e.x = x;
    e.y = y;
    return e;
}

CursorEvent shape(qint64 tNs, const QString &hash, int hx, int hy)
{
    CursorEvent e;
    e.tNs = tNs;
    e.kind = CursorEvent::Shape;
    e.shapeHash = hash;
    e.hotX = hx;
    e.hotY = hy;
    return e;
}

}

class TestCursorTrack : public QObject {
    Q_OBJECT

private slots:
    void emptyTrack() {
        const CursorTrack track;
        QVERIFY(track.isEmpty());
        QCOMPARE(track.positionAt(100), QPointF());
        QVERIFY(track.clicksBetween(0, 100).isEmpty());
        QVERIFY(!track.buttonDownAt(0));
        QVERIFY(track.shapeAt(0).hash.isEmpty());
    }

    void interpolatesAndClamps() {
        const CursorTrack track({ev(1000, CursorEvent::Move, 0.0, 0.0),
                                 ev(2000, CursorEvent::Move, 1.0, 0.5),
                                 ev(4000, CursorEvent::Move, 0.0, 0.5)});
        QCOMPARE(track.positionAt(0), QPointF(0.0, 0.0));
        QCOMPARE(track.positionAt(1000), QPointF(0.0, 0.0));
        QCOMPARE(track.positionAt(1500), QPointF(0.5, 0.25));
        QCOMPARE(track.positionAt(2000), QPointF(1.0, 0.5));
        QCOMPARE(track.positionAt(3000), QPointF(0.5, 0.5));
        QCOMPARE(track.positionAt(4000), QPointF(0.0, 0.5));
        QCOMPARE(track.positionAt(9999), QPointF(0.0, 0.5));
        QCOMPARE(track.startNs(), qint64(1000));
        QCOMPARE(track.endNs(), qint64(4000));
    }

    void clicksAndButtons() {
        const CursorTrack track({ev(100, CursorEvent::Move, 0.1, 0.1),
                                 ev(200, CursorEvent::Down, 0.2, 0.2),
                                 ev(300, CursorEvent::Up, 0.2, 0.2),
                                 ev(400, CursorEvent::Down, 0.4, 0.4),
                                 ev(500, CursorEvent::Up, 0.4, 0.4),
                                 ev(600, CursorEvent::Up, 0.4, 0.4)});
        QCOMPARE(track.clicksBetween(0, 1000).size(), 2);
        QCOMPARE(track.clicksBetween(200, 400).size(), 1);
        QCOMPARE(track.clicksBetween(200, 400)[0].tNs, qint64(200));
        QCOMPARE(track.clicksBetween(201, 400).size(), 0);
        QCOMPARE(track.clicksBetween(400, 401).size(), 1);

        QVERIFY(!track.buttonDownAt(199));
        QVERIFY(track.buttonDownAt(200));
        QVERIFY(track.buttonDownAt(299));
        QVERIFY(!track.buttonDownAt(300));
        QVERIFY(track.buttonDownAt(450));
        QVERIFY(!track.buttonDownAt(550));
        QVERIFY(!track.buttonDownAt(700));
    }

    void shapes() {
        const CursorTrack track({shape(0, QStringLiteral("arrow"), 1, 2),
                                 ev(10, CursorEvent::Move, 0.5, 0.5),
                                 shape(50, QStringLiteral("ibeam"), 5, 6)});
        QCOMPARE(track.shapeAt(0).hash, QStringLiteral("arrow"));
        QCOMPARE(track.shapeAt(49).hash, QStringLiteral("arrow"));
        QCOMPARE(track.shapeAt(49).hotX, 1);
        QCOMPARE(track.shapeAt(50).hash, QStringLiteral("ibeam"));
        QCOMPARE(track.shapeAt(50).hotY, 6);
        QCOMPARE(track.shapeAt(5000).hash, QStringLiteral("ibeam"));
        QCOMPARE(track.positionAt(0), QPointF(0.5, 0.5));
    }
};

QTEST_APPLESS_MAIN(TestCursorTrack)
#include "test_cursor_track.moc"
