#include "app/take/JsonlLog.h"
#include "app/take/TakeEvents.h"
#include "app/take/TakeRecorder.h"
#include "app/take/TakeStore.h"
#include "core/platform/capture/InputTelemetry.h"
#include "core/platform/capture/ScreenCaptureBackend.h"
#include "core/sources/MediaSource.h"
#include "core/sources/SourceDescriptor.h"
#include "core/time/MonoClock.h"

extern "C" {
#include <libavformat/avformat.h>
}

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

class FakeMedia : public MediaSource {
public:
    /// A source that never yields a frame on its own unless `live`: tests feed it explicitly.
    explicit FakeMedia(bool live = false)
        : m_live(live)
    {
        m_frame = QImage(48, 32, QImage::Format_RGB888);
        m_frame.fill(Qt::green);
    }

    Type type() const override { return Type::Camera; }
    bool isReady() const override { return m_live; }
    QSize frameSize() const override { return m_frame.size(); }
    const uint8_t *frameData() const override { return m_frame.constBits(); }
    bool nextFrame() override { return m_live; }

private:
    bool m_live;
    QImage m_frame;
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
        // start() refuses on a full disk (see refusesToStartWithoutFreeSpace), leaving no take to
        // load. Say so instead of dereferencing an empty optional and aborting with no reason.
        const std::optional<TakeManifest> manifest = TakeStore::load(recorder.takeDir());
        if (!manifest) {
            QTest::qFail(qPrintable(QStringLiteral("the recorder did not start: %1")
                                        .arg(recorder.lastError())),
                         __FILE__, __LINE__);
            return origin;
        }
        origin = manifest->originNs;
        return origin;
    }

    void stop()
    {
        recorder.stop();
        QVERIFY(QTest::qWaitFor([this] { return recorder.state() == TakeRecorder::Idle; }, 10000));
    }

    TakeRecorder recorder;
    FakeBackend *backend = nullptr;
    FakeTelemetry *telemetry = nullptr;
    qint64 origin = 0;
};

int packetCount(const QString &path)
{
    AVFormatContext *ctx = nullptr;
    if (avformat_open_input(&ctx, path.toUtf8().constData(), nullptr, nullptr) < 0)
        return -1;
    int count = 0;
    AVPacket *packet = av_packet_alloc();
    while (av_read_frame(ctx, packet) >= 0) {
        ++count;
        av_packet_unref(packet);
    }
    av_packet_free(&packet);
    avformat_close_input(&ctx);
    return count;
}

QImage solid(int w, int h)
{
    QImage image(w, h, QImage::Format_RGB32);
    image.fill(Qt::red);
    return image;
}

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
        rig.stop();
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
        rig.stop();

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

        rig.stop();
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
        rig.stop();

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
        rig.stop();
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

    void extraSourceIsRecordedWithLayout()
    {
        QTemporaryDir dir;
        Rig rig(dir.path());
        rig.recorder.setSourceBuilder([](const SourceDescriptor &) { return std::make_unique<FakeMedia>(); });
        SourceDescriptor desc;
        desc.kind = SourceDescriptor::Kind::Camera;
        desc.path = QStringLiteral("cam0");
        rig.recorder.setEncodeQueueCapacity(32);
        const QString id = rig.recorder.addSource(desc, QStringLiteral("Webcam"));
        QCOMPARE(rig.recorder.sources().size(), 1);
        rig.recorder.setLayoutEntry(id, {{QStringLiteral("shape"), QStringLiteral("circle")},
                                         {QStringLiteral("x"), 0.1}});

        const qint64 o = rig.begin();
        for (int k = 0; k < 10; ++k) {
            rig.backend->frame(o + 100 * kMs + k * 1'000'000'000LL / 30);
            rig.recorder.feedSourceFrame(id, solid(48, 32), o + 200 * kMs + k * 1'000'000'000LL / 30);
        }
        rig.recorder.setLayoutEntry(id, {{QStringLiteral("x"), 0.5}});
        rig.stop();

        const QString take = rig.recorder.lastTakePath();
        const auto manifest = TakeStore::load(take);
        QVERIFY(manifest);
        const TakeStream *src = manifest->stream(id);
        QVERIFY(src);
        QCOMPARE(src->role, TakeStream::Source);
        QCOMPARE(src->file, QStringLiteral("src_%1.mkv").arg(id));
        QCOMPARE(src->label, QStringLiteral("Webcam"));
        QCOMPARE(src->source.value(QStringLiteral("kind")).toInt(), int(SourceDescriptor::Kind::Camera));
        QCOMPARE(src->source.value(QStringLiteral("path")).toString(), QStringLiteral("cam0"));
        QCOMPARE(src->w, 48);
        QCOMPARE(src->h, 32);
        QCOMPARE(src->fps, 30.0);
        QCOMPARE(src->t0Ns, 200 * kMs);
        QVERIFY(src->durationNs > 0);
        QCOMPARE(packetCount(QDir(take).filePath(src->file)), 10);

        QCOMPARE(manifest->layout.size(), 1);
        const QVariantMap entry = manifest->layout.first().toMap();
        QCOMPARE(entry.value(QStringLiteral("streamId")).toString(), id);
        QCOMPARE(entry.value(QStringLiteral("shape")).toString(), QStringLiteral("circle"));
        QCOMPARE(entry.value(QStringLiteral("x")).toDouble(), 0.5);
    }

    void pulledSourceFramesAreRecorded()
    {
        QTemporaryDir dir;
        Rig rig(dir.path());
        rig.recorder.setSourceBuilder([](const SourceDescriptor &) { return std::make_unique<FakeMedia>(true); });
        SourceDescriptor desc;
        desc.kind = SourceDescriptor::Kind::Camera;
        const QString id = rig.recorder.addSource(desc, QStringLiteral("Pulled"));
        rig.begin();
        QTest::qWait(400);
        rig.stop();

        const auto manifest = TakeStore::load(rig.recorder.lastTakePath());
        QVERIFY(manifest);
        const TakeStream *src = manifest->stream(id);
        QVERIFY(src);
        QVERIFY(packetCount(QDir(rig.recorder.lastTakePath()).filePath(src->file)) > 3);
    }

    void unopenedSourceIsWarnedAbout()
    {
        QTemporaryDir dir;
        Rig rig(dir.path());
        rig.recorder.setSourceBuilder([](const SourceDescriptor &) { return std::unique_ptr<MediaSource>(); });
        SourceDescriptor desc;
        const QString id = rig.recorder.addSource(desc, QStringLiteral("Gone"));
        const qint64 o = rig.begin();
        rig.backend->frame(o + 10 * kMs);
        rig.recorder.feedSourceFrame(id, solid(48, 32), o + 20 * kMs);
        rig.stop();

        const auto manifest = TakeStore::load(rig.recorder.lastTakePath());
        QVERIFY(manifest);
        QVERIFY(!manifest->stream(id));
        QVERIFY(manifest->layout.isEmpty());
        QVERIFY(manifest->warnings.join(QLatin1Char('\n')).contains(QStringLiteral("Gone")));
    }

    void fullQueueDropsFramesAndWarns()
    {
        QTemporaryDir dir;
        Rig rig(dir.path());
        rig.recorder.setEncodeQueueCapacity(2);
        rig.recorder.holdEncoding(true);
        const qint64 o = rig.begin();
        for (int k = 0; k < 8; ++k)
            rig.backend->frame(o + 100 * kMs + k * 1'000'000'000LL / 30);
        rig.recorder.holdEncoding(false);
        rig.stop();

        const QString take = rig.recorder.lastTakePath();
        const auto manifest = TakeStore::load(take);
        QVERIFY(manifest);
        QCOMPARE(packetCount(QDir(take).filePath(QStringLiteral("screen.mkv"))), 2);
        const QString warnings = manifest->warnings.join(QLatin1Char('\n'));
        QVERIFY2(warnings.contains(QStringLiteral("6 frame(s) were dropped because encoding could not keep up")),
                 qPrintable(warnings));
    }

    void finalizeWaitsForTheQueueToDrain()
    {
        QTemporaryDir dir;
        Rig rig(dir.path());
        rig.recorder.setEncodeQueueCapacity(16);
        rig.recorder.holdEncoding(true);
        const qint64 o = rig.begin();
        for (int k = 0; k < 5; ++k)
            rig.backend->frame(o + 100 * kMs + k * 1'000'000'000LL / 30);

        QSignalSpy finished(&rig.recorder, &TakeRecorder::takeFinished);
        rig.recorder.stop();
        QCOMPARE(rig.recorder.state(), TakeRecorder::Finalizing);
        QTest::qWait(150);
        QCOMPARE(rig.recorder.state(), TakeRecorder::Finalizing);
        QCOMPARE(finished.size(), 0);

        rig.recorder.holdEncoding(false);
        QVERIFY(QTest::qWaitFor([&] { return rig.recorder.state() == TakeRecorder::Idle; }, 10000));
        QCOMPARE(finished.size(), 1);

        const QString take = rig.recorder.lastTakePath();
        QCOMPARE(packetCount(QDir(take).filePath(QStringLiteral("screen.mkv"))), 5);
        const auto manifest = TakeStore::load(take);
        QVERIFY(manifest);
        QVERIFY(manifest->warnings.isEmpty());
        QVERIFY(manifest->stream(QStringLiteral("screen"))->durationNs > 0);
    }

    void manifestIsUnfinalizedUntilTheTakeFinishes()
    {
        QTemporaryDir dir;
        Rig rig(dir.path());
        const qint64 o = rig.begin();
        rig.backend->frame(o + 10 * kMs);
        QVERIFY(!TakeStore::load(rig.recorder.takeDir())->finalized);
        rig.stop();
        QVERIFY(TakeStore::load(rig.recorder.lastTakePath())->finalized);
    }

    void trayFollowsTheRecorderState()
    {
        QVERIFY(!TakeRecorder::isActiveState(TakeRecorder::Idle));
        for (auto state : {TakeRecorder::Arming, TakeRecorder::Recording, TakeRecorder::Paused,
                           TakeRecorder::Finalizing})
            QVERIFY(TakeRecorder::isActiveState(state));
        QCOMPARE(TakeRecorder::formatElapsed(0), QStringLiteral("0:00"));
        QCOMPARE(TakeRecorder::formatElapsed(65'400), QStringLiteral("1:05"));
        QCOMPARE(TakeRecorder::formatElapsed(3'725'000), QStringLiteral("1:02:05"));

        QTemporaryDir dir;
        Rig rig(dir.path());
        QVERIFY(!rig.recorder.active());
        rig.begin();
        QVERIFY(rig.recorder.active());
        QVERIFY(rig.recorder.canPause());
        rig.recorder.pause();
        QVERIFY(rig.recorder.active());
        QVERIFY(!rig.recorder.canPause());
        rig.recorder.resume();
        rig.stop();
        QVERIFY(!rig.recorder.active());
    }

    void stopsGracefullyWhenDiskSpaceRunsOut()
    {
        QTemporaryDir dir;
        Rig rig(dir.path());
        qint64 free = 10LL * 1024 * 1024 * 1024;
        rig.recorder.setFreeSpaceProvider([&free](const QString &) { return free; });
        const qint64 o = rig.begin();
        rig.backend->frame(o + 10 * kMs);
        rig.recorder.checkDiskSpace();
        QCOMPARE(rig.recorder.state(), TakeRecorder::Recording);

        free = 100LL * 1024 * 1024;
        QSignalSpy errors(&rig.recorder, &TakeRecorder::errorOccurred);
        rig.recorder.checkDiskSpace();
        QCOMPARE(errors.size(), 1);
        QVERIFY(QTest::qWaitFor([&] { return rig.recorder.state() == TakeRecorder::Idle; }, 10000));
        const auto manifest = TakeStore::load(rig.recorder.lastTakePath());
        QVERIFY(manifest->finalized);
        QVERIFY(!manifest->warnings.isEmpty());
    }

    void refusesToStartWithoutFreeSpace()
    {
        QTemporaryDir dir;
        Rig rig(dir.path());
        rig.recorder.setFreeSpaceProvider([](const QString &) { return qint64(1024); });
        QSignalSpy errors(&rig.recorder, &TakeRecorder::errorOccurred);
        rig.recorder.start();
        QCOMPARE(rig.recorder.state(), TakeRecorder::Idle);
        QCOMPARE(errors.size(), 1);
    }

    void reportsDroppedFramesLive()
    {
        QTemporaryDir dir;
        Rig rig(dir.path());
        rig.recorder.setEncodeQueueCapacity(1);
        rig.recorder.holdEncoding(true);
        const qint64 o = rig.begin();
        for (int k = 0; k < 6; ++k)
            rig.backend->frame(o + 10 * kMs + k * 1'000'000'000LL / 30);
        QSignalSpy drops(&rig.recorder, &TakeRecorder::dropsChanged);
        QVERIFY(QTest::qWaitFor([&] { return !drops.isEmpty(); }, 2000));
        const QVariantMap screen = rig.recorder.dropCounts().first().toMap();
        QVERIFY(screen.value(QStringLiteral("dropped")).toInt() > 0);
        rig.recorder.holdEncoding(false);
        rig.stop();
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
