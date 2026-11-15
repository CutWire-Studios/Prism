#pragma once

#include <functional>

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QSet>
#include <QSizeF>
#include <QString>
#include <QVariantMap>
#include <QVector>
#include <QtNumeric>
#include <QtQml/qqmlregistration.h>
#include <memory>
#include <optional>

#include "core/Deck.h"
#include "core/sources/SourceDescriptor.h"
#include "core/project/ClipSettings.h"
#include "core/graph/AudioEffects.h"
#include "core/graph/ProcessEffects.h"

using NodeId = quint64;
using EdgeId = quint64;

/// Widget-free node graph: the model behind the compositing/audio node editor.
/// Holds the same state and answers the same routing/evaluation queries as
/// ClipNodeEditor, but has no scene, items or UI dependencies.
class ClipGraph : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("ClipGraph is owned by ClipGraphController")

public:
    enum class NodeType {
        Input,
        Process,
        AudioEffect,
        Layer,
        Output,
        AudioMixer,
        MasterAudioOutput,
        MasterAudioInput,
        MasterAudioCapture,
        Script,
        AudioAnalyzer,
        Modulator,
        Reroute,
    };
    Q_ENUM(NodeType)

    enum class PortKind {
        ChainIn,
        ChainOut,
        AudioOut,
        ShaderAudioIn,
        AudioIn,
        AudioControllerOut,
        MasterAudioIn,
        MasterAudioInputOut,
        ScriptOut,
        DataIn,
        AudioMixerIn,
        AudioMixerOut,
        AudioEffectIn,
        AudioEffectOut,
        /// Reroute ports before they are wired to anything: they take whatever is offered first.
        RerouteIn,
        RerouteOut,
        /// One per driven parameter (key in params.expressions); the expression reads it as `input`.
        ParamIn,
    };
    Q_ENUM(PortKind)

    /// The signal class a Reroute is currently carrying.
    enum class Family { None, Video, Data, Audio };

    enum class PortDirection { In, Out };
    Q_ENUM(PortDirection)

    /// Values are persisted in saved projects; append only.
    enum class EdgeKind {
        Chain = 0,
        TransformToContext = 1,
        AudioToController = 2,
        ClipToShaderAudio = 5,
        ScriptToData = 6,
        InputToMaster = 7,
        StreamToMixer = 9,
        MixerToOutput = 10,
        AudioEffectChain = 11,
        ClipToAudioAnalyzer = 12,
        ScriptToParam = 13,
    };
    Q_ENUM(EdgeKind)

    struct Port {
        PortKind kind = PortKind::ChainIn;
        PortDirection direction = PortDirection::In;
        int index = 0;          // position in the node's input or output list
        QString label;
        bool slotted = false;   // persisted as toPortIndex; false ports serialise as -1
        QString param;          // ParamIn only: the params.expressions key this port feeds
        QPointF pos;            // offset from the node origin
    };

    struct Node {
        NodeId id = 0;
        NodeType type = NodeType::Input;
        QPointF pos;
        QSizeF size;
        QString title;
        QVariantMap params;
        quint64 group = 0;      // owning Group (0 = none); a node is in at most one group
    };

    struct Edge {
        EdgeId id = 0;
        NodeId from = 0;
        int fromPort = -1;      // index into the source node's outputs
        NodeId to = 0;
        int toPort = -1;        // index into the target node's inputs
        EdgeKind kind = EdgeKind::Chain;
    };

    /// A titled, coloured rectangle behind nodes. Frames are not nodes: they take no part in
    /// evaluation, ports or edges. Their ids come from the node id space so they never collide.
    struct Frame {
        quint64 id = 0;
        QRectF rect;
        QString title;
        QString color;
        QString comment;
    };

    /// A view-only collapse of several nodes. Members stay in the graph with their edges, so
    /// evaluation ignores groups; a collapsed group is drawn as one box at @ref pos. Ids come from
    /// the node id space.
    struct Group {
        quint64 id = 0;
        QString name;
        bool collapsed = false;
        QPointF pos;            // top-left of the collapsed box
        QString color;
    };

    /// A proxy port on a collapsed group: stands for the member port @ref innerPort of @ref node,
    /// which has an edge crossing the group boundary. @ref port.index counts within its direction.
    struct GroupPort {
        Port port;
        NodeId node = 0;
        int innerPort = -1;
    };

    struct ResolvedStream;

    /// One resolved layer feeding a deck. When @ref composite is set this is a
    /// Layer node flattened into a single composited stream (inputNodeId is 0).
    struct ResolvedLayer {
        NodeId inputNodeId = 0;
        float cropX = 0.f, cropY = 0.f, cropW = 1.f, cropH = 1.f;
        bool flipH = false, flipV = false;
        float baseX = 0.f, baseY = 0.f, baseW = 1.f, baseH = 1.f;
        bool visible = true;
        QVector<SourceEffectRef> sourceEffects;
        std::shared_ptr<ResolvedStream> composite;
        NodeId layerNodeId = 0;
    };

    struct ResolvedStream {
        QVector<ResolvedLayer> layers;   // index 0 = bottom
        int canvasWidth = 0, canvasHeight = 0;
    };

    struct ResolvedAudioRoute {
        NodeId outputNodeId = 0;
        QString outputDeviceId;
        int outputPortIndex = -1;
        NodeId mixerNodeId = 0;
        int mixerSlotIndex = -1;
        int mixerSlotVolume = 100;
        bool mixerSlotMuted = false;
        QVector<AudioEffectRef> effects;   // upstream -> downstream
        bool isValid() const { return outputNodeId != 0; }
    };

    struct MasterAudioSettings {
        QString deviceId;
        QString deviceLabel;
        int volume = 100;
        bool muted = false;
        NodeId routedMasterOutputId = 0;
        int routedOutputPortIndex = -1;
    };

    struct LayerSlotView {
        int index = 0;
        QRectF rect;           // normalized base placement
        QString name;
        bool visible = true;
        NodeId producer = 0;   // node wired into the slot
        NodeId sourceNode = 0; // Input node supplying the pixels (0 for a flattened Layer)
    };

    explicit ClipGraph(QObject *parent = nullptr);

    // ── Access ───────────────────────────────────────────────────────────────
    bool hasNode(NodeId id) const { return m_nodes.contains(id); }
    const Node *node(NodeId id) const;
    /// Insertion order, which is the order a view should list them in.
    QList<NodeId> nodeIds() const { return m_order; }
    QVector<NodeId> nodeIdsOfType(NodeType type) const;
    const QList<Edge> &edges() const { return m_edges; }
    const Edge *edge(EdgeId id) const;
    /// True when the graph has no user-placed nodes (Output-only counts as empty).
    bool isEmptyGraph() const;
    NodeId outputNodeId() const { return m_outputNode; }
    /// Node ids start above this base so ids stay unique across the graphs of a show.
    void setIdBase(quint64 base) { m_idBase = base; if (m_nextId <= base) m_nextId = base + 1; }
    quint64 idBase() const { return m_idBase; }
    QString sourceName(NodeId inputNodeId) const;
    /// Input-node payload accessors (defaults for non-Input / unknown ids).
    SourceDescriptor sourceDescriptor(NodeId inputNodeId) const;
    /// Generator parameter values of a Shader input with a preset (defaults filled in); empty otherwise.
    QJsonObject sourceParams(NodeId inputNodeId) const;
    ClipSettings clipSettings(NodeId inputNodeId) const;
    bool clipRepeat(NodeId inputNodeId) const;
    bool setSourceDescriptor(NodeId inputNodeId, const SourceDescriptor &desc);
    /// The "source" param value for a descriptor (same shape sourceDescriptor() reads back).
    static QVariantMap sourceToMap(const SourceDescriptor &desc);
    static SourceDescriptor sourceFromMap(const QVariantMap &map);
    bool setClipSettings(NodeId inputNodeId, const ClipSettings &settings);

    QVector<Port> inputPorts(NodeId id) const;
    QVector<Port> outputPorts(NodeId id) const;
    bool isPortConnected(NodeId id, PortDirection dir, int index) const;

    const QList<Frame> &frames() const { return m_frames; }
    const Frame *frame(quint64 id) const;
    /// Nodes whose rectangle lies fully inside the frame.
    QList<NodeId> nodesInsideFrame(quint64 id) const;

    const QList<Group> &groups() const { return m_groups; }
    const Group *group(quint64 id) const;
    /// In insertion order.
    QList<NodeId> groupMembers(quint64 id) const;
    /// The collapsed box, or for an expanded group the padded bounds of its members.
    QRectF groupRect(quint64 id) const;
    /// Proxy ports of a group, one per member port with an edge crossing the boundary.
    QVector<GroupPort> groupPorts(quint64 id, PortDirection dir) const;
    /// The proxy a member port is drawn at while its group is collapsed. False when the node is not
    /// in a collapsed group or the port has no crossing edge.
    bool groupProxyFor(NodeId node, PortDirection dir, int port, quint64 *group, int *proxy) const;
    /// True for an edge with both ends inside one collapsed group.
    bool edgeHiddenByGroup(const Edge &e) const;
    bool isHiddenByGroup(NodeId id) const;

    // ── Mutators ─────────────────────────────────────────────────────────────
    /// NaN x/y pick a staggered position. Process / AudioEffect nodes read
    /// params["effect"] and optional params["params"]; Input nodes read
    /// params["source"] (a SourceDescriptor JSON object) and params["hasAudio"].
    /// Returns 0 when the node can't be created.
    NodeId addNode(NodeType type, const QPointF &pos = QPointF(qQNaN(), qQNaN()),
                   const QVariantMap &params = {});
    NodeId addInputNode(const SourceDescriptor &desc, const QPointF &pos = QPointF(qQNaN(), qQNaN()),
                        bool hasAudio = false, bool audioOnly = false);
    /// The Output node is only removable once nothing else is left.
    bool removeNode(NodeId id);
    void clear();
    bool moveNode(NodeId id, const QPointF &pos);
    /// Top-level keys of the node's params. merge=false replaces the whole map.
    bool setParams(NodeId id, const QVariantMap &params, bool merge = true);
    /// Merges values written by the runtime (expressions, scripts) many times a second. Emits
    /// nodeChanged and paramsDriven but not changed: nothing structural moved and the session
    /// is not edited.
    bool setDrivenParams(NodeId id, const QVariantMap &params);
    /// Process / Audio FX nodes: the nested effect params.
    bool setEffectParams(NodeId id, const QVariantMap &params, bool merge = true);

    quint64 addFrame(const QRectF &rect, const QString &title = {}, const QString &color = {},
                     const QString &comment = {});
    bool removeFrame(quint64 id);
    bool setFrameRect(quint64 id, const QRectF &rect);
    /// Merges the "title", "color" and "comment" keys present in @p props.
    bool setFrameProps(quint64 id, const QVariantMap &props);

    /// Collapsed group of the eligible (not Output, not already grouped) nodes among @p ids, named
    /// "Group N". Returns 0 with fewer than two.
    quint64 groupNodes(const QList<NodeId> &ids);
    bool ungroup(quint64 id);
    /// Collapsing puts the box at the members' top-left.
    bool setGroupCollapsed(quint64 id, bool collapsed);
    /// Merges the "name" and "color" keys present in @p props.
    bool setGroupProps(quint64 id, const QVariantMap &props);
    bool setGroupPos(quint64 id, const QPointF &pos);

    /// Wire two nodes. kind -1 infers from ports (prefers the video chain).
    /// toPortIndex is the destination slot (Layer / mixer / device).
    bool connectNodes(NodeId from, NodeId to, int kind = -1, int toPortIndex = -1);
    /// Drag-style connect between two concrete ports; inserts a mixer for
    /// stream -> audio output the way the editor does.
    bool connectPorts(NodeId from, int fromPort, NodeId to, int toPort);
    bool disconnectNodes(NodeId from, NodeId to, int toPortIndex = -1);
    bool disconnectEdge(EdgeId id);
    /// Splice @p node into @p edge through its first free input and output ports that are
    /// compatible with the edge's two ends.
    bool insertIntoEdge(NodeId node, EdgeId edge);
    bool canInsertIntoEdge(NodeId node, EdgeId edge) const;
    /// Removes all of a node's edges and reconnects each upstream producer to a downstream
    /// consumer where the port kinds allow it.
    bool detachNode(NodeId id);
    /// Serialises the given nodes (Output and Audio Output are skipped) and the edges between them.
    QJsonObject copyNodes(const QList<NodeId> &ids) const;
    /// Recreates a copyNodes() document with new ids, shifted by @p delta. Returns the new ids;
    /// @p newGroups, when given, receives the ids of the groups it recreated.
    QList<NodeId> pasteNodes(const QJsonObject &clip, const QPointF &delta,
                             QList<quint64> *newGroups = nullptr);

    // ── Validation ───────────────────────────────────────────────────────────
    static bool portsCompatible(PortKind a, PortKind b);
    static bool isSingleConnection(PortKind kind);
    static PortDirection directionOf(PortKind kind);
    static QString edgeKindName(int kind);
    /// Port-based check (output port -> input port).
    bool canConnectPorts(NodeId from, int fromPort, NodeId to, int toPort) const;
    /// Kind-based check, same lookup connectNodes() performs. kind -1 tries all.
    bool canConnectNodes(NodeId from, NodeId to, int kind = -1, int toPortIndex = -1) const;

    // ── Video evaluation / layers ────────────────────────────────────────────
    ResolvedStream evaluateVideoInput(NodeId producerNode) const;
    NodeId producerForInput(NodeId nodeId, int inPort) const;
    /// The real producer wired (through reroutes) into @p param's socket on @p nodeId; 0 when unwired.
    NodeId paramProducer(NodeId nodeId, const QString &param) const;
    NodeId outputSingleProducer() const;
    QVector<LayerSlotView> layerSlotViews(NodeId layerId) const;
    bool setLayerSlotRect(NodeId layerId, int index, float x, float y, float w, float h);
    bool setLayerSlotVisible(NodeId layerId, int index, bool visible);
    /// Effective canvas: the output size unless the layer's "canvasCustom" param is set.
    bool layerCanvasSize(NodeId layerId, int &w, int &h) const;
    /// Sets an explicit size and turns the custom override on.
    bool setLayerCanvasSize(NodeId layerId, int w, int h);
    bool layerCanvasCustom(NodeId layerId) const;
    bool setLayerCanvasCustom(NodeId layerId, bool custom);
    void setOutputCanvasSize(int w, int h);

    // ── Audio / script queries ───────────────────────────────────────────────
    bool resolveAudioStreamRoute(NodeId sourceNodeId, ResolvedAudioRoute &route) const;
    /// playbackMode: 0 = always, 1 = only while the clip's deck is active.
    bool audioSettingsForClip(NodeId clipId, int &volume, bool &muted, bool &routedToMaster,
                              int &playbackMode, int &delayMs, QString &outputDeviceId) const;
    bool masterAudioInputSettings(NodeId inputNodeId, MasterAudioSettings &settings) const;
    bool masterAudioCaptureSettings(NodeId captureNodeId, MasterAudioSettings &settings) const;
    bool masterAudioOutputDevice(NodeId masterOutputNodeId, QString &outputDeviceId) const;
    bool masterAudioOutputDeviceForPort(NodeId masterOutputNodeId, int portIndex,
                                        QString &outputDeviceId) const;
    NodeId audioOutputNodeId() const;
    QVector<NodeId> allMasterAudioInputNodeIds() const { return nodeIdsOfType(NodeType::MasterAudioInput); }
    QVector<NodeId> allMasterAudioCaptureNodeIds() const { return nodeIdsOfType(NodeType::MasterAudioCapture); }
    QVector<NodeId> allAudioMixerNodeIds() const { return nodeIdsOfType(NodeType::AudioMixer); }
    bool mixerSlotSettings(NodeId mixerId, int slotIndex, int &volume, bool &muted, QString &name) const;
    bool audioSourceForAudioAnalyzer(NodeId scriptNodeId, QString &filePath) const;
    NodeId audioSourceNodeIdForAudioAnalyzer(NodeId scriptNodeId) const;
    bool isLiveAudioAnalyzerProducer(NodeId producerId) const;
    bool hasAudioAnalyzerConsumer(NodeId producerId) const;
    NodeId dataScriptNodeId(NodeId dataNodeId) const;
    /// All script producers feeding a node's DataIn, in connection order.
    QVector<NodeId> scriptProducersForData(NodeId dataNodeId) const;

    // ── Persistence ──────────────────────────────────────────────────────────
    /// The `graph` object of a .psm session, identical to ClipNodeEditor::saveState().
    QJsonObject toJson() const;
    /// Replaces the graph. Returns false (leaving it empty) for graphVersion < kGraphVersion.
    bool fromJson(const QJsonObject &state);
    static constexpr int kGraphVersion = 6;
    /// The summary ClipNodeEditor::graphSnapshot() returns (MCP / remote control).
    /// @p modulatorValue, when given, supplies the live "value" of each modulator row.
    QJsonObject snapshot(const std::function<double(NodeId)> &modulatorValue = {}) const;

signals:
    void frameAdded(quint64 id);
    void frameRemoved(quint64 id);
    void frameChanged(quint64 id);
    void groupAdded(quint64 id);
    void groupRemoved(quint64 id);
    void groupChanged(quint64 id);
    void nodeAdded(NodeId id);
    void nodeRemoved(NodeId id);
    void nodeChanged(NodeId id);
    void edgeAdded(EdgeId id);
    void edgeRemoved(EdgeId id);
    void edgeChanged(EdgeId id);
    /// The whole graph was replaced (fromJson / clear); models must rebuild.
    void graphReset();
    /// Anything that affects compositing or audio routing changed.
    void changed();
    /// Param values of @p id were written by setDrivenParams.
    void paramsDriven(NodeId id);

private:
    struct ConnectPlan;
    struct InsertPlan;
    std::optional<InsertPlan> planInsert(NodeId node, const Edge &e) const;

    Node *mutableNode(NodeId id);
    Group *mutableGroup(quint64 id);
    NodeId allocateId() { return m_nextId++; }
    NodeId createNode(NodeType type, const QPointF &pos, const QVariantMap &params);
    void ensureOutputNode();
    QPointF autoPosition(NodeType type) const;

    void buildPorts(const Node &n, QVector<Port> &in, QVector<Port> &out) const;
    QSizeF nodeSize(const Node &n) const;
    QSizeF baseNodeSize(const Node &n) const;
    static QStringList modulatorSocketKeys(const Node &n);
    int findParamPort(NodeId id, const QString &param) const;
    QHash<EdgeId, QString> paramEdgeKeys(NodeId id) const;
    void remapParamEdges(NodeId id, const QHash<EdgeId, QString> &keys);
    void refreshNode(Node &n);
    int findPortIndex(NodeId id, PortKind kind, int slot) const;
    bool lookupConnectionPorts(NodeId from, NodeId to, int kind, int slot,
                               int *fromPort, int *toPort, const QString &param = {}) const;
    int slotCount(const Node &n) const;

    EdgeId appendEdge(NodeId from, int fromPort, NodeId to, int toPort, EdgeKind kind);
    void removeEdgeAt(int i);
    void disconnectPort(NodeId node, PortDirection dir, int index);
    void removeEdgesOfNode(NodeId id);
    bool connectPortsRaw(NodeId from, int fromPort, NodeId to, int toPort, EdgeKind kind);
    std::optional<ConnectPlan> planConnection(NodeId from, int fromPort, NodeId to, int toPort) const;
    void insertMixerForStreamToOutput(NodeId streamNode, int streamPort, NodeId deviceNode, int devicePort);
    NodeId createMixerAt(const QPointF &scenePos);
    QPointF portScenePos(NodeId id, PortDirection dir, int index) const;
    int firstOpenMixerInput(NodeId mixer);
    void migrateLegacyAudioConnections();

    void afterConnectionsChanged();
    void normalizeSwitchingInputs();
    void normalizeMixerInputs();
    bool normalizeSlots(Node &n);
    void remapDevicePorts(Node &n, const QVariantList &oldPorts);

    NodeId edgeProducer(NodeId node, int inPort, EdgeKind kind) const;
    ResolvedStream evaluateGuarded(NodeId producer, QSet<NodeId> visited) const;
    bool edgeFromAudioStreamOut(NodeId from, const Edge **out) const;
    bool masterSettings(NodeId id, NodeType type, MasterAudioSettings &settings) const;
    NodeId clipForAudioAnalyzer(NodeId scriptNodeId) const;
    QString deviceIdAt(const Node &out, int index) const;

    static Family familyOfKind(PortKind kind);
    Family rerouteFamily(NodeId id) const;
    Family upstreamFamily(NodeId id, QSet<NodeId> &seen) const;
    Family downstreamFamily(NodeId id, QSet<NodeId> &seen) const;
    /// Follows a chain of Reroute nodes upstream to the real producer (0 when it ends unwired).
    NodeId throughReroutes(NodeId id) const;
    void collectProducers(NodeId id, QVector<NodeId> &out, QSet<NodeId> &seen) const;
    /// True when @p to leads back to @p from and the path passes through a Reroute.
    bool wouldLoopThroughReroute(NodeId from, NodeId to) const;
    void normalizeRerouteEdges();

    void notifyNode(NodeId id);
    void notifyChanged();

    QMap<NodeId, Node> m_nodes;
    QList<NodeId> m_order;
    QList<Edge> m_edges;
    QList<Frame> m_frames;
    QList<Group> m_groups;
    NodeId m_outputNode = 0;
    quint64 m_idBase = 0;
    NodeId m_nextId = 1;
    EdgeId m_nextEdgeId = 1;
    bool m_restoring = false;
    int m_outputCanvasW = 1280;
    int m_outputCanvasH = 720;
};

/// A stream feeding one extra input port of a shader effect (see SourceEffectRef::aux).
struct SourceEffectAux {
    ClipGraph::ResolvedStream stream;
};
