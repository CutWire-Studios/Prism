#include "app/take/JsonlLog.h"
#include "app/take/TakeEvents.h"
#include "app/take/TakeManifest.h"
#include "app/take/TakeStore.h"
#include "core/time/MonoClock.h"

#include <QtTest>
#include <QJsonDocument>
#include <QTemporaryDir>

namespace {

TakeManifest sampleManifest()
{
    TakeManifest m;
    m.createdUtc = QStringLiteral("2026-01-02T03:04:05Z");
    m.originNs = 4'876'543'210'123'456'789LL;
    TakeStream screen;
    screen.id = QStringLiteral("screen");
    screen.role = TakeStream::Screen;
    screen.file = QStringLiteral("screen.mkv");
    screen.codec = QStringLiteral("h264");
    screen.w = 2560;
    screen.h = 1440;
    screen.fps = 60;
    screen.t0Ns = 12'345'678;
    screen.durationNs = 5'000'000'000LL;
    screen.dpr = 1.5;
    screen.displayGeometry = QRect(10, 20, 2560, 1440);
    m.streams.append(screen);
    TakeStream cur;
    cur.id = QStringLiteral("cursor");
    cur.role = TakeStream::Cursor;
    cur.file = QStringLiteral("cursor.jsonl");
    m.streams.append(cur);
    QVariantMap pip;
    pip.insert(QStringLiteral("streamId"), QStringLiteral("cam"));
    pip.insert(QStringLiteral("x"), 0.75);
    pip.insert(QStringLiteral("y"), 0.75);
    pip.insert(QStringLiteral("w"), 0.2);
    pip.insert(QStringLiteral("h"), 0.2);
    pip.insert(QStringLiteral("z"), 2);
    pip.insert(QStringLiteral("shape"), QStringLiteral("circle"));
    m.layout.append(pip);
    m.markers.append({1'500'000'000, QStringLiteral("intro")});
    m.warnings << QStringLiteral("dropped frames");
    return m;
}

}

class TestTakeManifest : public QObject {
    Q_OBJECT

private slots:
    void roundTrip() {
        const TakeManifest m = sampleManifest();
        const QByteArray bytes = QJsonDocument(m.toJson()).toJson();
        QString error;
        const auto back = TakeManifest::fromJson(QJsonDocument::fromJson(bytes).object(), &error);
        QVERIFY2(back.has_value(), qPrintable(error));
        QCOMPARE(back->version, 1);
        QCOMPARE(back->createdUtc, m.createdUtc);
        QCOMPARE(back->originNs, m.originNs);
        QCOMPARE(back->streams.size(), 2);
        const TakeStream &s = back->streams[0];
        QCOMPARE(s.id, QStringLiteral("screen"));
        QCOMPARE(s.role, TakeStream::Screen);
        QCOMPARE(s.w, 2560);
        QCOMPARE(s.fps, 60.0);
        QCOMPARE(s.t0Ns, qint64(12'345'678));
        QCOMPARE(s.durationNs, qint64(5'000'000'000LL));
        QCOMPARE(s.dpr, 1.5);
        QCOMPARE(s.displayGeometry, QRect(10, 20, 2560, 1440));
        QCOMPARE(back->streams[1].role, TakeStream::Cursor);
        QCOMPARE(back->layout.size(), 1);
        const QVariantMap pip = back->layout[0].toMap();
        QCOMPARE(pip.value(QStringLiteral("streamId")).toString(), QStringLiteral("cam"));
        QCOMPARE(pip.value(QStringLiteral("x")).toDouble(), 0.75);
        QCOMPARE(pip.value(QStringLiteral("shape")).toString(), QStringLiteral("circle"));
        QCOMPARE(back->markers.size(), 1);
        QCOMPARE(back->markers[0].tNs, qint64(1'500'000'000));
        QCOMPARE(back->markers[0].label, QStringLiteral("intro"));
        QCOMPARE(back->warnings, QStringList{QStringLiteral("dropped frames")});
        QCOMPARE(back->toJson(), m.toJson());
    }

    void unknownFieldsPreserved() {
        QJsonObject json = sampleManifest().toJson();
        json.insert(QStringLiteral("futureThing"), QJsonObject{{QStringLiteral("a"), 1}});
        const auto m = TakeManifest::fromJson(json);
        QVERIFY(m.has_value());
        QVERIFY(m->unknown.contains(QStringLiteral("futureThing")));
        const QJsonObject out = m->toJson();
        QCOMPARE(out.value(QStringLiteral("futureThing")), json.value(QStringLiteral("futureThing")));
    }

    void futureVersionRejected() {
        QJsonObject json = sampleManifest().toJson();
        json.insert(QStringLiteral("version"), TakeManifest::kVersion + 1);
        QString error;
        QVERIFY(!TakeManifest::fromJson(json, &error).has_value());
        QVERIFY(!error.isEmpty());
        json.remove(QStringLiteral("version"));
        QVERIFY(!TakeManifest::fromJson(json).has_value());
    }

    void eventsRoundTrip() {
        CursorEvent move;
        move.tNs = 123;
        move.kind = CursorEvent::Move;
        move.x = 0.25;
        move.y = 0.5;
        move.px = 640;
        move.py = 360;
        const CursorEvent move2 = CursorEvent::fromJson(move.toJson());
        QCOMPARE(move2.tNs, move.tNs);
        QCOMPARE(move2.kind, CursorEvent::Move);
        QCOMPARE(move2.x, 0.25);
        QCOMPARE(move2.py, 360);

        CursorEvent down = move;
        down.kind = CursorEvent::Down;
        down.button = Qt::LeftButton;
        QCOMPARE(CursorEvent::fromJson(down.toJson()).button, int(Qt::LeftButton));

        CursorEvent scroll = move;
        scroll.kind = CursorEvent::Scroll;
        scroll.delta = -120;
        QCOMPARE(CursorEvent::fromJson(scroll.toJson()).delta, -120);

        CursorEvent shape;
        shape.tNs = 5;
        shape.kind = CursorEvent::Shape;
        shape.shapeHash = QStringLiteral("abc123");
        shape.hotX = 3;
        shape.hotY = 4;
        const CursorEvent shape2 = CursorEvent::fromJson(shape.toJson());
        QCOMPARE(shape2.kind, CursorEvent::Shape);
        QCOMPARE(shape2.shapeHash, QStringLiteral("abc123"));
        QCOMPARE(shape2.hotX, 3);
        QCOMPARE(shape2.hotY, 4);

        KeyEvent key;
        key.tNs = 99;
        key.down = false;
        key.key = Qt::Key_A;
        key.modifiers = int(Qt::ControlModifier);
        key.text = QStringLiteral("a");
        const KeyEvent key2 = KeyEvent::fromJson(key.toJson());
        QCOMPARE(key2.tNs, qint64(99));
        QVERIFY(!key2.down);
        QCOMPARE(key2.key, int(Qt::Key_A));
        QCOMPARE(key2.modifiers, int(Qt::ControlModifier));
        QCOMPARE(key2.text, QStringLiteral("a"));
    }

    void jsonlTruncatedTrailingLineIgnored() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("log.jsonl"));
        JsonlWriter writer;
        QVERIFY(writer.open(path));
        for (int i = 0; i < 3; ++i)
            QVERIFY(writer.append(QJsonObject{{QStringLiteral("t"), i}}));
        writer.close();

        QCOMPARE(JsonlReader::readAll(path).size(), 3);

        QFile f(path);
        QVERIFY(f.open(QIODevice::Append));
        f.write("{\"t\":3,\"x\":0.");
        f.close();

        const QList<QJsonObject> rows = JsonlReader::readAll(path);
        QCOMPARE(rows.size(), 3);
        QCOMPARE(rows.last().value(QStringLiteral("t")).toInt(), 2);

        JsonlWriter again;
        QVERIFY(again.open(path));
        QVERIFY(JsonlReader::readAll(dir.filePath(QStringLiteral("missing.jsonl"))).isEmpty());
    }

    void storeCreateWriteLoadList() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QDateTime when(QDate(2026, 3, 4), QTime(9, 5));
        const QString a = TakeStore::create(dir.path(), QStringLiteral("demo run"), when);
        QVERIFY(!a.isEmpty());
        QVERIFY(a.endsWith(QStringLiteral("2026-03-04_0905_demo_run.prismtake")));
        QVERIFY(QDir(a).exists());
        const QString dup = TakeStore::create(dir.path(), QStringLiteral("demo run"), when);
        QVERIFY(!dup.isEmpty());
        QVERIFY(dup != a);

        const QString b = TakeStore::create(dir.path(), QStringLiteral("later"),
                                            QDateTime(QDate(2026, 3, 5), QTime(10, 0)));

        TakeManifest m = sampleManifest();
        QVERIFY(TakeStore::writeManifest(a, m));
        QVERIFY(TakeStore::writeManifest(b, m));

        QString error;
        const auto loaded = TakeStore::load(a, &error);
        QVERIFY2(loaded.has_value(), qPrintable(error));
        QCOMPARE(loaded->toJson(), m.toJson());

        m.markers.append({2, QStringLiteral("again")});
        QVERIFY(TakeStore::writeManifest(a, m));
        QCOMPARE(TakeStore::load(a)->markers.size(), 2);

        const auto list = TakeStore::list(dir.path());
        QCOMPARE(list.size(), 2);
        QCOMPARE(list[0].path, b);
        QCOMPARE(list[0].name, QStringLiteral("later"));
        QCOMPARE(list[1].path, a);
        QCOMPARE(list[1].name, QStringLiteral("demo_run"));

        QVERIFY(!TakeStore::load(dup).has_value());
        QVERIFY(TakeStore::defaultTakesDir().endsWith(QStringLiteral("Takes")));
    }

    void monoClockAdvances() {
        const qint64 a = prism::MonoClock::nowNs();
        QTest::qSleep(5);
        const qint64 b = prism::MonoClock::nowNs();
        QVERIFY(b - a >= 4'000'000);
        QVERIFY(b - a < 2'000'000'000);
    }
};

QTEST_MAIN(TestTakeManifest)
#include "test_take_manifest.moc"
