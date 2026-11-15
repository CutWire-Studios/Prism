#include "app/compose/ComposePlan.h"

#include "app/take/JsonlLog.h"
#include "app/take/TakeStore.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

namespace {

QString logPath(const ComposeTake &take, TakeStream::Role role, const QString &fallback)
{
    for (const TakeStream &s : take.manifest.streams) {
        if (s.role == role && !s.file.isEmpty())
            return take.streamPath(s);
    }
    return QDir(take.dir).filePath(fallback);
}

QColor colorOf(const QVariantMap &p, const char *key, const QColor &fallback)
{
    const QColor c(p.value(QLatin1String(key)).toString());
    return c.isValid() ? c : fallback;
}

QList<ZoomRegion> withoutOverlaps(QList<ZoomRegion> generated, QList<ZoomRegion> manual)
{
    const auto byStart = [](const ZoomRegion &a, const ZoomRegion &b) { return a.startNs < b.startNs; };
    std::stable_sort(manual.begin(), manual.end(), byStart);
    QList<ZoomRegion> out;
    qint64 manualEnd = std::numeric_limits<qint64>::min();
    for (ZoomRegion &m : manual) {
        m.startNs = std::max(m.startNs, manualEnd);
        if (m.endNs <= m.startNs)
            continue;
        manualEnd = m.endNs;
        out << m;
    }
    for (ZoomRegion r : generated) {
        for (const ZoomRegion &m : std::as_const(out)) {
            if (m.endNs <= r.startNs || m.startNs >= r.endNs)
                continue;
            if (r.startNs < m.startNs)
                r.endNs = m.startNs;
            else
                r.startNs = m.endNs;
        }
        if (r.endNs > r.startNs)
            out << r;
    }
    std::stable_sort(out.begin(), out.end(), byStart);
    qint64 cursor = std::numeric_limits<qint64>::min();
    for (ZoomRegion &r : out) {
        r.startNs = std::max(r.startNs, cursor);
        cursor = std::max(cursor, r.endNs);
    }
    out.removeIf([](const ZoomRegion &r) { return r.endNs <= r.startNs; });
    return out;
}

struct Resolver {
    const ComposeGraph &graph;
    ComposePlan &plan;
    int cameraNode = 0;
    int timeMapNode = 0;

    void video(int nodeId, int depth = 0)
    {
        const ComposeGraph::Node *n = graph.node(nodeId);
        if (!n || depth > 32)
            return;
        const auto upstream = [&](int port) {
            if (const auto e = graph.edgeInto(nodeId, port))
                video(e->fromNode, depth + 1);
        };
        const auto camera = [&](int port) {
            if (!cameraNode) {
                if (const auto e = graph.edgeInto(nodeId, port))
                    cameraNode = e->fromNode;
            }
        };
        if (n->type == QLatin1String("ScreenIn")) {
            plan.layers << ComposePlan::Layer{true, n->params.value(QStringLiteral("streamId")).toString()};
        } else if (n->type == QLatin1String("SourceIn")) {
            plan.layers << ComposePlan::Layer{false, n->params.value(QStringLiteral("streamId")).toString()};
        } else if (n->type == QLatin1String("CursorRender")) {
            if (!plan.cursor) {
                const QVariantMap &p = n->params;
                CursorStyle c;
                c.shape = p.value(QStringLiteral("shape"), c.shape).toString();
                c.size = p.value(QStringLiteral("size"), c.size).toDouble();
                c.smoothingMs = p.value(QStringLiteral("smoothingMs"), c.smoothingMs).toDouble();
                c.idleFade = p.value(QStringLiteral("idleFade"), c.idleFade).toBool();
                c.idleSeconds = p.value(QStringLiteral("idleSeconds"), c.idleSeconds).toDouble();
                c.rippleStyle = p.value(QStringLiteral("rippleStyle"), c.rippleStyle).toString();
                c.rippleColor = colorOf(p, "rippleColor", c.rippleColor);
                c.rippleDurationMs = p.value(QStringLiteral("rippleDurationMs"), c.rippleDurationMs).toDouble();
                plan.cursor = c;
            }
            camera(2);
            upstream(0);
        } else if (n->type == QLatin1String("Frame")) {
            if (!plan.frame) {
                const QVariantMap &p = n->params;
                FrameStyle f;
                f.background = p.value(QStringLiteral("background"), f.background).toString();
                f.color = colorOf(p, "color", f.color);
                f.color2 = colorOf(p, "color2", f.color2);
                f.gradientAngle = p.value(QStringLiteral("gradientAngle"), f.gradientAngle).toDouble();
                f.imagePath = p.value(QStringLiteral("imagePath")).toString();
                f.padding = p.value(QStringLiteral("padding"), f.padding).toDouble();
                f.cornerRadius = p.value(QStringLiteral("cornerRadius"), f.cornerRadius).toDouble();
                f.shadowSize = p.value(QStringLiteral("shadowSize"), f.shadowSize).toDouble();
                f.shadowOpacity = p.value(QStringLiteral("shadowOpacity"), f.shadowOpacity).toDouble();
                f.borderWidth = p.value(QStringLiteral("borderWidth"), f.borderWidth).toDouble();
                f.borderColor = colorOf(p, "borderColor", f.borderColor);
                plan.frame = f;
            }
            camera(1);
            upstream(0);
        } else if (n->type == QLatin1String("PipPlace")) {
            const qsizetype before = plan.layers.size();
            camera(1);
            upstream(0);
            if (plan.layers.size() > before && !plan.layers.last().screen)
                plan.layers.last().pip = PipPlacement::fromParams(n->params);
        } else if (n->type == QLatin1String("KeystrokeOverlay")) {
            if (!plan.keystrokes && n->params.value(QStringLiteral("enabled")).toBool())
                plan.keystrokes = KeystrokeOverlay::fromParams(n->params);
            upstream(0);
        } else if (n->type == QLatin1String("TimeMap")) {
            if (!timeMapNode)
                timeMapNode = n->id;
            upstream(0);
        } else if (n->type == QLatin1String("Layer")) {
            for (int port = 0; port < 4; ++port)
                upstream(port);
        }
    }

    void resolveAudio(const ComposeGraph::Node &exportNode)
    {
        const auto e = graph.edgeInto(exportNode.id, 1);
        const ComposeGraph::Node *n = e ? graph.node(e->fromNode) : nullptr;
        if (!n)
            return;
        const auto streamOf = [](const ComposeGraph::Node &audioIn) {
            return audioIn.params.value(QStringLiteral("streamId")).toString();
        };
        if (n->type == QLatin1String("AudioIn")) {
            plan.audio.inputs << AudioMixInput{streamOf(*n), 0, false};
        } else if (n->type == QLatin1String("AudioMix")) {
            const QVariantMap &p = n->params;
            for (int port = 0; port < 4; ++port) {
                const auto in = graph.edgeInto(n->id, port);
                const ComposeGraph::Node *src = in ? graph.node(in->fromNode) : nullptr;
                if (!src || src->type != QLatin1String("AudioIn"))
                    continue;
                plan.audio.inputs << AudioMixInput{streamOf(*src),
                                                   p.value(QStringLiteral("gain%1").arg(port + 1)).toDouble(),
                                                   p.value(QStringLiteral("mute%1").arg(port + 1)).toBool()};
            }
            plan.audio.duck = p.value(QStringLiteral("ducking")).toBool();
            plan.audio.duckAmountDb = p.value(QStringLiteral("duckAmountDb"), plan.audio.duckAmountDb).toDouble();
            plan.audio.duckAttackMs = p.value(QStringLiteral("duckAttackMs"), plan.audio.duckAttackMs).toDouble();
            plan.audio.duckReleaseMs = p.value(QStringLiteral("duckReleaseMs"), plan.audio.duckReleaseMs).toDouble();
        }
    }

    void resolveCamera()
    {
        const ComposeGraph::Node *cam = graph.node(cameraNode);
        if (!cam)
            return;
        plan.hasCamera = true;
        QList<ZoomRegion> manual;
        const ComposeGraph::Node *zoom = cam;
        if (cam->type == QLatin1String("SpringCamera")) {
            const QVariantMap &p = cam->params;
            plan.spring.positionResponseS = p.value(QStringLiteral("positionResponseS"), plan.spring.positionResponseS).toDouble();
            plan.spring.scaleResponseS = p.value(QStringLiteral("scaleResponseS"), plan.spring.scaleResponseS).toDouble();
            plan.spring.safeZone = p.value(QStringLiteral("safeZone"), plan.spring.safeZone).toDouble();
            for (const QVariant &v : p.value(QStringLiteral("keyframes")).toList()) {
                const QVariantMap k = v.toMap();
                ZoomRegion r;
                r.startNs = k.value(QStringLiteral("tNs")).toLongLong();
                r.endNs = r.startNs + k.value(QStringLiteral("durationNs"), 1'200'000'000).toLongLong();
                r.cx = k.value(QStringLiteral("cx"), 0.5).toDouble();
                r.cy = k.value(QStringLiteral("cy"), 0.5).toDouble();
                r.scale = k.value(QStringLiteral("scale"), 1.0).toDouble();
                r.locked = r.edited = true;
                manual << r;
            }
            zoom = nullptr;
            if (const auto e = graph.edgeInto(cam->id, 0))
                zoom = graph.node(e->fromNode);
            plan.springUsesCursor = graph.edgeInto(cam->id, 1).has_value();
        }
        QList<ZoomRegion> generated;
        if (zoom && zoom->type == QLatin1String("AutoZoom"))
            generated = ComposeParams::regionsFromVariant(zoom->params.value(QStringLiteral("regions")).toList());
        plan.regions = withoutOverlaps(generated, manual);
    }
};

}

namespace ComposeParams {

AutoZoomParams autoZoom(const QVariantMap &p)
{
    AutoZoomParams a;
    const auto ns = [&p](const char *key, qint64 def) {
        const QVariant v = p.value(QLatin1String(key));
        return v.isValid() ? qint64(v.toDouble() * 1e6) : def;
    };
    a.clusterRadius = p.value(QStringLiteral("clusterRadius"), a.clusterRadius).toDouble();
    a.clusterGapNs = ns("clusterGapMs", a.clusterGapNs);
    a.leadNs = ns("leadMs", a.leadNs);
    a.holdNs = ns("holdMs", a.holdNs);
    a.minScale = p.value(QStringLiteral("minScale"), a.minScale).toDouble();
    a.maxScale = p.value(QStringLiteral("maxScale"), a.maxScale).toDouble();
    a.margin = p.value(QStringLiteral("margin"), a.margin).toDouble();
    a.mergeGapNs = ns("mergeGapMs", a.mergeGapNs);
    a.includeHovers = p.value(QStringLiteral("includeHovers"), a.includeHovers).toBool();
    a.dwellSpeed = p.value(QStringLiteral("dwellSpeed"), a.dwellSpeed).toDouble();
    a.dwellMinNs = ns("dwellMinMs", a.dwellMinNs);
    a.minClicks = p.value(QStringLiteral("minClicks"), a.minClicks).toInt();
    return a;
}

QVariantList regionsToVariant(const QList<ZoomRegion> &regions)
{
    QVariantList out;
    for (const ZoomRegion &r : regions)
        out << QVariantMap{{QStringLiteral("startNs"), r.startNs}, {QStringLiteral("endNs"), r.endNs},
                           {QStringLiteral("cx"), r.cx}, {QStringLiteral("cy"), r.cy},
                           {QStringLiteral("scale"), r.scale}, {QStringLiteral("locked"), r.locked},
                           {QStringLiteral("edited"), r.edited}};
    return out;
}

QList<ZoomRegion> regionsFromVariant(const QVariantList &list)
{
    QList<ZoomRegion> out;
    for (const QVariant &v : list) {
        const QVariantMap m = v.toMap();
        ZoomRegion r;
        r.startNs = m.value(QStringLiteral("startNs")).toLongLong();
        r.endNs = m.value(QStringLiteral("endNs")).toLongLong();
        r.cx = m.value(QStringLiteral("cx"), 0.5).toDouble();
        r.cy = m.value(QStringLiteral("cy"), 0.5).toDouble();
        r.scale = m.value(QStringLiteral("scale"), 1.0).toDouble();
        r.locked = m.value(QStringLiteral("locked")).toBool();
        r.edited = m.value(QStringLiteral("edited")).toBool();
        out << r;
    }
    return out;
}

}

std::optional<ComposeTake> ComposeTake::load(const QString &dir, QString *error)
{
    auto manifest = TakeStore::load(dir, error);
    if (!manifest)
        return std::nullopt;
    ComposeTake take;
    take.dir = dir;
    take.manifest = *manifest;

    QVector<CursorEvent> events;
    for (const QJsonObject &o : JsonlReader::readAll(logPath(take, TakeStream::Cursor, QStringLiteral("cursor.jsonl"))))
        events << CursorEvent::fromJson(o);
    std::stable_sort(events.begin(), events.end(),
                     [](const CursorEvent &a, const CursorEvent &b) { return a.tNs < b.tNs; });
    take.cursor = CursorTrack(events);

    for (const QJsonObject &o : JsonlReader::readAll(logPath(take, TakeStream::Keys, QStringLiteral("keys.jsonl"))))
        take.keys << KeyEvent::fromJson(o);
    return take;
}

const TakeStream *ComposeTake::screen() const
{
    for (const TakeStream &s : manifest.streams) {
        if (s.role == TakeStream::Screen)
            return &s;
    }
    return nullptr;
}

QString ComposeTake::streamPath(const TakeStream &stream) const
{
    return QDir(dir).filePath(stream.file);
}

qint64 ComposeTake::startNs() const
{
    const TakeStream *s = screen();
    return s ? s->t0Ns : 0;
}

qint64 ComposeTake::endNs() const
{
    const TakeStream *s = screen();
    return s ? s->t0Ns + s->durationNs : 0;
}

ComposePlan ComposePlan::fromGraph(const ComposeGraph &graph, const ComposeTake &take)
{
    ComposePlan plan;
    const ComposeGraph::Node *exportNode = graph.firstOfType(QStringLiteral("Export"));
    if (!exportNode)
        return plan;

    const QVariantMap &ep = exportNode->params;
    plan.exportSettings.format = ep.value(QStringLiteral("format"), plan.exportSettings.format).toString();
    plan.exportSettings.width = ep.value(QStringLiteral("width"), plan.exportSettings.width).toInt();
    plan.exportSettings.height = ep.value(QStringLiteral("height"), plan.exportSettings.height).toInt();
    plan.exportSettings.fps = ep.value(QStringLiteral("fps"), plan.exportSettings.fps).toInt();
    plan.exportSettings.codec = ep.value(QStringLiteral("codec"), plan.exportSettings.codec).toString();
    plan.exportSettings.deterministic = ep.value(QStringLiteral("deterministic"), false).toBool();
    plan.exportSettings.gifDither = ep.value(QStringLiteral("gifDither"), plan.exportSettings.gifDither).toString();
    plan.exportSettings.gifLoop = ep.value(QStringLiteral("gifLoop"), true).toBool();

    Resolver r{graph, plan};
    if (const auto e = graph.edgeInto(exportNode->id, 0))
        r.video(e->fromNode);
    r.resolveCamera();
    r.resolveAudio(*exportNode);

    const ComposeGraph::Node *tm = graph.node(r.timeMapNode);
    if (!tm)
        tm = graph.firstOfType(QStringLiteral("TimeMap"));
    if (tm)
        plan.timeMap = TimeMap(TimeMap::fromVariant(tm->params.value(QStringLiteral("segments")).toList()));
    if (plan.timeMap.isEmpty())
        plan.timeMap = TimeMap::wholeTake(take.startNs(), take.endNs());
    return plan;
}

namespace ComposeDefaults {

QList<ZoomRegion> regenerateZoom(const ComposeGraph &graph, const ComposeTake &take, int autoZoomNode)
{
    const ComposeGraph::Node *n = graph.node(autoZoomNode);
    if (!n)
        return {};
    return AutoZoom::generate(take.cursor, ComposeParams::autoZoom(n->params),
                              ComposeParams::regionsFromVariant(n->params.value(QStringLiteral("regions")).toList()));
}

void buildGraph(ComposeGraph &graph, const ComposeTake &take)
{
    graph.clear();
    const TakeStream *screen = take.screen();

    const auto add = [&graph](const char *type, double x, double y, const QVariantMap &params = {}) {
        return graph.addNode(QLatin1String(type), QPointF(x, y), params);
    };
    QVariantMap exportParams;
    if (screen) {
        exportParams.insert(QStringLiteral("width"), std::max(16, screen->w & ~1));
        exportParams.insert(QStringLiteral("height"), std::max(16, screen->h & ~1));
        if (screen->fps >= 1)
            exportParams.insert(QStringLiteral("fps"), std::clamp(int(std::lround(screen->fps)), 1, 120));
    }

    const int screenIn = add("ScreenIn", 0, 0, {{QStringLiteral("streamId"), screen ? screen->id : QString()}});
    const int cursorIn = add("CursorIn", 0, 220);
    const int zoom = add("AutoZoom", 260, 220);
    const int spring = add("SpringCamera", 520, 220);
    const int cursor = add("CursorRender", 780, 0);
    const int frame = add("Frame", 1040, 0);

    graph.connectPorts(screenIn, 0, cursor, 0);
    graph.connectPorts(cursorIn, 0, zoom, 0);
    graph.connectPorts(cursorIn, 0, spring, 1);
    graph.connectPorts(cursorIn, 0, cursor, 1);
    graph.connectPorts(zoom, 0, spring, 0);
    graph.connectPorts(spring, 0, cursor, 2);
    graph.connectPorts(spring, 0, frame, 1);
    graph.connectPorts(cursor, 0, frame, 0);

    struct Pip {
        const TakeStream *stream;
        QVariantMap params;
        int z;
    };
    QList<Pip> pips;
    for (const TakeStream &s : take.manifest.streams) {
        if (s.role != TakeStream::Source || pips.size() >= 3)
            continue;
        Pip pip{&s, {}, int(pips.size()) + 1};
        for (const QVariant &v : take.manifest.layout) {
            const QVariantMap entry = v.toMap();
            if (entry.value(QStringLiteral("streamId")).toString() != s.id)
                continue;
            for (const char *key : {"x", "y", "w", "h"})
                pip.params.insert(QLatin1String(key), entry.value(QLatin1String(key)).toDouble());
            pip.params.insert(QStringLiteral("shape"),
                              entry.value(QStringLiteral("shape"), QStringLiteral("rounded")).toString());
            pip.z = entry.value(QStringLiteral("z"), pip.z).toInt();
        }
        pips << pip;
    }
    std::stable_sort(pips.begin(), pips.end(), [](const Pip &a, const Pip &b) { return a.z < b.z; });

    int top = frame;
    if (!pips.isEmpty()) {
        const int layer = add("Layer", 1300, 0);
        graph.connectPorts(frame, 0, layer, 0);
        for (int i = 0; i < pips.size(); ++i) {
            const int src = add("SourceIn", 780, 440 + i * 150, {{QStringLiteral("streamId"), pips[i].stream->id}});
            const int pip = add("PipPlace", 1040, 440 + i * 150, pips[i].params);
            graph.connectPorts(src, 0, pip, 0);
            graph.connectPorts(spring, 0, pip, 1);
            graph.connectPorts(pip, 0, layer, i + 1);
        }
        top = layer;
    }
    const bool hasKeys = std::any_of(take.manifest.streams.begin(), take.manifest.streams.end(),
                                     [](const TakeStream &s) { return s.role == TakeStream::Keys; });
    if (hasKeys) {
        const int keysIn = add("KeysIn", 1300, 220);
        const int overlay = add("KeystrokeOverlay", 1560, 220, {{QStringLiteral("enabled"), false}});
        graph.connectPorts(top, 0, overlay, 0);
        graph.connectPorts(keysIn, 0, overlay, 1);
        top = overlay;
    }
    const int timeMap = add("TimeMap", 1820, 0,
                            {{QStringLiteral("segments"),
                              TimeMap::wholeTake(take.startNs(), take.endNs()).toVariant()}});
    const int exportNode = add("Export", 2080, 0, exportParams);
    graph.connectPorts(top, 0, timeMap, 0);
    graph.connectPorts(timeMap, 0, exportNode, 0);

    QList<const TakeStream *> stems;
    for (const TakeStream &s : take.manifest.streams) {
        if ((s.role == TakeStream::Mic || s.role == TakeStream::System) && stems.size() < 4)
            stems << &s;
    }
    if (!stems.isEmpty()) {
        const bool both = stems.size() > 1 && stems.first()->role != stems.last()->role;
        const int mix = add("AudioMix", 1820, 220, {{QStringLiteral("ducking"), both}});
        for (int i = 0; i < stems.size(); ++i) {
            const int in = add("AudioIn", 1560, 440 + i * 110, {{QStringLiteral("streamId"), stems[i]->id}});
            graph.connectPorts(in, 0, mix, i);
        }
        graph.connectPorts(mix, 0, exportNode, 1);
    }

    graph.setParamSilently(zoom, QStringLiteral("regions"),
                           ComposeParams::regionsToVariant(regenerateZoom(graph, take, zoom)));
    graph.undoStack()->clear();
}

}
