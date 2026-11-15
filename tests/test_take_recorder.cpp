#include "app/take/JsonlLog.h"
#include "app/take/TakeEvents.h"
#include "app/take/TakeRecorder.h"
#include "app/take/TakeStore.h"
#include "core/platform/capture/InputTelemetry.h"
#include "core/platform/capture/ScreenCaptureBackend.h"
#include "core/time/MonoClock.h"

#include <QtTest>
#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>

namespace {

constexpr qint64 kMs = 1'000'000LL;

class FakeBackend : public ScreenCaptureBackend {
public:
    Probe probe() override { return {true, {}, metadata}; }
    void start(const CaptureTarget &t) override
    {
        target = t;
        ++starts;
        setState(State::Starting);
        setState(State::Running);
    }
    void stop() override { setState(State::Idle); }

    void frame(qint64 ptsNs, const QColor &color = Qt::blue)
    {
        QImage image(64, 48, QImage::Format_RGB32);
        image.fill(color);
        emit frameReady(image, ptsNs);
    }
    void cursor(qint64 ptsNs, int px, int py, const QImage &shape = {})
    {
        CursorSample s;
        s.ptsNs = ptsNs;
        s.px = px;
        s.py = py;
        s.x = px / 64.0;
        s.y = py / 48.0;
        s.shape = shape;
        s.hotX = 1;
        s.hotY = 2;
        emit cursorMeta(s);
    }

    bool metadata = true;
    int starts = 0;
    CaptureTarget target;
};

class FakeTelemetry : public InputTelemetry {
public:
    Probe probe() override { return {available, available ? QString() : QStringLiteral("add yourself to input")}; }
    bool start() override { running = true; return true; }
    void stop() override { running = false; }
    bool isRunning() const override { return running; }

    void click(qint64 tNs, CursorEvent::Kind kind, int button = Qt::LeftButton)
    {
        CursorEvent e;
        e.tNs = tNs;
        e.kind = kind;
        e.button = button;
        emit cursorEvent(e);
    }
    void scroll(qint64 tNs, int delta)
    {
        CursorEvent e;
        e.tNs = tNs;
        e.kind = CursorEvent::Scroll;
        e.delta = delta;
        emit cursorEvent(e);
    }
    void key(qint64 tNs, bool down, int qtKey, const QString &text = {})
    {
        KeyEvent e;
        e.tNs = tNs;
        e.down = down;
        e.key = qtKey;
        e.text = text;
        emit keyEvent(e);
    }

    bool available = true;
    bool running = false;
};

QByteArray silence(qint64 frames)
{
    return QByteArray(int(frames * 2 * sizeof(float)), '\0');
}

struct Rig {
    explicit Rig(const QString &dir)
        : recorder(nullptr)
    {
        backend = new FakeBackend;
        telemetry = new FakeTelemetry;
        recorder.setBackends(backend, telemetry);
        recorder.setExternalAudio(true);
        recorder.setTakesDir(dir);
        recorder.setProperty("countdownSeconds", 0);
        recorder.setProperty("fps", 30);
    }

    qint64 begin()
    {
        recorder.start();
        origin = TakeStore::load(recorder.takeDir())->originNs;
        return origin;
    }

    TakeRecorder recorder;
    FakeBackend *backend = nullptr;
    FakeTelemetry *telemetry = nullptr;
    qint64 origin = 0;
};

QList<QJsonObject> readLog(const QString &takeDir, const QString &name)
{
    return JsonlReader::readAll(QDir(takeDir).filePath(name));
}

}

class TestTakeRecorder : public QObject {
    Q_OBJECT

private slots:
    void recordsAllStreams()
    {
        QTemporaryDir dir;
        Rig rig(dir.path());
        rig.recorder.setProperty("keystrokes", true);
        rig.recorder.setProperty("micEnabled", true);
        const qint64 o = rig.begin();
        QCOMPARE(rig.recorder.state(), TakeRecorder::Recording);
        QVERIFY(rig.telemetry->running);

        QImage shape(8, 8, QImage::Format_ARGB32);
        shape.fill(Qt::white);
        for (int k = 0; k < 6; ++k)
            rig.backend->frame(o + 100 * kMs + k * 1'000'000'000LL / 30);
        // Same frame index as the last one: dropped.
        rig.backend->frame(o + 100 * kMs + 5 * 1'000'000'000LL / 30 + 2 * kMs);

        rig.backend->cursor(o + 50 * kMs, 10, 20, shape);
        rig.backend->cursor(o + 150 * kMs, 50, 40);
        rig.telemetry->click(o + 60 * kMs, CursorEvent::Down);
        rig.telemetry->click(o + 140 * kMs, CursorEvent::Up);
        rig.telemetry->scroll(o + 145 * kMs, -120);
        rig.backend->cursor(o + 250 * kMs, 60, 30);

        rig.telemetry->key(o + 70 * kMs, true, Qt::Key_A, QStringLiteral("a"));
        rig.telemetry->key(o + 80 * kMs, false, Qt::Key_A);

        rig.recorder.feedAudio(TakeRecorder::Mic, silence(22050), o + 600 * kMs);

        QSignalSpy finished(&rig.recorder, &TakeRecorder::takeFinished);
        const QString take = rig.recorder.takeDir();
        rig.recorder.stop();
        QCOMPARE(rig.recorder.state(), TakeRecorder::Idle);
        QCOMPARE(finished.size(), 1);
        QCOMPARE(rig.recorder.lastTakePath(), take);

        const QDir d(take);
        for (const char *file : {"screen.mkv", "cursor.jsonl", "keys.jsonl", "mic.flac", "take.json"})
            QVERIFY2(d.exists(QLatin1String(file)), file);
        QVERIFY(QFileInfo(d.filePath(QStringLiteral("screen.mkv"))).size() > 0);

        const auto manifest = TakeStore::load(take);
        QVERIFY(manifest);
        QCOMPARE(manifest->originNs, o);

        const TakeStream *screen = manifest->stream(QStringLiteral("screen"));
        QVERIFY(screen);
        QCOMPARE(screen->t0Ns, 100 * kMs);
        QCOMPARE(screen->fps, 30.0);
        QCOMPARE(screen->w, 64);
        QCOMPARE(screen->h, 48);

        const TakeStream *mic = manifest->stream(QStringLiteral("mic"));
        QVERIFY(mic);
        QCOMPARE(mic->role, TakeStream::Mic);
        QCOMPARE(mic->t0Ns, 100 * kMs);
        QCOMPARE(mic->durationNs, 22050 * 1'000'000'000LL / 44100);
        QVERIFY(manifest->stream(QStringLiteral("cursor")));
        QVERIFY(manifest->stream(QStringLiteral("keys")));
        QVERIFY(!manifest->stream(QStringLiteral("system")));

        const QList<QJsonObject> cursor = readLog(take, QStringLiteral("cursor.jsonl"));
        qint64 previous = -1;
        QList<CursorEvent> events;
        for (const QJsonObject &line : cursor) {
            const CursorEvent e = CursorEvent::fromJson(line);
            QVERIFY2(e.tNs >= previous, "cursor.jsonl is sorted by time");
            previous = e.tNs;
            events.append(e);
        }

        QString shapeHash;
        const CursorEvent *down = nullptr, *up = nullptr, *scroll = nullptr;
        int moves = 0;
        for (const CursorEvent &e : std::as_const(events)) {
            if (e.kind == CursorEvent::Shape) {
                shapeHash = e.shapeHash;
                QCOMPARE(e.hotX, 1);
                QCOMPARE(e.hotY, 2);
                QCOMPARE(e.tNs, 50 * kMs);
            } else if (e.kind == CursorEvent::Move) {
                ++moves;
            } else if (e.kind == CursorEvent::Down) {
                down = &e;
            } else if (e.kind == CursorEvent::Up) {
                up = &e;
            } else if (e.kind == CursorEvent::Scroll) {
                scroll = &e;
            }
        }
        QCOMPARE(moves, 3);
        QVERIFY(!shapeHash.isEmpty());
        QVERIFY(d.exists(QStringLiteral("cursor_shapes/%1.png").arg(shapeHash)));
        QCOMPARE(QDir(d.filePath(QStringLiteral("cursor_shapes"))).entryList(QDir::Files).size(), 1);

        QVERIFY(down && up && scroll);
        QCOMPARE(down->tNs, 60 * kMs);
        QCOMPARE(down->button, int(Qt::LeftButton));
        QCOMPARE(down->px, 10);   // nearest sample to 60 ms is the one at 50 ms
        QCOMPARE(down->py, 20);
        QCOMPARE(up->tNs, 140 * kMs);
        QCOMPARE(up->px, 50);     // nearest to 140 ms is the one at 150 ms
        QCOMPARE(up->py, 40);
        QCOMPARE(scroll->delta, -120);
        QCOMPARE(scroll->px, 50);

        const QList<QJsonObject> keys = readLog(take, QStringLiteral("keys.jsonl"));
        QCOMPARE(keys.size(), 2);
        const KeyEvent k0 = KeyEvent::fromJson(keys.at(0));
        QCOMPARE(k0.tNs, 70 * kMs);
        QVERIFY(k0.down);
        QCOMPARE(k0.key, int(Qt::Key_A));
        QCOMPARE(k0.text, QStringLiteral("a"));
        QCOMPARE(KeyEvent::fromJson(keys.at(1)).tNs, 80 * kMs);
    }

    void keystrokesAbsentWhenDisabled()
    {
        QTemporaryDir dir;
        Rig rig(dir.path());
        const qint64 o = rig.begin();
        rig.backend->frame(o + 10 * kMs);
        rig.telemetry->key(o + 20 * kMs, true, Qt::Key_B, QStringLiteral("b"));
        rig.telemetry->click(o + 30 * kMs, CursorEvent::Down);
        rig.recorder.stop();

        const QDir d(rig.recorder.lastTakePath());
        QVERIFY(!d.exists(QStringLiteral("keys.jsonl")));
        QVERIFY(!d.exists(QStringLiteral("mic.flac")));
        const auto manifest = TakeStore::load(d.path());
        QVERIFY(manifest);
        QVERIFY(!manifest->stream(QStringLiteral("keys")));
        QVERIFY(manifest->stream(QStringLiteral("cursor")));
    }

    void pauseRemovesTheGapFromEveryStream()
    {
        QTemporaryDir dir;
        Rig rig(dir.path());
        rig.recorder.setProperty("keystrokes", true);
        rig.recorder.setProperty("micEnabled", true);
        const qint64 o = rig.begin();
        QTest::qWait(60);

        const qint64 now = prism::MonoClock::nowNs();
        rig.backend->frame(now - 30 * kMs);
        rig.backend->cursor(now - 25 * kMs, 5, 5);
        rig.telemetry->key(now - 20 * kMs, true, Qt::Key_A);

        const qint64 pauseBefore = prism::MonoClock::nowNs();
        rig.recorder.pause();
        const qint64 pauseAfter = prism::MonoClock::nowNs();
        QCOMPARE(rig.recorder.state(), TakeRecorder::Paused);

        QTest::qWait(150);
        const qint64 mid = prism::MonoClock::nowNs();
        rig.backend->frame(mid);
        rig.telemetry->key(mid, true, Qt::Key_X);
        rig.telemetry->click(mid, CursorEvent::Down);
        rig.recorder.feedAudio(TakeRecorder::Mic, silence(441), mid);

        const qint64 resumeBefore = prism::MonoClock::nowNs();
        rig.recorder.resume();
        const qint64 resumeAfter = prism::MonoClock::nowNs();
        QCOMPARE(rig.recorder.state(), TakeRecorder::Recording);

        rig.telemetry->key(resumeAfter + 10 * kMs, true, Qt::Key_C);
        rig.backend->frame(resumeAfter + 100 * kMs);
        rig.recorder.feedAudio(TakeRecorder::Mic, silence(441), resumeAfter + 200 * kMs);

        rig.recorder.stop();
        const qint64 wall = prism::MonoClock::nowNs() - o;

        const QString take = rig.recorder.lastTakePath();
        const QList<QJsonObject> keys = readLog(take, QStringLiteral("keys.jsonl"));
        QCOMPARE(keys.size(), 2);
        QCOMPARE(KeyEvent::fromJson(keys.at(0)).key, int(Qt::Key_A));
        const KeyEvent after = KeyEvent::fromJson(keys.at(1));
        QCOMPARE(after.key, int(Qt::Key_C));
        // The paused span is gone: the key sits just after the pause point on the timeline.
        QVERIFY(after.tNs >= pauseBefore - o + 10 * kMs - kMs / 2);
        QVERIFY(after.tNs <= pauseAfter - o + 10 * kMs + kMs / 2 + (resumeAfter - resumeBefore));

        for (const QJsonObject &line : readLog(take, QStringLiteral("cursor.jsonl")))
            QVERIFY(CursorEvent::fromJson(line).kind != CursorEvent::Down);

        const auto manifest = TakeStore::load(take);
        QVERIFY(manifest);
        const TakeStream *cursor = manifest->stream(QStringLiteral("cursor"));
        QVERIFY(cursor);
        QVERIFY2(cursor->durationNs < wall - 100 * kMs, "duration excludes the 150 ms pause");
        QVERIFY(cursor->durationNs > 0);

        const TakeStream *mic = manifest->stream(QStringLiteral("mic"));
        QVERIFY(mic);
        QCOMPARE(mic->durationNs, 441 * 1'000'000'000LL / 44100);   // only the post-resume chunk
    }

    void unavailableTelemetryRecordsWarnings()
    {
        QTemporaryDir dir;
        Rig rig(dir.path());
        rig.telemetry->available = false;
        rig.recorder.setProperty("keystrokes", true);
        const qint64 o = rig.begin();
        QVERIFY(!rig.telemetry->running);
        rig.backend->frame(o + 10 * kMs);
        rig.recorder.stop();

        const auto manifest = TakeStore::load(rig.recorder.lastTakePath());
        QVERIFY(manifest);
        QVERIFY(!manifest->stream(QStringLiteral("keys")));
        bool clicks = false, keys = false;
        for (const QString &w : manifest->warnings) {
            clicks |= w.contains(QStringLiteral("Clicks unavailable"));
            keys |= w.contains(QStringLiteral("Keystrokes unavailable"));
        }
        QVERIFY(clicks);
        QVERIFY(keys);
        QVERIFY(!rig.recorder.clicksAvailable());
    }

    void countdownThenRecords()
    {
        QTemporaryDir dir;
        Rig rig(dir.path());
        rig.recorder.setProperty("countdownSeconds", 1);
        rig.recorder.start();
        QCOMPARE(rig.recorder.state(), TakeRecorder::Arming);
        QCOMPARE(rig.recorder.countdownRemaining(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(rig.recorder.state(), TakeRecorder::Recording, 3000);
        rig.recorder.stop();
    }

    void stoppingWhileArmingWritesNothing()
    {
        QTemporaryDir dir;
        Rig rig(dir.path());
        rig.recorder.setProperty("countdownSeconds", 5);
        rig.recorder.start();
        QCOMPARE(rig.recorder.state(), TakeRecorder::Arming);
        rig.recorder.stop();
        QCOMPARE(rig.recorder.state(), TakeRecorder::Idle);
        QCOMPARE(rig.backend->state(), ScreenCaptureBackend::State::Idle);
        QVERIFY(QDir(dir.path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
    }

    void unsupportedBackendReportsHint()
    {
        class NoCapture : public FakeBackend {
        public:
            Probe probe() override { return {false, QStringLiteral("no portal"), false}; }
        };
        QTemporaryDir dir;
        TakeRecorder recorder(nullptr);
        recorder.setBackends(new NoCapture, new FakeTelemetry);
        recorder.setTakesDir(dir.path());
        QSignalSpy errors(&recorder, &TakeRecorder::errorOccurred);
        recorder.start();
        QCOMPARE(recorder.state(), TakeRecorder::Idle);
        QCOMPARE(errors.size(), 1);
        QCOMPARE(errors.first().first().toString(), QStringLiteral("no portal"));
    }
};

QTEST_MAIN(TestTakeRecorder)
#include "test_take_recorder.moc"
