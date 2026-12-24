#pragma once

#include "app/compose/AudioMixdown.h"
#include "app/compose/AudioPreview.h"
#include "app/compose/ComposeGraph.h"
#include "app/compose/ComposePlan.h"
#include "app/compose/ComposeRenderer.h"

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <memory>

class QJSEngine;
class QQmlEngine;
class QThread;
struct ComposeThumbState;

/// Opens a take for composing: loads or builds its graph, keeps the resolved plan and the
/// renderer, saves compose.json, and owns the playhead. Times in the API are nanoseconds; the
/// playhead and `durationNs` are output time (after the TimeMap), while timeline items are in
/// take time.
class ComposeGraphController : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Compose)
    QML_SINGLETON

    Q_PROPERTY(bool isOpen READ isOpen NOTIFY openChanged)
    Q_PROPERTY(QString takePath READ takePath NOTIFY openChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorChanged)
    Q_PROPERTY(QVariantList catalog READ catalog CONSTANT)
    Q_PROPERTY(QVariantList nodes READ nodes NOTIFY graphChanged)
    Q_PROPERTY(QVariantList edges READ edges NOTIFY graphChanged)
    Q_PROPERTY(int selectedNode READ selectedNode WRITE setSelectedNode NOTIFY selectionChanged)
    Q_PROPERTY(QVariantMap selectedNodeInfo READ selectedNodeInfo NOTIFY selectionChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY undoChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY dirtyChanged)
    Q_PROPERTY(qint64 currentTimeNs READ currentTimeNs WRITE seek NOTIFY timeChanged)
    Q_PROPERTY(qint64 durationNs READ durationNs NOTIFY planChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    Q_PROPERTY(double outputAspect READ outputAspect NOTIFY planChanged)
    Q_PROPERTY(int timelineRevision READ timelineRevision NOTIFY planChanged)

public:
    explicit ComposeGraphController(QObject *parent = nullptr);
    ~ComposeGraphController() override;

    static ComposeGraphController *instance();
    static ComposeGraphController *create(QQmlEngine *engine, QJSEngine *jsEngine);

    bool isOpen() const { return bool(m_take); }
    QString takePath() const { return m_take ? m_take->dir : QString(); }
    QString lastError() const { return m_lastError; }
    QVariantList catalog() const;
    QVariantList nodes() const;
    QVariantList edges() const;
    int selectedNode() const { return m_selected; }
    void setSelectedNode(int id);
    QVariantMap selectedNodeInfo() const;
    bool canUndo() const { return m_graph.undoStack()->canUndo(); }
    bool canRedo() const { return m_graph.undoStack()->canRedo(); }
    bool dirty() const { return m_dirty; }
    qint64 currentTimeNs() const { return m_time; }
    qint64 durationNs() const { return m_plan.timeMap.outputDurationNs(); }
    bool playing() const { return m_playing; }
    double outputAspect() const;
    int timelineRevision() const { return m_revision; }

    ComposeGraph *graph() { return &m_graph; }
    const ComposePlan &plan() const { return m_plan; }
    ComposeRenderer *renderer() { return &m_renderer; }
    std::shared_ptr<const ComposeTake> take() const { return m_take; }

    /// Loads compose.json when the take has one, otherwise builds the default graph.
    Q_INVOKABLE bool openTake(const QString &path);
    Q_INVOKABLE void closeTake();
    Q_INVOKABLE bool save();

    Q_INVOKABLE int addNode(const QString &type, double x, double y);
    Q_INVOKABLE bool removeNode(int id);
    Q_INVOKABLE void moveNode(int id, double x, double y);
    Q_INVOKABLE bool canConnect(int fromNode, int fromPort, int toNode, int toPort) const;
    Q_INVOKABLE bool connectPorts(int fromNode, int fromPort, int toNode, int toPort);
    Q_INVOKABLE bool disconnectEdge(int fromNode, int fromPort, int toNode, int toPort);
    Q_INVOKABLE bool setParam(int nodeId, const QString &name, const QVariant &value);
    /// Runs an Action param. "regenerate" on AutoZoom recomputes its regions, keeping locked and
    /// edited ones.
    Q_INVOKABLE bool runAction(int nodeId, const QString &action);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void togglePlay();
    Q_INVOKABLE void seek(qint64 outputNs);
    Q_INVOKABLE qint64 outputToSource(qint64 outputNs) const;
    Q_INVOKABLE qint64 sourceToOutput(qint64 sourceNs) const;

    /// {startNs, endNs} of the take.
    Q_INVOKABLE QVariantMap takeRange() const;
    /// [{id, role, label, t0Ns, audio}] of the take's non-log streams.
    Q_INVOKABLE QVariantList streams() const;
    Q_INVOKABLE QVariantList clickTimes() const;
    Q_INVOKABLE QVariantList keyTimes() const;
    /// Peak level 0..1 per 50 ms of an audio stem; empty until the background decode finishes
    /// (peaksReady is emitted).
    Q_INVOKABLE QVariantList audioPeaks(const QString &streamId);

    /// [{srcStartNs, srcEndNs, speed, outStartNs, outEndNs}]
    Q_INVOKABLE QVariantList segments() const;
    Q_INVOKABLE bool setSegmentRange(int index, qint64 srcStartNs, qint64 srcEndNs);
    Q_INVOKABLE bool splitAt(qint64 sourceNs);
    Q_INVOKABLE bool setSegmentSpeed(int index, double speed);
    /// Removes the segment, which cuts that span from the output. The last segment stays.
    Q_INVOKABLE bool deleteSegment(int index);

    Q_INVOKABLE QVariantList zoomRegions() const;
    /// Applies startNs, endNs, cx, cy, scale or locked from `changes`, marks the region edited and
    /// keeps regions from overlapping.
    Q_INVOKABLE bool updateZoomRegion(int index, const QVariantMap &changes);
    Q_INVOKABLE bool removeZoomRegion(int index);

    /// Renders the playhead frame into the renderer's FBO at `size`.
    bool renderPreview(QSize size);

signals:
    void openChanged();
    void errorChanged();
    void graphChanged();
    void selectionChanged();
    void undoChanged();
    void dirtyChanged();
    void timeChanged();
    void planChanged();
    void playingChanged();
    void peaksReady(const QString &streamId);

private:
    void onGraphChanged();
    void rebuildPlan();
    void tick();
    void onAudioDeviceLost();
    void refreshAudio();
    bool startAudio();
    QString audioKey() const;
    void setDirty(bool dirty);
    void setError(const QString &message);
    QList<TimeSegment> currentSegments() const;
    bool writeSegments(const QList<TimeSegment> &segments);
    QList<ZoomRegion> currentRegions() const;
    bool writeRegions(const QList<ZoomRegion> &regions);
    int autoZoomNode() const;
    int timeMapNode() const;

    ComposeGraph m_graph;
    std::shared_ptr<const ComposeTake> m_take;
    ComposePlan m_plan;
    ComposeRenderer m_renderer;
    QString m_lastError;
    int m_selected = 0;
    int m_revision = 0;
    bool m_dirty = false;
    bool m_loading = false;

    qint64 m_time = 0;
    qint64 m_playStartTime = 0;
    QElapsedTimer m_playClock;
    bool m_playing = false;
    AudioPreview m_audio;
    std::shared_ptr<AudioMixdown> m_mixdown;
    QString m_audioKey;
    bool m_audioDriven = false;
    QTimer m_timer;
    QTimer m_autosave;

    QHash<QString, QVariantList> m_peaks;
    QSet<QString> m_peaksPending;
    QList<QThread *> m_threads;
    std::shared_ptr<ComposeThumbState> m_thumbs;
};
