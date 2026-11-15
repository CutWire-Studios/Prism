#include "app/compose/ComposeGraph.h"

#include <QJsonArray>
#include <QUndoCommand>

#include <algorithm>

class ComposeGraphCommand : public QUndoCommand {
public:
    ComposeGraphCommand(ComposeGraph *graph, ComposeGraph::State before, ComposeGraph::State after,
                        const QString &text, const QString &mergeKey)
        : QUndoCommand(text)
        , m_graph(graph)
        , m_before(std::move(before))
        , m_after(std::move(after))
        , m_key(mergeKey)
    {
    }

    int id() const override { return m_key.isEmpty() ? -1 : int(qHash(m_key) & 0x7fffffff); }

    bool mergeWith(const QUndoCommand *other) override
    {
        const auto *o = static_cast<const ComposeGraphCommand *>(other);
        if (o->m_key != m_key)
            return false;
        m_after = o->m_after;
        return true;
    }

    void undo() override { m_graph->restore(m_before); }
    void redo() override
    {
        if (m_applied)
            m_graph->restore(m_after);
        m_applied = true;
    }

private:
    ComposeGraph *m_graph;
    ComposeGraph::State m_before;
    ComposeGraph::State m_after;
    QString m_key;
    bool m_applied = false;
};

ComposeGraph::ComposeGraph(QObject *parent)
    : QObject(parent)
{
}

const ComposeGraph::Node *ComposeGraph::node(int id) const
{
    for (const Node &n : m_state.nodes) {
        if (n.id == id)
            return &n;
    }
    return nullptr;
}

ComposeGraph::Node *ComposeGraph::mutableNode(int id)
{
    for (Node &n : m_state.nodes) {
        if (n.id == id)
            return &n;
    }
    return nullptr;
}

const ComposeGraph::Node *ComposeGraph::firstOfType(const QString &type) const
{
    for (const Node &n : m_state.nodes) {
        if (n.type == type)
            return &n;
    }
    return nullptr;
}

std::optional<ComposeGraph::Edge> ComposeGraph::edgeInto(int nodeId, int port) const
{
    for (const Edge &e : m_state.edges) {
        if (e.toNode == nodeId && e.toPort == port)
            return e;
    }
    return std::nullopt;
}

QList<ComposeGraph::Edge> ComposeGraph::edgesOutOf(int nodeId, int port) const
{
    QList<Edge> out;
    for (const Edge &e : m_state.edges) {
        if (e.fromNode == nodeId && e.fromPort == port)
            out << e;
    }
    return out;
}

bool ComposeGraph::reaches(int from, int to) const
{
    QList<int> stack{from};
    QSet<int> seen;
    while (!stack.isEmpty()) {
        const int n = stack.takeLast();
        if (n == to)
            return true;
        if (seen.contains(n))
            continue;
        seen.insert(n);
        for (const Edge &e : m_state.edges) {
            if (e.fromNode == n)
                stack << e.toNode;
        }
    }
    return false;
}

bool ComposeGraph::canConnect(int fromNode, int fromPort, int toNode, int toPort) const
{
    const Node *from = node(fromNode);
    const Node *to = node(toNode);
    if (!from || !to || fromNode == toNode)
        return false;
    const ComposeNodeDescriptor *fd = ComposeNodeRegistry::find(from->type);
    const ComposeNodeDescriptor *td = ComposeNodeRegistry::find(to->type);
    if (!fd || !td || fromPort < 0 || fromPort >= fd->outputs.size() || toPort < 0 || toPort >= td->inputs.size())
        return false;
    if (fd->outputs.at(fromPort).type != td->inputs.at(toPort).type)
        return false;
    return !reaches(toNode, fromNode);
}

void ComposeGraph::commit(const State &before, const QString &text, const QString &mergeKey)
{
    m_undo.push(new ComposeGraphCommand(this, before, m_state, text, mergeKey));
    emit changed();
}

void ComposeGraph::restore(const State &state)
{
    m_state = state;
    emit changed();
}

int ComposeGraph::addNode(const QString &type, QPointF pos, const QVariantMap &params)
{
    if (!ComposeNodeRegistry::find(type))
        return 0;
    const State before = m_state;
    Node n;
    n.id = m_state.nextId++;
    n.type = type;
    n.pos = pos;
    n.params = ComposeNodeRegistry::defaults(type);
    for (auto it = params.begin(); it != params.end(); ++it)
        n.params.insert(it.key(), it.value());
    m_state.nodes << n;
    commit(before, tr("Add node"));
    return n.id;
}

bool ComposeGraph::removeNode(int id)
{
    if (!node(id))
        return false;
    const State before = m_state;
    m_state.nodes.removeIf([id](const Node &n) { return n.id == id; });
    m_state.edges.removeIf([id](const Edge &e) { return e.fromNode == id || e.toNode == id; });
    commit(before, tr("Remove node"));
    return true;
}

bool ComposeGraph::moveNode(int id, QPointF pos)
{
    const Node *current = node(id);
    if (!current || current->pos == pos)
        return false;
    const State before = m_state;
    mutableNode(id)->pos = pos;
    commit(before, tr("Move node"), QStringLiteral("move:%1").arg(id));
    return true;
}

bool ComposeGraph::connectPorts(int fromNode, int fromPort, int toNode, int toPort)
{
    if (!canConnect(fromNode, fromPort, toNode, toPort))
        return false;
    const State before = m_state;
    m_state.edges.removeIf([&](const Edge &e) { return e.toNode == toNode && e.toPort == toPort; });
    m_state.edges << Edge{fromNode, fromPort, toNode, toPort};
    commit(before, tr("Connect"));
    return true;
}

bool ComposeGraph::disconnectPorts(const Edge &edge)
{
    if (!m_state.edges.contains(edge))
        return false;
    const State before = m_state;
    m_state.edges.removeOne(edge);
    commit(before, tr("Disconnect"));
    return true;
}

bool ComposeGraph::setParam(int id, const QString &name, const QVariant &value)
{
    return setParams(id, {{name, value}});
}

bool ComposeGraph::setParams(int id, const QVariantMap &values)
{
    if (!node(id) || values.isEmpty())
        return false;
    const State before = m_state;
    Node *n = mutableNode(id);
    bool changedAny = false;
    for (auto it = values.begin(); it != values.end(); ++it) {
        if (n->params.value(it.key()) != it.value() || !n->params.contains(it.key())) {
            n->params.insert(it.key(), it.value());
            changedAny = true;
        }
    }
    if (!changedAny)
        return false;
    commit(before, tr("Edit parameter"));
    return true;
}

bool ComposeGraph::setParamSilently(int id, const QString &name, const QVariant &value)
{
    Node *n = mutableNode(id);
    if (!n)
        return false;
    n->params.insert(name, value);
    emit changed();
    return true;
}

QJsonObject ComposeGraph::toJson() const
{
    QJsonArray nodes;
    for (const Node &n : m_state.nodes)
        nodes << QJsonObject{{QStringLiteral("id"), n.id},
                             {QStringLiteral("type"), n.type},
                             {QStringLiteral("x"), n.pos.x()},
                             {QStringLiteral("y"), n.pos.y()},
                             {QStringLiteral("params"), QJsonObject::fromVariantMap(n.params)}};
    QJsonArray edges;
    for (const Edge &e : m_state.edges)
        edges << QJsonObject{{QStringLiteral("fromNode"), e.fromNode},
                             {QStringLiteral("fromPort"), e.fromPort},
                             {QStringLiteral("toNode"), e.toNode},
                             {QStringLiteral("toPort"), e.toPort}};
    return {{QStringLiteral("version"), kVersion},
            {QStringLiteral("nextId"), m_state.nextId},
            {QStringLiteral("nodes"), nodes},
            {QStringLiteral("edges"), edges}};
}

bool ComposeGraph::load(const QJsonObject &json, QString *error)
{
    const auto fail = [error](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    if (json.value(QStringLiteral("version")).toInt(0) < 1)
        return fail(tr("Missing graph version"));
    if (json.value(QStringLiteral("version")).toInt() > kVersion)
        return fail(tr("The graph was saved by a newer version"));

    State next;
    for (const QJsonValue &v : json.value(QStringLiteral("nodes")).toArray()) {
        const QJsonObject o = v.toObject();
        Node n;
        n.id = o.value(QStringLiteral("id")).toInt();
        n.type = o.value(QStringLiteral("type")).toString();
        n.pos = QPointF(o.value(QStringLiteral("x")).toDouble(), o.value(QStringLiteral("y")).toDouble());
        n.params = ComposeNodeRegistry::defaults(n.type);
        const QVariantMap saved = o.value(QStringLiteral("params")).toObject().toVariantMap();
        for (auto it = saved.begin(); it != saved.end(); ++it)
            n.params.insert(it.key(), it.value());
        if (n.id <= 0 || !ComposeNodeRegistry::find(n.type))
            return fail(tr("Unknown node type \"%1\"").arg(n.type));
        for (const Node &other : next.nodes) {
            if (other.id == n.id)
                return fail(tr("Duplicate node id"));
        }
        next.nodes << n;
        next.nextId = std::max(next.nextId, n.id + 1);
    }
    next.nextId = std::max(next.nextId, json.value(QStringLiteral("nextId")).toInt(1));

    const State previous = m_state;
    m_state = next;
    for (const QJsonValue &v : json.value(QStringLiteral("edges")).toArray()) {
        const QJsonObject o = v.toObject();
        const Edge e{o.value(QStringLiteral("fromNode")).toInt(), o.value(QStringLiteral("fromPort")).toInt(),
                     o.value(QStringLiteral("toNode")).toInt(), o.value(QStringLiteral("toPort")).toInt()};
        if (!canConnect(e.fromNode, e.fromPort, e.toNode, e.toPort) || edgeInto(e.toNode, e.toPort)) {
            m_state = previous;
            return fail(tr("Invalid connection"));
        }
        m_state.edges << e;
    }
    m_undo.clear();
    emit changed();
    return true;
}

void ComposeGraph::clear()
{
    m_state = {};
    m_undo.clear();
    emit changed();
}
