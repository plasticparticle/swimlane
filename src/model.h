#pragma once

#include <QJsonObject>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

// One diagram is a flat list of nodes and edges. Containment (pool > lane >
// node, sub-process > node) is the `parent` id, so moving, deleting, and
// exporting all walk the same relation. Everything specific to a notation
// lives in `type` ("bpmn:userTask", "epc:event") and `props`.
struct Node {
    QString id, type, name, parent;
    QRectF rect;
    QVariantMap props;

    bool hidden() const { return props.value("hidden").toBool(); }
};

struct Edge {
    QString id, type, name, source, target;
    QVector<QPointF> points;
    QVariantMap props;
};

struct TypeInfo {
    QString type;
    const char *label;
    const char *category;
    double w, h;
    bool edge;
};

namespace Types {
const QVector<TypeInfo> &all();
const TypeInfo *info(const QString &type);
QString label(const QString &type);
bool isEdge(const QString &type);
bool isBpmn(const QString &type);
bool isEvent(const QString &type);
bool isGateway(const QString &type);
bool isActivity(const QString &type);
bool isSubProcess(const QString &type);
bool isContainer(const QString &type);   // pools and lanes
bool isArtifact(const QString &type);    // annotations, groups, data
bool isAuxEdge(const QString &type);     // edges that do not order the flow
bool labelOutside(const QString &type);  // the name sits below the shape
bool isDecision(const QString &type);    // diamonds and connector circles
QString edgeTypeFor(const QString &sourceType, const QString &targetType, bool samePool);
}

struct Diagram {
    QString name;
    QVector<Node> nodes;
    QVector<Edge> edges;
    QVariantMap meta;

    int nodeIndex(const QString &id) const;
    int edgeIndex(const QString &id) const;
    Node *node(const QString &id);
    const Node *node(const QString &id) const;
    Edge *edge(const QString &id);
    const Edge *edge(const QString &id) const;
    bool contains(const QString &id) const { return nodeIndex(id) >= 0 || edgeIndex(id) >= 0; }

    QString freshId(const QString &prefix) const;
    // Everything that moves and dies with a node: its children, and the
    // boundary events attached to it or to any of them.
    QStringList descendants(const QString &id) const;
    QString rootOf(const QString &id) const;
    void removeNode(const QString &id);
    void removeEdge(const QString &id);
    QRectF bounds() const;
    bool hasNonBpmn() const;

    QJsonObject toJson() const;
    static Diagram fromJson(const QJsonObject &object);
    // What an assistant needs to reason about the process: no geometry and no
    // preserved XML, so a large diagram still fits in a prompt.
    QJsonObject describe() const;
};
