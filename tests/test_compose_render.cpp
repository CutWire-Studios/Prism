#include "ComposeTakeFixture.h"

#include "app/compose/ComposePlan.h"
#include "app/compose/ComposeRenderer.h"

#include <QGuiApplication>
#include <QTemporaryDir>
#include <QtTest>

class TestComposeRender : public QObject {
    Q_OBJECT

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        QVERIFY(ComposeFixture::writeTake(m_dir->path()));
        const auto take = ComposeTake::load(m_dir->path());
        QVERIFY(take);
        m_take = std::make_shared<ComposeTake>(*take);
        ComposeGraph graph;
        ComposeDefaults::buildGraph(graph, *m_take);
        m_plan = ComposePlan::fromGraph(graph, *m_take);
    }

    void frameSource_exactAndRepeatable()
    {
        FrameSource a;
        QVERIFY(a.open(m_dir->filePath(QStringLiteral("screen.mkv")), ComposeFixture::kFps));
        QCOMPARE(a.size(), QSize(ComposeFixture::kWidth, ComposeFixture::kHeight));
        const qint64 ns15 = 15LL * 1'000'000'000 / ComposeFixture::kFps;
        const QImage seq1 = a.frameAt(0);
        QVERIFY(!seq1.isNull());
        for (int i = 1; i <= 15; ++i)
            QVERIFY(!a.frameAt(i * 1'000'000'000LL / ComposeFixture::kFps).isNull());
        const QImage sequential = a.frameAt(ns15).copy();

        FrameSource b;
        QVERIFY(b.open(m_dir->filePath(QStringLiteral("screen.mkv")), ComposeFixture::kFps));
        const QImage direct = b.frameAt(ns15);
        QCOMPARE(sequential, direct);
        QVERIFY(sequential != b.frameAt(ns15 + 40'000'000));
        QCOMPARE(b.frameAt(ns15 + 5'000'000), direct);
    }

    void sameTimeTwice_identical()
    {
        ComposeRenderer r;
        if (!r.isValid())
            QSKIP("No OpenGL context available in this environment");
        r.setTake(m_take);
        r.setPlan(m_plan);
        const QSize size(480, 270);
        QVERIFY(r.renderFrame(1'200'000'000, size));
        const QImage first = r.image();
        QVERIFY(r.renderFrame(2'000'000'000, size));
        QVERIFY(r.renderFrame(1'200'000'000, size));
        QCOMPARE(r.image(), first);
        QCOMPARE(first.size(), size);
        QVERIFY(first.pixelColor(2, 2) != first.pixelColor(size.width() / 2, size.height() / 2));
    }

    void freshRendererMatchesSequential()
    {
        ComposeRenderer sequential;
        if (!sequential.isValid())
            QSKIP("No OpenGL context available in this environment");
        sequential.setTake(m_take);
        sequential.setPlan(m_plan);
        const QSize size(400, 225);
        for (qint64 t = 0; t <= 1'500'000'000; t += 100'000'000)
            QVERIFY(sequential.renderFrame(t, size));
        const QImage a = sequential.image();

        ComposeRenderer fresh;
        fresh.setTake(m_take);
        fresh.setPlan(m_plan);
        QVERIFY(fresh.renderFrame(1'500'000'000, size));
        QCOMPARE(fresh.image(), a);
    }

    void zoomChangesPixelsAtClick()
    {
        ComposeRenderer r;
        if (!r.isValid())
            QSKIP("No OpenGL context available in this environment");
        const QSize size(400, 225);
        const qint64 t = 1'400'000'000;

        r.setTake(m_take);
        r.setPlan(m_plan);
        QVERIFY(!m_plan.regions.isEmpty());
        QVERIFY(r.renderFrame(t, size));
        const QImage zoomed = r.image();

        ComposePlan flat = m_plan;
        flat.regions.clear();
        r.setPlan(flat);
        QVERIFY(r.renderFrame(t, size));
        QVERIFY(r.image() != zoomed);
    }

    void timeMapRemapsFrames()
    {
        ComposePlan sped = m_plan;
        sped.timeMap = TimeMap({{0, 1'000'000'000, 1.0}, {2'000'000'000, 3'000'000'000, 1.0}});
        QCOMPARE(sped.timeMap.outputDurationNs(), qint64(2'000'000'000));

        ComposeRenderer cut;
        if (!cut.isValid())
            QSKIP("No OpenGL context available in this environment");
        cut.setTake(m_take);
        cut.setPlan(sped);
        const QSize size(320, 180);
        QVERIFY(cut.renderFrame(1'000'000'000, size));
        const QImage afterCut = cut.image();

        ComposeRenderer plain;
        plain.setTake(m_take);
        plain.setPlan(m_plan);
        QVERIFY(plain.renderFrame(2'000'000'000, size));
        QCOMPARE(afterCut, plain.image());
    }

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    std::shared_ptr<ComposeTake> m_take;
    ComposePlan m_plan;
};

QTEST_MAIN(TestComposeRender)
#include "test_compose_render.moc"
