#pragma once

#include "app/compose/ComposeNodeRegistry.h"

#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPointF>
#include <QUndoStack>
#include <QVariantMap>

#include <optional>

/// The Compose workspace's node graph: typed ports, JSON round-trip and an undo stack. Every
/// mutating call is one undo step; consecutive moves of a node, or edits of one param, merge.
class ComposeGraph : public QObject {
    Q_OBJECT

public:
    static constexpr int kVersion = 1;

    struct Node {
        int id = 0;
        QString type;
        QPointF pos;
        QVariantMap params;
    };

    struct Edge {
        int fromNode = 0;
        int fromPort = 0;
        int toNode = 0;
        int toPort = 0;

        bool operator==(const Edge &) const = default;
    };

    explicit ComposeGraph(QObject *parent = nullptr);

    const QList<Node> &nodes() const { return m_state.nodes; }
    const QList<Edge> &edges() const { return m_state.edges; }
    const Node *node(int id) const;
    const Node *firstOfType(const QString &type) const;
    /// The edge ending at the given input port, if any.
    std::optional<Edge> edgeInto(int nodeId, int port) const;
    QList<Edge> edgesOutOf(int nodeId, int port) const;

    QUndoStack *undoStack() const { return &m_undo; }

    /// Whether the port types match, the ports exist and the edge would not close a cycle.
    bool canConnect(int fromNode, int fromPort, int toNode, int toPort) const;

    /// Returns the new node id, or 0 for an unknown type.
    int addNode(const QString &type, QPointF pos, const QVariantMap &params = {});
    bool removeNode(int id);
    bool moveNode(int id, QPointF pos);
    /// Replaces whatever feeds the target input.
    bool connectPorts(int fromNode, int fromPort, int toNode, int toPort);
    bool disconnectPorts(const Edge &edge);
    bool setParam(int id, const QString &name, const QVariant &value);
    bool setParams(int id, const QVariantMap &values);

    /// Applies without recording an undo step.
    bool setParamSilently(int id, const QString &name, const QVariant &value);

    QJsonObject toJson() const;
    /// Replaces the graph and clears the undo stack. Fails on a newer version, an unknown node
    /// type or a malformed edge, leaving the graph as it was.
    bool load(const QJsonObject &json, QString *error = nullptr);
    void clear();

signals:
    void changed();

private:
    friend class ComposeGraphCommand;

    struct State {
        QList<Node> nodes;
        QList<Edge> edges;
        int nextId = 1;
    };

    Node *mutableNode(int id);
    bool reaches(int from, int to) const;
    void commit(const State &before, const QString &text, const QString &mergeKey = {});
    void restore(const State &state);

    State m_state;
    mutable QUndoStack m_undo;
};
