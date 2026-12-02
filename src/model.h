#pragma once

#include <QColor>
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
bool isArtifact(const QString &type);
bool isGroup(const QString &type);       // a dashed outline around what belongs together
bool isFrame(const QString &type);       // a case or stage, which holds what is drawn in it
QString family(const QString &type);     // bpmn, dmn, cmmn, or other    // annotations, groups, data
bool isAuxEdge(const QString &type);     // edges that do not order the flow
bool labelOutside(const QString &type);  // the name sits below the shape
bool isDecision(const QString &type);
// A sticky note is a text annotation with a colour, so it survives in a
// BPMN file; "bpmn:sticker" is only the name it is created under.
void normalize(QString &type, QVariantMap &props);
bool isSticker(const QString &type, const QVariantMap &props);
// Notes, a data description, or labels are stored with the element.
bool hasDetails(const QVariantMap &props);
// Labels arrive as a list or as one comma-separated text; this is the
// tidy list either way: trimmed, without empties or repeats.
QStringList labels(const QVariant &value);
QStringList labelsOf(const QVariantMap &props);    // diamonds and connector circles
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
    // The steps drawn inside a sub-process; events on its border are not.
    int stepsInside(const QString &id) const;
    QString rootOf(const QString &id) const;
    void removeNode(const QString &id);
    void removeEdge(const QString &id);
    QRectF bounds() const;
    bool hasNonBpmn() const;

    // The palette: colours with a name, which elements refer to by id
    // (`color` in their props). A diagram that never touched its palette
    // offers a starter set.
    QVariantList colors() const;
    void setColors(const QVariantList &colors);
    bool usesColors() const;
    // The colour an element is drawn in; invalid means the usual one.
    QColor colorOf(const QVariantMap &props) const;
    QString colorName(const QVariantMap &props) const;
    // The id of a palette colour given its id or its name; empty if unknown.
    QString colorId(const QString &idOrName) const;
    // Elements and flows that match every word of the query, in their
    // name, type, notes, data, labels, or the name of their colour.
    QStringList find(const QString &query) const;

    QJsonObject toJson() const;
    static Diagram fromJson(const QJsonObject &object);
    // What an assistant needs to reason about the process: no geometry and no
    // preserved XML, so a large diagram still fits in a prompt.
    QJsonObject describe() const;
};
