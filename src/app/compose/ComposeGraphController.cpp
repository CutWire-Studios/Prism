#include "app/compose/ComposeGraphController.h"

#include "core/platform/ErrorReporter.h"

#include "core/media/AudioDecoder.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QMutex>
#include <QMutexLocker>
#include <QPointer>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QSaveFile>
#include <QThread>

#include <algorithm>
#include <cmath>

namespace {

constexpr qint64 kMinSegmentNs = 100'000'000;
constexpr qint64 kMinZoomNs = 200'000'000;
constexpr double kPeakWindowS = 0.05;
constexpr int kThumbCount = 12;
const QString kComposeFile = QStringLiteral("compose.json");

QVariantMap portMap(const ComposePortSpec &p)
{
    return {{QStringLiteral("name"), p.name}, {QStringLiteral("type"), composePortTypeName(p.type)}};
}

}

struct ComposeThumbState {
    QMutex mutex;
    QString path;
    double fps = 30;
    qint64 durationNs = 0;
    std::unique_ptr<FrameSource> source;
};

namespace {

/// image://composethumb/<index>: the screen at index / kThumbCount of the take.
class ThumbProvider : public QQuickImageProvider {
public:
    explicit ThumbProvider(std::shared_ptr<ComposeThumbState> state)
        : QQuickImageProvider(QQuickImageProvider::Image)
        , m_state(std::move(state))
    {
    }

    QImage requestImage(const QString &id, QSize *size, const QSize &requested) override
    {
        QMutexLocker lock(&m_state->mutex);
        if (m_state->path.isEmpty())
            return {};
        if (!m_state->source) {
            auto source = std::make_unique<FrameSource>();
            if (!source->open(m_state->path, m_state->fps))
                return {};
            m_state->source = std::move(source);
        }
        const int index = std::clamp(id.section(QLatin1Char('?'), 0, 0).toInt(), 0, kThumbCount - 1);
        QImage frame = m_state->source->frameAt(m_state->durationNs * index / kThumbCount);
        if (frame.isNull())
            return {};
        frame = frame.scaled(requested.isValid() ? requested : QSize(160, 90), Qt::KeepAspectRatio,
                             Qt::SmoothTransformation);
        if (size)
            *size = frame.size();
        return frame;
    }

private:
    std::shared_ptr<ComposeThumbState> m_state;
};

}

ComposeGraphController::ComposeGraphController(QObject *parent)
    : QObject(parent)
    , m_thumbs(std::make_shared<ComposeThumbState>())
{
    m_timer.setInterval(16);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &ComposeGraphController::tick);
    m_autosave.setSingleShot(true);
    m_autosave.setInterval(1000);
    connect(&m_autosave, &QTimer::timeout, this, [this] { save(); });
    connect(&m_audio, &AudioPreview::deviceLost, this, &ComposeGraphController::onAudioDeviceLost);
    connect(&m_graph, &ComposeGraph::changed, this, &ComposeGraphController::onGraphChanged);
    connect(m_graph.undoStack(), &QUndoStack::canUndoChanged, this, &ComposeGraphController::undoChanged);
    connect(m_graph.undoStack(), &QUndoStack::canRedoChanged, this, &ComposeGraphController::undoChanged);
}

ComposeGraphController::~ComposeGraphController()
{
    for (QThread *t : std::as_const(m_threads)) {
        t->wait();
        delete t;
    }
    if (m_dirty)
        save();
}

ComposeGraphController *ComposeGraphController::instance()
{
    static ComposeGraphController *controller = new ComposeGraphController(QCoreApplication::instance());
    return controller;
}

ComposeGraphController *ComposeGraphController::create(QQmlEngine *engine, QJSEngine *)
{
    ComposeGraphController *c = instance();
    QJSEngine::setObjectOwnership(c, QJSEngine::CppOwnership);
    engine->addImageProvider(QStringLiteral("composethumb"), new ThumbProvider(c->m_thumbs));
    return c;
}

QVariantList ComposeGraphController::catalog() const
{
    return ComposeNodeRegistry::catalog();
}

QVariantList ComposeGraphController::nodes() const
{
    QVariantList out;
    for (const ComposeGraph::Node &n : m_graph.nodes()) {
        const ComposeNodeDescriptor *d = ComposeNodeRegistry::find(n.type);
        const QVariantMap info = ComposeNodeRegistry::describe(n.type);
        QVariantList inputs, outputs;
        for (const ComposePortSpec &p : d->inputs)
            inputs << portMap(p);
        for (const ComposePortSpec &p : d->outputs)
            outputs << portMap(p);
        const QVariantList labelsIn = info.value(QStringLiteral("inputs")).toList();
        const QVariantList labelsOut = info.value(QStringLiteral("outputs")).toList();
        for (int i = 0; i < inputs.size(); ++i) {
            QVariantMap m = inputs[i].toMap();
            m.insert(QStringLiteral("label"), labelsIn[i].toMap().value(QStringLiteral("label")));
            inputs[i] = m;
        }
        for (int i = 0; i < outputs.size(); ++i) {
            QVariantMap m = outputs[i].toMap();
            m.insert(QStringLiteral("label"), labelsOut[i].toMap().value(QStringLiteral("label")));
            outputs[i] = m;
        }
        out << QVariantMap{{QStringLiteral("id"), n.id},
                           {QStringLiteral("type"), n.type},
                           {QStringLiteral("label"), info.value(QStringLiteral("label"))},
                           {QStringLiteral("category"), info.value(QStringLiteral("category"))},
                           {QStringLiteral("x"), n.pos.x()},
                           {QStringLiteral("y"), n.pos.y()},
                           {QStringLiteral("inputs"), inputs},
                           {QStringLiteral("outputs"), outputs}};
    }
    return out;
}

QVariantList ComposeGraphController::edges() const
{
    QVariantList out;
    for (const ComposeGraph::Edge &e : m_graph.edges()) {
        const ComposeGraph::Node *from = m_graph.node(e.fromNode);
        const ComposeNodeDescriptor *d = from ? ComposeNodeRegistry::find(from->type) : nullptr;
        out << QVariantMap{{QStringLiteral("fromNode"), e.fromNode},
                           {QStringLiteral("fromPort"), e.fromPort},
                           {QStringLiteral("toNode"), e.toNode},
                           {QStringLiteral("toPort"), e.toPort},
                           {QStringLiteral("type"), d ? composePortTypeName(d->outputs.at(e.fromPort).type) : QString()}};
    }
    return out;
}

void ComposeGraphController::setSelectedNode(int id)
{
    if (m_selected == id)
        return;
    m_selected = id;
    emit selectionChanged();
}

QVariantMap ComposeGraphController::selectedNodeInfo() const
{
    const ComposeGraph::Node *n = m_graph.node(m_selected);
    if (!n)
        return {};
    QVariantMap info = ComposeNodeRegistry::describe(n->type);
    info.insert(QStringLiteral("id"), n->id);
    info.insert(QStringLiteral("values"), n->params);
    return info;
}

double ComposeGraphController::outputAspect() const
{
    const ExportSettings &e = m_plan.exportSettings;
    return e.height > 0 ? double(e.width) / e.height : 16.0 / 9.0;
}

void ComposeGraphController::setError(const QString &message)
{
    m_lastError = message;
    emit errorChanged();
}

void ComposeGraphController::setDirty(bool dirty)
{
    if (m_dirty == dirty)
        return;
    m_dirty = dirty;
    emit dirtyChanged();
}

bool ComposeGraphController::openTake(const QString &path)
{
    if (m_take && m_take->dir == path)
        return true;
    closeTake();
    QString error;
    auto take = ComposeTake::load(path, &error);
    if (!take || !take->screen()) {
        setError(take ? tr("The take has no screen stream") : error);
        return false;
    }
    m_lastError.clear();
    m_loading = true;
    m_take = std::make_shared<ComposeTake>(std::move(*take));

    bool loaded = false;
    QFile file(QDir(path).filePath(kComposeFile));
    if (file.open(QIODevice::ReadOnly)) {
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
        QString graphError;
        loaded = parseError.error == QJsonParseError::NoError
                 && m_graph.load(doc.object().value(QStringLiteral("graph")).toObject(), &graphError)
                 && m_graph.firstOfType(QStringLiteral("Export"));
        if (!loaded)
            qWarning("ComposeGraphController: ignoring unreadable %s", qPrintable(file.fileName()));
    }
    if (!loaded)
        ComposeDefaults::buildGraph(m_graph, *m_take);

    m_renderer.setTake(m_take);
    m_loading = false;
    {
        const TakeStream *screen = m_take->screen();
        QMutexLocker lock(&m_thumbs->mutex);
        m_thumbs->path = m_take->streamPath(*screen);
        m_thumbs->fps = screen->fps;
        m_thumbs->durationNs = screen->durationNs;
        m_thumbs->source.reset();
    }
    m_time = 0;
    m_selected = 0;
    setDirty(!loaded);
    rebuildPlan();
    emit openChanged();
    emit graphChanged();
    emit selectionChanged();
    emit timeChanged();
    return true;
}

void ComposeGraphController::closeTake()
{
    pause();
    if (m_dirty)
        save();
    m_autosave.stop();
    m_audio.setMixdown(nullptr);
    m_mixdown.reset();
    m_audioKey.clear();
    m_take.reset();
    m_plan = {};
    m_loading = true;
    m_graph.clear();
    m_loading = false;
    m_renderer.setTake(nullptr);
    m_peaks.clear();
    m_peaksPending.clear();
    {
        QMutexLocker lock(&m_thumbs->mutex);
        m_thumbs->path.clear();
        m_thumbs->source.reset();
    }
    m_time = 0;
    m_selected = 0;
    m_dirty = false;
    emit openChanged();
    emit graphChanged();
    emit selectionChanged();
    emit planChanged();
    emit timeChanged();
}

bool ComposeGraphController::save()
{
    m_autosave.stop();
    if (!m_take)
        return false;
    QSaveFile file(QDir(m_take->dir).filePath(kComposeFile));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
                                         {QStringLiteral("graph"), m_graph.toJson()}})
                   .toJson(QJsonDocument::Indented));
    if (!file.commit())
        return false;
    setDirty(false);
    return true;
}

void ComposeGraphController::onGraphChanged()
{
    if (m_loading)
        return;
    if (m_selected && !m_graph.node(m_selected))
        m_selected = 0;
    rebuildPlan();
    setDirty(true);
    m_autosave.start();
    emit graphChanged();
    emit selectionChanged();
}

void ComposeGraphController::rebuildPlan()
{
    if (!m_take) {
        m_plan = {};
        return;
    }
    m_plan = ComposePlan::fromGraph(m_graph, *m_take);
    m_renderer.setPlan(m_plan);
    m_time = std::clamp<qint64>(m_time, 0, m_plan.timeMap.outputDurationNs());
    refreshAudio();
    ++m_revision;
    emit planChanged();
    emit timeChanged();
}

int ComposeGraphController::addNode(const QString &type, double x, double y)
{
    return m_graph.addNode(type, QPointF(x, y));
}

bool ComposeGraphController::removeNode(int id)
{
    return m_graph.removeNode(id);
}

void ComposeGraphController::moveNode(int id, double x, double y)
{
    m_graph.moveNode(id, QPointF(x, y));
}

bool ComposeGraphController::canConnect(int fromNode, int fromPort, int toNode, int toPort) const
{
    return m_graph.canConnect(fromNode, fromPort, toNode, toPort);
}

bool ComposeGraphController::connectPorts(int fromNode, int fromPort, int toNode, int toPort)
{
    return m_graph.connectPorts(fromNode, fromPort, toNode, toPort);
}

bool ComposeGraphController::disconnectEdge(int fromNode, int fromPort, int toNode, int toPort)
{
    return m_graph.disconnectPorts({fromNode, fromPort, toNode, toPort});
}

bool ComposeGraphController::setParam(int nodeId, const QString &name, const QVariant &value)
{
    const ComposeGraph::Node *n = m_graph.node(nodeId);
    const ComposeNodeDescriptor *d = n ? ComposeNodeRegistry::find(n->type) : nullptr;
    const ComposeParamSpec *spec = d ? d->param(name) : nullptr;
    if (!spec || spec->type == ComposeParamSpec::Action)
        return false;
    QVariant v = value;
    if (spec->type == ComposeParamSpec::Int)
        v = std::clamp(int(std::lround(value.toDouble())), int(spec->min), int(spec->max));
    else if (spec->type == ComposeParamSpec::Real)
        v = std::clamp(value.toDouble(), spec->min, spec->max);
    else if (spec->type == ComposeParamSpec::Bool)
        v = value.toBool();
    else if (spec->type == ComposeParamSpec::Enum && !spec->options.contains(value.toString()))
        return false;
    else if (spec->type == ComposeParamSpec::Color)
        v = QColor(value.toString()).isValid() ? QColor(value.toString()).name() : n->params.value(name);
    return m_graph.setParam(nodeId, name, v);
}

bool ComposeGraphController::runAction(int nodeId, const QString &action)
{
    const ComposeGraph::Node *n = m_graph.node(nodeId);
    if (!n || !m_take)
        return false;
    if (n->type == QLatin1String("AutoZoom") && action == QLatin1String("regenerate"))
        return m_graph.setParam(nodeId, QStringLiteral("regions"),
                                ComposeParams::regionsToVariant(ComposeDefaults::regenerateZoom(m_graph, *m_take, nodeId)));
    return false;
}

void ComposeGraphController::undo()
{
    m_graph.undoStack()->undo();
}

void ComposeGraphController::redo()
{
    m_graph.undoStack()->redo();
}

QString ComposeGraphController::audioKey() const
{
    QStringList parts;
    for (const AudioMixInput &in : m_plan.audio.inputs)
        parts << QStringLiteral("%1/%2/%3").arg(in.streamId).arg(in.gainDb).arg(in.mute);
    parts << QStringLiteral("d%1/%2/%3/%4").arg(m_plan.audio.duck).arg(m_plan.audio.duckAmountDb)
                 .arg(m_plan.audio.duckAttackMs).arg(m_plan.audio.duckReleaseMs);
    for (const TimeSegment &seg : m_plan.timeMap.segments())
        parts << QStringLiteral("%1-%2x%3").arg(seg.srcStartNs).arg(seg.srcEndNs).arg(seg.speed);
    return parts.join(QLatin1Char(';'));
}

void ComposeGraphController::refreshAudio()
{
    const QString key = audioKey();
    if (key == m_audioKey)
        return;
    m_audioKey = key;
    m_audio.setMixdown(nullptr);
    m_mixdown.reset();
    if (m_playing && !startAudio()) {
        m_playStartTime = m_time;
        m_playClock.restart();
    }
}

bool ComposeGraphController::startAudio()
{
    m_audioDriven = false;
    if (!m_take || m_plan.audio.inputs.isEmpty())
        return false;
    if (!m_mixdown) {
        auto mixdown = std::make_shared<AudioMixdown>();
        mixdown->load(*m_take, m_plan.audio, m_plan.timeMap);
        m_mixdown = mixdown;
        m_audio.setMixdown(mixdown);
    }
    m_audioDriven = m_audio.start(m_time);
    return m_audioDriven;
}

void ComposeGraphController::onAudioDeviceLost()
{
    if (!m_audioDriven)
        return;
    // Carry on from the playhead on the wall clock instead: the preview keeps playing, it just
    // loses its sound. tick() takes its time from m_audio.positionNs() while m_audioDriven is set,
    // and that stops advancing the moment the device goes.
    m_audioDriven = false;
    m_playStartTime = m_time;
    m_playClock.restart();
    ErrorReporter::notice(tr("The audio output went away, so the preview is playing without sound."));
}

void ComposeGraphController::play()
{
    if (!m_take || playing())
        return;
    if (m_time >= durationNs())
        m_time = 0;
    m_playing = true;
    m_playStartTime = m_time;
    m_playClock.start();
    startAudio();
    m_timer.start();
    emit playingChanged();
    emit timeChanged();
}

void ComposeGraphController::pause()
{
    if (!playing())
        return;
    m_timer.stop();
    m_audio.stop();
    m_audioDriven = false;
    m_playing = false;
    emit playingChanged();
}

void ComposeGraphController::togglePlay()
{
    playing() ? pause() : play();
}

void ComposeGraphController::seek(qint64 outputNs)
{
    const qint64 t = std::clamp<qint64>(outputNs, 0, durationNs());
    if (t == m_time)
        return;
    m_time = t;
    if (playing()) {
        m_playStartTime = t;
        m_playClock.restart();
        if (m_audioDriven)
            startAudio();
    }
    emit timeChanged();
}

void ComposeGraphController::tick()
{
    qint64 t;
    bool ended;
    if (m_audioDriven) {
        t = m_audio.positionNs();
        ended = m_audio.finished() || t >= durationNs();
    } else {
        t = m_playStartTime + m_playClock.nsecsElapsed();
        ended = t >= durationNs();
    }
    if (ended) {
        m_time = durationNs();
        pause();
    } else {
        m_time = std::max(m_time, t);
    }
    emit timeChanged();
}

qint64 ComposeGraphController::outputToSource(qint64 outputNs) const
{
    return m_plan.timeMap.outputToSource(outputNs);
}

qint64 ComposeGraphController::sourceToOutput(qint64 sourceNs) const
{
    return m_plan.timeMap.sourceToOutput(sourceNs);
}

QVariantMap ComposeGraphController::takeRange() const
{
    return {{QStringLiteral("startNs"), m_take ? m_take->startNs() : 0},
            {QStringLiteral("endNs"), m_take ? m_take->endNs() : 0}};
}

QVariantList ComposeGraphController::streams() const
{
    QVariantList out;
    if (!m_take)
        return out;
    for (const TakeStream &s : m_take->manifest.streams) {
        if (s.role == TakeStream::Cursor || s.role == TakeStream::Keys)
            continue;
        out << QVariantMap{{QStringLiteral("id"), s.id},
                           {QStringLiteral("role"), TakeStream::roleName(s.role)},
                           {QStringLiteral("label"), s.label.isEmpty() ? s.id : s.label},
                           {QStringLiteral("t0Ns"), s.t0Ns},
                           {QStringLiteral("audio"), s.role == TakeStream::Mic || s.role == TakeStream::System}};
    }
    return out;
}

QVariantList ComposeGraphController::clickTimes() const
{
    QVariantList out;
    if (!m_take)
        return out;
    for (const CursorEvent &e : m_take->cursor.clicksBetween(std::numeric_limits<qint64>::min(),
                                                             std::numeric_limits<qint64>::max()))
        out << e.tNs;
    return out;
}

QVariantList ComposeGraphController::keyTimes() const
{
    QVariantList out;
    if (!m_take)
        return out;
    for (const KeyEvent &e : m_take->keys) {
        if (e.down)
            out << e.tNs;
    }
    return out;
}

QVariantList ComposeGraphController::audioPeaks(const QString &streamId)
{
    const auto cached = m_peaks.constFind(streamId);
    if (cached != m_peaks.constEnd())
        return *cached;
    const TakeStream *stream = m_take ? m_take->manifest.stream(streamId) : nullptr;
    if (!stream || m_peaksPending.contains(streamId))
        return {};
    m_peaksPending.insert(streamId);
    const QString path = m_take->streamPath(*stream);
    const QString takeDir = m_take->dir;
    QPointer<ComposeGraphController> self(this);
    QThread *thread = QThread::create([self, path, streamId, takeDir] {
        QVariantList peaks;
        AudioDecoder decoder;
        if (decoder.open(path)) {
            const int window = int(AudioDecoder::kOutputSampleRate * kPeakWindowS);
            QByteArray chunk;
            float peak = 0;
            int inWindow = 0;
            while (decoder.decodeNextChunk(chunk)) {
                const auto *samples = reinterpret_cast<const float *>(chunk.constData());
                const int frames = int(chunk.size() / (sizeof(float) * AudioDecoder::kOutputChannels));
                for (int i = 0; i < frames; ++i) {
                    for (int c = 0; c < AudioDecoder::kOutputChannels; ++c)
                        peak = std::max(peak, std::abs(samples[i * AudioDecoder::kOutputChannels + c]));
                    if (++inWindow == window) {
                        peaks << double(std::min(1.0f, peak));
                        peak = 0;
                        inWindow = 0;
                    }
                }
            }
            if (inWindow > 0)
                peaks << double(std::min(1.0f, peak));
        }
        if (self) {
            QMetaObject::invokeMethod(self.data(), [self, streamId, takeDir, peaks] {
                if (!self || !self->m_take || self->m_take->dir != takeDir)
                    return;
                self->m_peaksPending.remove(streamId);
                self->m_peaks.insert(streamId, peaks);
                emit self->peaksReady(streamId);
            }, Qt::QueuedConnection);
        }
    });
    m_threads << thread;
    connect(thread, &QThread::finished, this, [this, thread] {
        m_threads.removeOne(thread);
        thread->deleteLater();
    });
    thread->start();
    return {};
}

int ComposeGraphController::autoZoomNode() const
{
    const ComposeGraph::Node *n = m_graph.firstOfType(QStringLiteral("AutoZoom"));
    return n ? n->id : 0;
}

int ComposeGraphController::timeMapNode() const
{
    const ComposeGraph::Node *n = m_graph.firstOfType(QStringLiteral("TimeMap"));
    return n ? n->id : 0;
}

QList<TimeSegment> ComposeGraphController::currentSegments() const
{
    return m_plan.timeMap.segments();
}

bool ComposeGraphController::writeSegments(const QList<TimeSegment> &segments)
{
    const int id = timeMapNode();
    if (!id)
        return false;
    return m_graph.setParam(id, QStringLiteral("segments"), TimeMap(segments).toVariant());
}

QVariantList ComposeGraphController::segments() const
{
    QVariantList out;
    const TimeMap &map = m_plan.timeMap;
    for (int i = 0; i < map.segments().size(); ++i) {
        const TimeSegment &s = map.segments().at(i);
        const qint64 outStart = map.outputStartOf(i);
        const qint64 outEnd = i + 1 < map.segments().size() ? map.outputStartOf(i + 1) : map.outputDurationNs();
        out << QVariantMap{{QStringLiteral("srcStartNs"), s.srcStartNs}, {QStringLiteral("srcEndNs"), s.srcEndNs},
                           {QStringLiteral("speed"), s.speed}, {QStringLiteral("outStartNs"), outStart},
                           {QStringLiteral("outEndNs"), outEnd}};
    }
    return out;
}

bool ComposeGraphController::setSegmentRange(int index, qint64 srcStartNs, qint64 srcEndNs)
{
    QList<TimeSegment> segs = currentSegments();
    if (!m_take || index < 0 || index >= segs.size())
        return false;
    const qint64 lo = index > 0 ? segs[index - 1].srcEndNs : m_take->startNs();
    const qint64 hi = index + 1 < segs.size() ? segs[index + 1].srcStartNs : m_take->endNs();
    if (hi - lo < kMinSegmentNs)
        return false;
    srcStartNs = std::clamp(srcStartNs, lo, hi - kMinSegmentNs);
    srcEndNs = std::clamp(srcEndNs, srcStartNs + kMinSegmentNs, hi);
    segs[index].srcStartNs = srcStartNs;
    segs[index].srcEndNs = srcEndNs;
    return writeSegments(segs);
}

bool ComposeGraphController::splitAt(qint64 sourceNs)
{
    QList<TimeSegment> segs = currentSegments();
    for (int i = 0; i < segs.size(); ++i) {
        const TimeSegment s = segs[i];
        if (sourceNs - s.srcStartNs < kMinSegmentNs || s.srcEndNs - sourceNs < kMinSegmentNs)
            continue;
        segs[i].srcEndNs = sourceNs;
        segs.insert(i + 1, {sourceNs, s.srcEndNs, s.speed});
        return writeSegments(segs);
    }
    return false;
}

bool ComposeGraphController::setSegmentSpeed(int index, double speed)
{
    QList<TimeSegment> segs = currentSegments();
    if (index < 0 || index >= segs.size())
        return false;
    segs[index].speed = std::clamp(speed, 0.1, 16.0);
    return writeSegments(segs);
}

bool ComposeGraphController::deleteSegment(int index)
{
    QList<TimeSegment> segs = currentSegments();
    if (index < 0 || index >= segs.size() || segs.size() < 2)
        return false;
    segs.removeAt(index);
    return writeSegments(segs);
}

QList<ZoomRegion> ComposeGraphController::currentRegions() const
{
    const ComposeGraph::Node *n = m_graph.node(autoZoomNode());
    return n ? ComposeParams::regionsFromVariant(n->params.value(QStringLiteral("regions")).toList())
             : QList<ZoomRegion>();
}

bool ComposeGraphController::writeRegions(const QList<ZoomRegion> &regions)
{
    const int id = autoZoomNode();
    return id && m_graph.setParam(id, QStringLiteral("regions"), ComposeParams::regionsToVariant(regions));
}

QVariantList ComposeGraphController::zoomRegions() const
{
    return ComposeParams::regionsToVariant(currentRegions());
}

bool ComposeGraphController::updateZoomRegion(int index, const QVariantMap &changes)
{
    QList<ZoomRegion> regions = currentRegions();
    if (!m_take || index < 0 || index >= regions.size())
        return false;
    ZoomRegion r = regions[index];
    if (changes.contains(QStringLiteral("startNs")))
        r.startNs = changes.value(QStringLiteral("startNs")).toLongLong();
    if (changes.contains(QStringLiteral("endNs")))
        r.endNs = changes.value(QStringLiteral("endNs")).toLongLong();
    if (changes.contains(QStringLiteral("cx")))
        r.cx = std::clamp(changes.value(QStringLiteral("cx")).toDouble(), 0.0, 1.0);
    if (changes.contains(QStringLiteral("cy")))
        r.cy = std::clamp(changes.value(QStringLiteral("cy")).toDouble(), 0.0, 1.0);
    if (changes.contains(QStringLiteral("scale")))
        r.scale = std::clamp(changes.value(QStringLiteral("scale")).toDouble(), 1.0, 6.0);
    if (changes.contains(QStringLiteral("locked")))
        r.locked = changes.value(QStringLiteral("locked")).toBool();

    const qint64 lo = index > 0 ? regions[index - 1].endNs : m_take->startNs();
    const qint64 hi = index + 1 < regions.size() ? regions[index + 1].startNs : m_take->endNs();
    if (hi - lo < kMinZoomNs)
        return false;
    r.startNs = std::clamp(r.startNs, lo, hi - kMinZoomNs);
    r.endNs = std::clamp(r.endNs, r.startNs + kMinZoomNs, hi);
    r.edited = true;
    if (r == regions[index])
        return false;
    regions[index] = r;
    return writeRegions(regions);
}

bool ComposeGraphController::removeZoomRegion(int index)
{
    QList<ZoomRegion> regions = currentRegions();
    if (index < 0 || index >= regions.size())
        return false;
    regions.removeAt(index);
    return writeRegions(regions);
}

bool ComposeGraphController::renderPreview(QSize size)
{
    return m_take && m_renderer.renderFrame(m_time, size);
}
