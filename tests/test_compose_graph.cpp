#include "ComposeTakeFixture.h"

#include "app/compose/ComposeGraphController.h"

#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

class TestComposeGraph : public QObject {
    Q_OBJECT

private slots:
    void jsonRoundTrip()
    {
        ComposeGraph g;
        const int a = g.addNode(QStringLiteral("CursorIn"), {10, 20});
        const int b = g.addNode(QStringLiteral("AutoZoom"), {200, 20},
                                {{QStringLiteral("regions"),
                                  ComposeParams::regionsToVariant({{1'000'000'000, 2'000'000'000, 0.4, 0.6, 2.0, true, true}})},
                                 {QStringLiteral("maxScale"), 2.5}});
        QVERIFY(g.connectPorts(a, 0, b, 0));

        const QJsonObject json = g.toJson();
        ComposeGraph h;
        QString error;
        QVERIFY2(h.load(QJsonDocument::fromJson(QJsonDocument(json).toJson()).object(), &error), qPrintable(error));
        QCOMPARE(h.toJson(), json);
        QCOMPARE(h.nodes().size(), 2);
        QCOMPARE(h.edges().size(), 1);
        QCOMPARE(h.node(b)->params.value(QStringLiteral("maxScale")).toDouble(), 2.5);
        QVERIFY(!h.undoStack()->canUndo());
        QCOMPARE(h.addNode(QStringLiteral("Frame"), {}), 3);
    }

    void loadRejectsBadInput()
    {
        ComposeGraph g;
        g.addNode(QStringLiteral("Frame"), {});
        const QJsonObject before = g.toJson();
        QString error;
        QVERIFY(!g.load({{QStringLiteral("version"), 99}}, &error));
        QVERIFY(!g.load({{QStringLiteral("version"), 1},
                         {QStringLiteral("nodes"), QJsonArray{QJsonObject{{QStringLiteral("id"), 1}, {QStringLiteral("type"), QStringLiteral("Nope")}}}}},
                        &error));
        QCOMPARE(g.toJson(), before);
    }

    void portTypeRules()
    {
        ComposeGraph g;
        const int screen = g.addNode(QStringLiteral("ScreenIn"), {});
        const int cursor = g.addNode(QStringLiteral("CursorIn"), {});
        const int zoom = g.addNode(QStringLiteral("AutoZoom"), {});
        const int spring = g.addNode(QStringLiteral("SpringCamera"), {});
        const int frame = g.addNode(QStringLiteral("Frame"), {});
        const int exportNode = g.addNode(QStringLiteral("Export"), {});

        QVERIFY(g.canConnect(cursor, 0, zoom, 0));
        QVERIFY(!g.canConnect(screen, 0, zoom, 0));         // Video into a Cursor input
        QVERIFY(!g.canConnect(cursor, 0, frame, 0));         // Cursor into a Video input
        QVERIFY(g.canConnect(zoom, 0, spring, 0));           // CameraTrack to CameraTrack
        QVERIFY(!g.canConnect(zoom, 0, exportNode, 0));
        QVERIFY(!g.canConnect(screen, 0, screen, 0));
        QVERIFY(!g.canConnect(screen, 5, frame, 0));
        QVERIFY(!g.canConnect(screen, 0, 99, 0));
        QVERIFY(g.connectPorts(screen, 0, frame, 0));
        QVERIFY(g.connectPorts(frame, 0, exportNode, 0));
        QVERIFY(!g.canConnect(exportNode, 0, frame, 0));     // Export has no outputs

        const int frame2 = g.addNode(QStringLiteral("Frame"), {});
        QVERIFY(g.connectPorts(frame, 0, frame2, 0));
        QVERIFY(!g.canConnect(frame2, 0, frame, 0));         // would close a cycle

        const int other = g.addNode(QStringLiteral("ScreenIn"), {});
        QVERIFY(g.connectPorts(other, 0, frame, 0));         // replaces the edge into the same input
        QCOMPARE(g.edgeInto(frame, 0).value().fromNode, other);
        QCOMPARE(g.addNode(QStringLiteral("Bogus"), {}), 0);
    }

    void undoRedo()
    {
        ComposeGraph g;
        const int a = g.addNode(QStringLiteral("CursorIn"), {});
        const int b = g.addNode(QStringLiteral("AutoZoom"), {});
        QVERIFY(g.connectPorts(a, 0, b, 0));
        g.moveNode(b, {10, 10});
        g.moveNode(b, {30, 40});
        g.setParam(b, QStringLiteral("minScale"), 1.5);
        g.setParam(b, QStringLiteral("minScale"), 1.8);
        QCOMPARE(g.undoStack()->count(), 6);        // add, add, connect, merged moves, two param edits

        g.undoStack()->undo();
        QCOMPARE(g.node(b)->params.value(QStringLiteral("minScale")).toDouble(), 1.5);
        g.undoStack()->undo();
        QCOMPARE(g.node(b)->params.value(QStringLiteral("minScale")).toDouble(), 1.2);
        QCOMPARE(g.node(b)->pos, QPointF(30, 40));
        g.undoStack()->undo();
        QCOMPARE(g.node(b)->pos, QPointF(0, 0));
        g.undoStack()->undo();
        QVERIFY(g.edges().isEmpty());
        g.undoStack()->redo();
        QCOMPARE(g.edges().size(), 1);
        g.undoStack()->undo();
        g.undoStack()->undo();
        QVERIFY(!g.node(b));
        QVERIFY(g.node(a));
        g.undoStack()->redo();
        g.undoStack()->redo();
        QVERIFY(g.removeNode(a));
        QVERIFY(g.edges().isEmpty());
        g.undoStack()->undo();
        QCOMPARE(g.edges().size(), 1);
        QVERIFY(g.node(a));
    }

    void timeMapMapping()
    {
        const TimeMap map({{1'000'000'000, 3'000'000'000, 1.0},
                           {5'000'000'000, 9'000'000'000, 2.0},
                           {10'000'000'000, 11'000'000'000, 0.5}});
        QCOMPARE(map.outputDurationNs(), qint64(6'000'000'000));

        QCOMPARE(map.outputToSource(0), qint64(1'000'000'000));
        QCOMPARE(map.outputToSource(1'500'000'000), qint64(2'500'000'000));
        QCOMPARE(map.outputToSource(2'000'000'000), qint64(5'000'000'000));    // the cut is skipped
        QCOMPARE(map.outputToSource(3'000'000'000), qint64(7'000'000'000));    // 2x
        QCOMPARE(map.outputToSource(4'000'000'000), qint64(10'000'000'000));
        QCOMPARE(map.outputToSource(5'000'000'000), qint64(10'500'000'000));   // 0.5x
        QCOMPARE(map.outputToSource(99'000'000'000), qint64(11'000'000'000));
        QCOMPARE(map.speedAt(3'000'000'000), 2.0);
        QCOMPARE(map.speedAt(5'000'000'000), 0.5);

        QCOMPARE(map.sourceToOutput(2'500'000'000), qint64(1'500'000'000));
        QCOMPARE(map.sourceToOutput(4'000'000'000), qint64(2'000'000'000));    // inside a cut: next segment
        QCOMPARE(map.sourceToOutput(7'000'000'000), qint64(3'000'000'000));
        QCOMPARE(map.sourceToOutput(20'000'000'000), map.outputDurationNs());
        QVERIFY(!map.containsSource(4'000'000'000));
        QVERIFY(map.containsSource(5'000'000'000));

        for (qint64 out = 0; out < map.outputDurationNs(); out += 137'000'000)
            QVERIFY(qAbs(map.sourceToOutput(map.outputToSource(out)) - out) <= 1);

        const TimeMap messy({{5, 10, 1.0}, {0, 8, 1.0}, {20, 20, 1.0}, {30, 40, 0.0}});
        QCOMPARE(messy.segments().size(), 2);
        QCOMPARE(messy.segments().at(1).srcStartNs, qint64(8));     // overlap trimmed
        QCOMPARE(TimeMap::fromVariant(map.toVariant()), map.segments());
    }

    void defaultGraphFromTake()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(ComposeFixture::writeTake(dir.path()));

        ComposeGraphController c;
        QVERIFY(c.openTake(dir.path()));
        QVERIFY(c.isOpen());
        QStringList types;
        for (const ComposeGraph::Node &n : c.graph()->nodes())
            types << n.type;
        types.sort();
        QCOMPARE(types, QStringList({"AutoZoom", "CursorIn", "CursorRender", "Export", "Frame", "ScreenIn",
                                     "SpringCamera", "TimeMap"}));
        QCOMPARE(c.graph()->edges().size(), 10);
        QVERIFY(!c.canUndo());
        QVERIFY(c.dirty());     // a freshly built graph has not been saved yet

        QCOMPARE(c.durationNs(), qint64(3'000'000'000));
        QCOMPARE(c.plan().layers.size(), 1);
        QVERIFY(c.plan().layers.first().screen);
        QVERIFY(c.plan().cursor && c.plan().frame && c.plan().hasCamera);
        QVERIFY(c.plan().springUsesCursor);
        QCOMPARE(c.plan().exportSettings.width, ComposeFixture::kWidth);
        QVERIFY(!c.plan().regions.isEmpty());
        QVERIFY(c.plan().regions.first().startNs < 1'000'000'000);
        QVERIFY(c.plan().regions.first().endNs > 1'000'000'000);

        QVERIFY(c.save());
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("compose.json"))));
        c.closeTake();
        QVERIFY(!c.isOpen());

        QVERIFY(c.openTake(dir.path()));
        QVERIFY(!c.dirty());
        QCOMPARE(c.plan().regions.size(), c.zoomRegions().size());
    }

    void timelineEditsGoThroughUndo()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(ComposeFixture::writeTake(dir.path()));
        ComposeGraphController c;
        QVERIFY(c.openTake(dir.path()));

        QCOMPARE(c.segments().size(), 1);
        QVERIFY(c.splitAt(1'000'000'000));
        QCOMPARE(c.segments().size(), 2);
        QVERIFY(c.setSegmentSpeed(1, 2.0));
        QCOMPARE(c.durationNs(), qint64(1'000'000'000 + 1'000'000'000));
        QVERIFY(c.deleteSegment(0));
        QCOMPARE(c.durationNs(), qint64(1'000'000'000));
        QVERIFY(!c.deleteSegment(0));                                  // the last segment stays
        QCOMPARE(c.outputToSource(0), qint64(1'000'000'000));
        QVERIFY(c.setSegmentRange(0, 1'500'000'000, 2'500'000'000));
        QCOMPARE(c.outputToSource(0), qint64(1'500'000'000));
        c.undo();
        c.undo();
        c.undo();
        c.undo();
        QCOMPARE(c.segments().size(), 1);
        QCOMPARE(c.durationNs(), qint64(3'000'000'000));

        QVERIFY(!c.canUndo());
        const int region = 0;
        QVERIFY(!c.zoomRegions().isEmpty());
        QVERIFY(c.updateZoomRegion(region, {{QStringLiteral("scale"), 2.2}}));
        QVERIFY(c.zoomRegions().at(region).toMap().value(QStringLiteral("edited")).toBool());
        c.undo();
        QVERIFY(!c.zoomRegions().at(region).toMap().value(QStringLiteral("edited")).toBool());
    }

    void regeneratePreservesEditedRegions()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(ComposeFixture::writeTake(dir.path()));
        ComposeGraphController c;
        QVERIFY(c.openTake(dir.path()));

        const int zoomNode = c.graph()->firstOfType(QStringLiteral("AutoZoom"))->id;
        QVERIFY(c.updateZoomRegion(0, {{QStringLiteral("scale"), 2.7}, {QStringLiteral("cx"), 0.9}}));
        const QVariantMap edited = c.zoomRegions().at(0).toMap();

        QVERIFY(c.setParam(zoomNode, QStringLiteral("maxScale"), 1.5));
        c.runAction(zoomNode, QStringLiteral("regenerate"));
        const QVariantList after = c.zoomRegions();
        QVERIFY(!after.isEmpty());
        bool kept = false;
        for (const QVariant &v : after)
            kept = kept || v.toMap() == edited;
        QVERIFY2(kept, "the edited region must survive a regenerate");


        ComposeGraphController fresh;
        QVERIFY(fresh.openTake(dir.path()));
        const int freshNode = fresh.graph()->firstOfType(QStringLiteral("AutoZoom"))->id;
        const double before = fresh.zoomRegions().at(0).toMap().value(QStringLiteral("scale")).toDouble();
        QVERIFY(fresh.setParam(freshNode, QStringLiteral("minScale"), 1.1));
        QVERIFY(fresh.setParam(freshNode, QStringLiteral("maxScale"), 1.1));
        QVERIFY(fresh.runAction(freshNode, QStringLiteral("regenerate")));
        const QVariantMap regenerated = fresh.zoomRegions().at(0).toMap();
        QVERIFY(regenerated.value(QStringLiteral("scale")).toDouble() <= 1.1 + 1e-9);
        QVERIFY(regenerated.value(QStringLiteral("scale")).toDouble() < before);
        QVERIFY(!regenerated.value(QStringLiteral("edited")).toBool());
        QVERIFY(!fresh.setParam(freshNode, QStringLiteral("regenerate"), 1));
        QVERIFY(!c.setParam(zoomNode, QStringLiteral("nope"), 1));
    }

    void playbackAdvancesAndStopsAtEnd()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(ComposeFixture::writeTake(dir.path()));
        ComposeGraphController c;
        QVERIFY(c.openTake(dir.path()));
        c.seek(2'900'000'000);
        QSignalSpy spy(&c, &ComposeGraphController::playingChanged);
        c.play();
        QVERIFY(c.playing());
        QTRY_VERIFY_WITH_TIMEOUT(!c.playing(), 2000);
        QCOMPARE(c.currentTimeNs(), c.durationNs());
        c.seek(-5);
        QCOMPARE(c.currentTimeNs(), qint64(0));
    }
};

QTEST_MAIN(TestComposeGraph)
#include "test_compose_graph.moc"
