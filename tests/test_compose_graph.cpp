#include "ComposeTakeFixture.h"

#include "app/compose/ComposeGraphController.h"
#include "app/compose/ComposeRenderer.h"
#include "app/compose/ExportQueue.h"
#include "app/compose/KeystrokeOverlay.h"
#include "app/compose/PipPlacement.h"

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

    void defaultGraphHasPipsAudioAndKeys()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(ComposeFixture::writeFullTake(dir.path()));
        ComposeGraphController c;
        QVERIFY(c.openTake(dir.path()));

        QMap<QString, int> count;
        for (const ComposeGraph::Node &n : c.graph()->nodes())
            ++count[n.type];
        QCOMPARE(count.value(QStringLiteral("PipPlace")), 1);
        QCOMPARE(count.value(QStringLiteral("SourceIn")), 1);
        QCOMPARE(count.value(QStringLiteral("AudioIn")), 2);
        QCOMPARE(count.value(QStringLiteral("AudioMix")), 1);
        QCOMPARE(count.value(QStringLiteral("KeystrokeOverlay")), 1);
        QCOMPARE(count.value(QStringLiteral("Layer")), 1);

        const ComposePlan &plan = c.plan();
        QCOMPARE(plan.layers.size(), 2);
        QVERIFY(plan.layers.at(0).screen && !plan.layers.at(0).pip);
        QVERIFY(!plan.layers.at(1).screen && plan.layers.at(1).pip);
        const PipStyle &pip = *plan.layers.at(1).pip;
        QCOMPARE(pip.rect, QRectF(0.6, 0.55, 0.3, 0.4));
        QCOMPARE(pip.shape, QStringLiteral("circle"));
        QVERIFY(!plan.keystrokes);      // off until the node is enabled
        QCOMPARE(plan.audio.inputs.size(), 2);
        QVERIFY(plan.audio.duck);

        int overlay = 0;
        for (const ComposeGraph::Node &n : c.graph()->nodes()) {
            if (n.type == QLatin1String("KeystrokeOverlay"))
                overlay = n.id;
        }
        QVERIFY(c.setParam(overlay, QStringLiteral("enabled"), true));
        QVERIFY(c.plan().keystrokes);
        QVERIFY(c.setParam(c.graph()->firstOfType(QStringLiteral("AudioMix"))->id, QStringLiteral("mute2"), true));
        QVERIFY(c.plan().audio.inputs.at(1).mute);
    }

    void pipPlacementIsAPureFunction()
    {
        PipStyle s;
        s.rect = QRectF(0.7, 0.7, 0.25, 0.25);
        s.shape = QStringLiteral("rounded");
        const QSizeF canvas(1600, 900);

        const QRectF plain = PipPlacement::rectAt(s, 0, 1.0, 16.0 / 9.0, canvas);
        QCOMPARE(plain, PipPlacement::rectAt(s, 123456, 1.0, 16.0 / 9.0, canvas));
        QVERIFY(std::abs(plain.width() / plain.height() - 16.0 / 9.0) < 1e-9);
        QVERIFY(plain.right() <= 0.95 * 1600 + 1e-6);

        s.shape = QStringLiteral("circle");
        const QRectF circle = PipPlacement::rectAt(s, 0, 1.0, 16.0 / 9.0, canvas);
        QCOMPARE(circle.width(), circle.height());

        s.snap = QStringLiteral("tl");
        s.margin = 0.05;
        const QRectF snapped = PipPlacement::rectAt(s, 0, 1.0, 1.0, canvas);
        QVERIFY(std::abs(snapped.left() - 45) < 1e-9 && std::abs(snapped.top() - 45) < 1e-9);
        s.snap = QStringLiteral("br");
        const QRectF corner = PipPlacement::rectAt(s, 0, 1.0, 1.0, canvas);
        QVERIFY(std::abs(corner.right() - (1600 - 45)) < 1e-9 && std::abs(corner.bottom() - (900 - 45)) < 1e-9);

        s.snap = QStringLiteral("none");
        s.sizeScale = 2.0;
        QVERIFY(PipPlacement::rectAt(s, 0, 1.0, 1.0, canvas).width() > circle.width() * 1.9);
        s.sizeScale = 1.0;
        s.reactToZoom = true;
        QVERIFY(PipPlacement::rectAt(s, 0, 3.0, 1.0, canvas).width() < PipPlacement::rectAt(s, 0, 1.0, 1.0, canvas).width());

        s.reactToZoom = false;
        s.keyframes = {{1'000'000'000, QRectF(0.1, 0.1, 0.2, 0.2)}, {3'000'000'000, QRectF(0.5, 0.5, 0.2, 0.2)}};
        QCOMPARE(PipPlacement::rectAt(s, 0, 1.0, 1.0, canvas).center(), PipPlacement::rectAt(s, 1'000'000'000, 1.0, 1.0, canvas).center());
        const QPointF mid = PipPlacement::rectAt(s, 2'000'000'000, 1.0, 1.0, canvas).center();
        QVERIFY(std::abs(mid.x() - 0.4 * 1600) < 1e-6 && std::abs(mid.y() - 0.4 * 900) < 1e-6);
        QCOMPARE(PipPlacement::rectAt(s, 9'000'000'000, 1.0, 1.0, canvas).center(), QPointF(0.6 * 1600, 0.6 * 900));
    }

    void keystrokeShortcutFilterAndGrouping()
    {
        const auto key = [](qint64 ms, int k, int mods, const QString &text, bool down = true) {
            return KeyEvent{ms * 1'000'000, down, k, mods, text};
        };
        QVector<KeyEvent> keys = {
            key(100, Qt::Key_Control, Qt::ControlModifier, {}),
            key(200, Qt::Key_S, Qt::ControlModifier | Qt::ShiftModifier, {}),
            key(250, Qt::Key_S, Qt::ControlModifier | Qt::ShiftModifier, {}, false),
            key(300, Qt::Key_Shift, Qt::ShiftModifier, {}),
            key(400, Qt::Key_A, Qt::ShiftModifier, QStringLiteral("A")),
            key(5000, Qt::Key_H, 0, QStringLiteral("h")),
            key(5200, Qt::Key_I, 0, QStringLiteral("i")),
            key(5400, Qt::Key_Exclam, 0, QStringLiteral("!")),
            key(5500, Qt::Key_Backspace, 0, {}),
            key(5700, Qt::Key_Space, 0, QStringLiteral(" ")),
            key(5900, Qt::Key_Y, 0, QStringLiteral("y")),
            key(7500, Qt::Key_Z, 0, QStringLiteral("z")),
        };
        QVERIFY(KeystrokeOverlay::isShortcut(keys[1]));
        QVERIFY(!KeystrokeOverlay::isShortcut(keys[0]));    // a lone modifier
        QVERIFY(!KeystrokeOverlay::isShortcut(keys[2]));    // key release
        QVERIFY(!KeystrokeOverlay::isShortcut(keys[4]));    // Shift alone is typing
        QVERIFY(KeystrokeOverlay::isPrintable(keys[4]));
        QVERIFY(!KeystrokeOverlay::isPrintable(keys[1]));
        QCOMPARE(KeystrokeOverlay::comboText(keys[1]), QStringLiteral("Ctrl+Shift+S"));

        KeystrokeStyle shortcuts;
        const auto only = KeystrokeOverlay::buildSpans(keys, shortcuts);
        QCOMPARE(only.size(), 1);
        QCOMPARE(only.first().states, QStringList{QStringLiteral("Ctrl+Shift+S")});
        QCOMPARE(KeystrokeOverlay::labelsAt(only, shortcuts, 150'000'000).size(), 0);
        const auto shown = KeystrokeOverlay::labelsAt(only, shortcuts, 1'000'000'000);
        QCOMPARE(shown.size(), 1);
        QCOMPARE(shown.first().alpha, 1.0);
        const auto fading = KeystrokeOverlay::labelsAt(only, shortcuts, 200'000'000 + 1'500'000'000 - 100'000'000);
        QCOMPARE(fading.size(), 1);
        QVERIFY(fading.first().alpha > 0 && fading.first().alpha < 1);
        QCOMPARE(KeystrokeOverlay::labelsAt(only, shortcuts, 1'800'000'000).size(), 0);

        KeystrokeStyle typing;
        typing.mode = QStringLiteral("typing");
        const auto words = KeystrokeOverlay::buildSpans(keys, typing);
        QStringList finals;
        for (const KeystrokeSpan &s : words)
            finals << s.states.last();
        QCOMPARE(finals, QStringList({QStringLiteral("Ctrl+Shift+S"), QStringLiteral("A"), QStringLiteral("hi"),
                                      QStringLiteral("y"), QStringLiteral("z")}));
        const KeystrokeSpan &hi = words.at(2);
        QCOMPARE(hi.states, QStringList({QStringLiteral("h"), QStringLiteral("hi"), QStringLiteral("hi!"), QStringLiteral("hi")}));
        QCOMPARE(KeystrokeOverlay::labelsAt(words, typing, 5'300'000'000).first().text, QStringLiteral("hi"));
        QCOMPARE(KeystrokeOverlay::labelsAt(words, typing, 5'450'000'000).first().text, QStringLiteral("hi!"));
        QCOMPARE(KeystrokeOverlay::labelsAt(words, typing, 5'450'000'000, 1).size(), 1);
        QCOMPARE(KeystrokeOverlay::labelsAt(words, typing, 5'450'000'000), KeystrokeOverlay::labelsAt(words, typing, 5'450'000'000));
    }

    void exportQueueRunsAJob()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(ComposeFixture::writeFullTake(dir.path()));
        ComposeGraphController c;
        QVERIFY(c.openTake(dir.path()));
        // isValid() on the surface is not enough: it comes back valid on a machine with no GL and
        // the export then fails frame by frame. ComposeRenderer::isValid() creates the context.
        auto offscreen = ComposeRenderer::createSurface();
        ComposeRenderer probe;
        probe.useSurface(offscreen.get());
        if (!offscreen->isValid() || !probe.isValid())
            QSKIP("No OpenGL context available in this environment");

        ExportQueue queue;
        QVERIFY(!queue.enqueueFrom(nullptr, QString()));
        const QString out = dir.filePath(QStringLiteral("exports/clip"));
        QVERIFY(queue.enqueueFrom(&c, out));
        QCOMPARE(queue.rowCount(), 1);
        QVERIFY(queue.busy());
        QCOMPARE(queue.data(queue.index(0), ExportQueue::PathRole).toString(), out + QStringLiteral(".mp4"));
        QTRY_COMPARE_WITH_TIMEOUT(queue.data(queue.index(0), ExportQueue::StateRole).toString(), QStringLiteral("done"), 60000);
        QVERIFY(QFileInfo(out + QStringLiteral(".mp4")).size() > 0);
        QVERIFY(!queue.busy());
        queue.clearFinished();
        QCOMPARE(queue.rowCount(), 0);
    }
};

QTEST_MAIN(TestComposeGraph)
#include "test_compose_graph.moc"