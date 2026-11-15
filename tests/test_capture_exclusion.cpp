#include "app/take/CaptureExclusion.h"

#include <QtTest>

namespace {

class FakeOps : public CaptureExclusion::WindowOps {
public:
    QVector<quintptr> windows() override { return open; }
    bool isMinimized(quintptr w) override { return minimized.contains(w); }
    void setMinimized(quintptr w, bool m) override
    {
        if (m)
            minimized.insert(w);
        else
            minimized.remove(w);
    }
    bool setExcludedFromCapture(quintptr w, bool e) override
    {
        if (refuse.contains(w))
            return false;
        if (e)
            excluded.insert(w);
        else
            excluded.remove(w);
        return true;
    }
    bool nativeExclusion() const override { return native; }

    QVector<quintptr> open{1, 2, 3};
    QSet<quintptr> minimized;
    QSet<quintptr> excluded;
    QSet<quintptr> refuse;
    bool native = false;
};

}

class CaptureExclusionTest : public QObject {
    Q_OBJECT

private slots:
    void minimizesAndRestoresWithoutNativeSupport()
    {
        auto ops = std::make_unique<FakeOps>();
        FakeOps *fake = ops.get();
        CaptureExclusion exclusion(std::move(ops));
        exclusion.begin(true);
        QCOMPARE(fake->minimized, (QSet<quintptr>{1, 2, 3}));
        QVERIFY(fake->excluded.isEmpty());
        exclusion.end();
        QVERIFY(fake->minimized.isEmpty());
        QVERIFY(!exclusion.active());
    }

    void leavesWindowsAloneWhenMinimizeIsOff()
    {
        auto ops = std::make_unique<FakeOps>();
        FakeOps *fake = ops.get();
        CaptureExclusion exclusion(std::move(ops));
        exclusion.begin(false);
        QVERIFY(fake->minimized.isEmpty());
        exclusion.end();
    }

    void keepsWindowsThatWereAlreadyMinimized()
    {
        auto ops = std::make_unique<FakeOps>();
        FakeOps *fake = ops.get();
        fake->minimized.insert(2);
        CaptureExclusion exclusion(std::move(ops));
        exclusion.begin(true);
        exclusion.end();
        QCOMPARE(fake->minimized, (QSet<quintptr>{2}));
    }

    void nativeExclusionIsUsedInsteadOfMinimizing()
    {
        auto ops = std::make_unique<FakeOps>();
        FakeOps *fake = ops.get();
        fake->native = true;
        CaptureExclusion exclusion(std::move(ops));
        exclusion.begin(true);
        QCOMPARE(fake->excluded, (QSet<quintptr>{1, 2, 3}));
        QVERIFY(fake->minimized.isEmpty());
        exclusion.end();
        QVERIFY(fake->excluded.isEmpty());
    }

    void refusedWindowFallsBackToMinimize()
    {
        auto ops = std::make_unique<FakeOps>();
        FakeOps *fake = ops.get();
        fake->native = true;
        fake->refuse.insert(3);
        CaptureExclusion exclusion(std::move(ops));
        exclusion.begin(true);
        QCOMPARE(fake->excluded, (QSet<quintptr>{1, 2}));
        QCOMPARE(fake->minimized, (QSet<quintptr>{3}));
        exclusion.end();
        QVERIFY(fake->minimized.isEmpty());
    }

    void windowsClosedWhileRecordingAreSkipped()
    {
        auto ops = std::make_unique<FakeOps>();
        FakeOps *fake = ops.get();
        CaptureExclusion exclusion(std::move(ops));
        exclusion.begin(true);
        fake->open.removeOne(2);
        fake->minimized.remove(2);
        exclusion.end();
        QVERIFY(fake->minimized.isEmpty());
        QVERIFY(!fake->open.contains(2));
    }

    void beginAndEndAreIdempotent()
    {
        auto ops = std::make_unique<FakeOps>();
        FakeOps *fake = ops.get();
        CaptureExclusion exclusion(std::move(ops));
        exclusion.end();
        exclusion.begin(true);
        exclusion.begin(true);
        exclusion.end();
        exclusion.end();
        QVERIFY(fake->minimized.isEmpty());
    }
};

QTEST_APPLESS_MAIN(CaptureExclusionTest)
#include "test_capture_exclusion.moc"
