#include "app/recording/AudioStemWriter.h"
#include "app/recording/VideoEncoder.h"
#include "app/take/JsonlLog.h"
#include "app/take/TakeManifest.h"
#include "app/take/TakeRecovery.h"
#include "app/take/TakeStore.h"

#include <QtTest>
#include <QDir>
#include <QRandomGenerator>
#include <QTemporaryDir>

namespace {

constexpr qint64 kMs = 1'000'000LL;
constexpr int kFrames = 12;
constexpr int kFps = 30;
constexpr qint64 kAudioFrames = 44100;

QString makeUnfinishedTake(const QString &dir, bool withAudio = true)
{
    const QString take = TakeStore::create(dir, QStringLiteral("crash"));

    VideoEncoder encoder;
    VideoEncoder::Config config;
    config.outputPath = QDir(take).filePath(QStringLiteral("screen.mkv"));
    config.width = 64;
    config.height = 48;
    config.fps = kFps;
    if (!encoder.open(config))
        return {};
    QImage frame(64, 48, QImage::Format_RGB32);
    for (int i = 0; i < kFrames; ++i) {
        frame.fill(QColor(i * 20, 40, 90));
        encoder.submitFrame(frame, i);
    }
    encoder.close();

    JsonlWriter cursor;
    cursor.open(QDir(take).filePath(QStringLiteral("cursor.jsonl")));
    cursor.append({{QStringLiteral("t"), 300 * kMs}, {QStringLiteral("k"), 0}});
    cursor.append({{QStringLiteral("t"), 100 * kMs}, {QStringLiteral("k"), 0}});
    cursor.close();
    QFile log(QDir(take).filePath(QStringLiteral("cursor.jsonl")));
    if (!log.open(QIODevice::Append))
        return {};
    log.write("{\"t\":9999999999,\"k\"");

    TakeManifest manifest;
    manifest.createdUtc = QStringLiteral("2026-01-01T00:00:00Z");
    manifest.finalized = false;
    TakeStream screen;
    screen.id = QStringLiteral("screen");
    screen.role = TakeStream::Screen;
    screen.file = QStringLiteral("screen.mkv");
    screen.codec = QStringLiteral("h264");
    screen.w = 64;
    screen.h = 48;
    screen.fps = kFps;
    manifest.streams.append(screen);
    TakeStream cursorStream;
    cursorStream.id = QStringLiteral("cursor");
    cursorStream.role = TakeStream::Cursor;
    cursorStream.file = QStringLiteral("cursor.jsonl");
    manifest.streams.append(cursorStream);

    if (withAudio) {
        AudioStemWriter writer;
        writer.open(QDir(take).filePath(QStringLiteral("mic.flac")), 0);
        QByteArray pcm(int(kAudioFrames * 2 * sizeof(float)), '\0');
        auto *samples = reinterpret_cast<float *>(pcm.data());
        for (qint64 i = 0; i < kAudioFrames * 2; ++i)
            samples[i] = float(QRandomGenerator::global()->generateDouble() - 0.5);
        writer.write(pcm);
        writer.close();
        TakeStream mic;
        mic.id = QStringLiteral("mic");
        mic.role = TakeStream::Mic;
        mic.file = QStringLiteral("mic.flac");
        mic.codec = QStringLiteral("flac");
        manifest.streams.append(mic);

        QFile flac(QDir(take).filePath(mic.file));
        if (!flac.open(QIODevice::ReadWrite))
            return {};
        flac.resize(flac.size() * 6 / 10);
    }
    TakeStore::writeManifest(take, manifest);
    return take;
}

}

class TestTakeRecovery : public QObject {
    Q_OBJECT

private slots:
    void recoversAnUnfinishedTake()
    {
        QTemporaryDir dir;
        const QString take = makeUnfinishedTake(dir.path());
        QVERIFY(!take.isEmpty());
        QVERIFY(TakeRecovery::needsRecovery(take));

        QVERIFY(TakeRecovery::recover(take));
        QVERIFY(!TakeRecovery::needsRecovery(take));

        const auto manifest = TakeStore::load(take);
        QVERIFY(manifest);
        QVERIFY(manifest->finalized);
        QVERIFY(manifest->recovered);
        QVERIFY(manifest->warnings.contains(QStringLiteral("Recovered after an unexpected exit.")));

        const TakeStream *screen = manifest->stream(QStringLiteral("screen"));
        QVERIFY(screen);
        QVERIFY2(qAbs(screen->durationNs - kFrames * 1000 / kFps * kMs) < 40 * kMs,
                 qPrintable(QString::number(screen->durationNs)));

        const TakeStream *mic = manifest->stream(QStringLiteral("mic"));
        QVERIFY(mic);
        QVERIFY2(mic->durationNs > 200 * kMs && mic->durationNs < 1000 * kMs,
                 qPrintable(QString::number(mic->durationNs)));

        const TakeStream *cursor = manifest->stream(QStringLiteral("cursor"));
        QVERIFY(cursor);
        QVERIFY(cursor->durationNs >= screen->durationNs);
        const QList<QJsonObject> lines = JsonlReader::readAll(QDir(take).filePath(QStringLiteral("cursor.jsonl")));
        QCOMPARE(lines.size(), 2);
        QCOMPARE(qint64(lines.at(0).value(QStringLiteral("t")).toDouble()), 100 * kMs);
        QCOMPARE(qint64(lines.at(1).value(QStringLiteral("t")).toDouble()), 300 * kMs);
        QVERIFY(!QFile(QDir(take).filePath(QStringLiteral("cursor.jsonl"))).readAll().contains("9999999999"));
    }

    void dropsStreamsWithNoData()
    {
        QTemporaryDir dir;
        const QString take = makeUnfinishedTake(dir.path());
        QVERIFY(QFile::remove(QDir(take).filePath(QStringLiteral("screen.mkv"))));

        QVERIFY(TakeRecovery::recover(take));
        const auto manifest = TakeStore::load(take);
        QVERIFY(manifest);
        QVERIFY(!manifest->stream(QStringLiteral("screen")));
        QVERIFY(manifest->stream(QStringLiteral("mic")));
        QVERIFY(manifest->warnings.size() >= 2);
    }

    void finalizedAndOldManifestsAreLeftAlone()
    {
        QTemporaryDir dir;
        const QString take = makeUnfinishedTake(dir.path(), false);
        QVERIFY(TakeRecovery::recover(take));
        QVERIFY(!TakeRecovery::recover(take));

        const QString old = TakeStore::create(dir.path(), QStringLiteral("old"));
        QFile file(QDir(old).filePath(QStringLiteral("take.json")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"version\":1,\"streams\":[]}");
        file.close();
        QVERIFY(!TakeRecovery::needsRecovery(old));
        QVERIFY(TakeStore::load(old)->finalized);
    }
};

QTEST_MAIN(TestTakeRecovery)
#include "test_take_recovery.moc"
