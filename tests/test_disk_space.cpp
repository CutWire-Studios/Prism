#include "app/take/DiskSpace.h"

#include <QtTest>

class TestDiskSpace : public QObject {
    Q_OBJECT

private slots:
    void recordRateScalesWithPixelsAndStreams()
    {
        DiskSpace::RecordPlan plan;
        plan.screen = QSize(1920, 1080);
        plan.fps = 60;
        const double base = DiskSpace::recordBytesPerSecond(plan);
        QVERIFY(base > 1'000'000 && base < 10'000'000);

        plan.fps = 30;
        QVERIFY(qAbs(DiskSpace::recordBytesPerSecond(plan) * 2 - base) < 1.0);

        plan.fps = 60;
        plan.sources.append(QSize(1280, 720));
        plan.audioStems = 2;
        plan.logs = true;
        QVERIFY(DiskSpace::recordBytesPerSecond(plan) > base + 260'000);
    }

    void minutesRemaining()
    {
        QCOMPARE(DiskSpace::minutesRemaining(6'000'000'000, 1'000'000), 100.0);
        QCOMPARE(DiskSpace::minutesRemaining(-1, 1'000'000), -1.0);
        QCOMPARE(DiskSpace::minutesRemaining(1'000, 0), -1.0);
    }

    void exportEstimate()
    {
        const qint64 mp4 = DiskSpace::exportBytes(QSize(1920, 1080), 30, 60, QStringLiteral("mp4"), true);
        const qint64 gif = DiskSpace::exportBytes(QSize(1920, 1080), 30, 60, QStringLiteral("gif"), true);
        QVERIFY(mp4 > 10'000'000 && mp4 < 200'000'000);
        QVERIFY(gif > mp4);
        QCOMPARE(DiskSpace::exportBytes(QSize(1920, 1080), 30, 0, QStringLiteral("mp4"), true), 0);
    }

    void freeBytesOfMissingFolderUsesItsParent()
    {
        QVERIFY(DiskSpace::freeBytes(QDir::tempPath() + QStringLiteral("/prism-does-not-exist/x")) > 0);
    }
};

QTEST_MAIN(TestDiskSpace)
#include "test_disk_space.moc"
