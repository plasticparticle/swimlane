#include "ops.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>

#include "bpmnio.h"
#include "layout.h"

namespace {

QString prefixFor(const QString &type) {
    QString name = type.section(':', 1);
    if (name.isEmpty()) name = "Element";
    name[0] = name[0].toUpper();
    if (name.endsWith("Task")) return "Task";
    if (name.endsWith("Gateway")) return "Gateway";
    if (name.endsWith("Event")) return "Event";
    return name;
}

void mergeProps(QVariantMap &props, const QJsonObject &incoming) {
    for (auto it = incoming.begin(); it != incoming.end(); ++it) {
        if (it.key().startsWith('_'))
            continue;
        if (it.value().isNull()) props.remove(it.key());
        else props.insert(it.key(), it.value().toVariant());
    }
}

}

namespace Ops {

Result apply(Diagram &d, const QJsonArray &ops) {
    Result result;
    bool layout = false;
    int visibleBefore = 0;
    for (const auto &n : d.nodes) visibleBefore += !n.hidden();
    QStringList unplaced, newEdges;
    QSet<QString> moved;
    auto fail = [&](int index, const QString &message) {
        result.errors << QString("#%1: %2").arg(index + 1).arg(message);
    };

    for (int i = 0; i < ops.size(); ++i) {
        const QJsonObject o = ops[i].toObject();
        const QString op = o.value("op").toString();
        const QString id = o.value("id").toString();
        if (op == "layout") {
            layout = true;
        } else if (op == "clear") {
            d.nodes.clear();
            d.edges.clear();
            visibleBefore = 0;
        } else if (op == "add") {
            const QString type = o.value("type").toString();
            const TypeInfo *info = Types::info(type);
            if (!info || info->edge) { fail(i, "unknown element type \"" + type + "\""); continue; }
            if (!id.isEmpty() && d.contains(id)) { fail(i, "id \"" + id + "\" is already used"); continue; }
            QString parent = o.value("parent").toString(o.value("lane").toString());
            if (!parent.isEmpty() && !d.node(parent)) { fail(i, "parent \"" + parent + "\" does not exist"); continue; }
            Node n;
            n.id = id.isEmpty() ? d.freshId(prefixFor(type)) : id;
            n.type = type;
            n.name = o.value("name").toString();
            n.parent = parent;
            mergeProps(n.props, o.value("props").toObject());
            n.rect = QRectF(0, 0, o.value("w").toDouble(info->w), o.value("h").toDouble(info->h));
            if (o.contains("x") && o.contains("y")) {
                n.rect.moveTo(o.value("x").toDouble(), o.value("y").toDouble());
            } else {
                unplaced << n.id;
                layout |= Types::isContainer(type);
            }
            d.nodes << n;
        } else if (op == "connect") {
            const QString from = o.value("from").toString(), to = o.value("to").toString();
            const Node *s = d.node(from), *t = d.node(to);
            if (!s || !t) { fail(i, "cannot connect \"" + from + "\" to \"" + to + "\": no such element"); continue; }
            if (!id.isEmpty() && d.contains(id)) { fail(i, "id \"" + id + "\" is already used"); continue; }
            QString type = o.value("type").toString();
            if (type.isEmpty())
                type = Types::edgeTypeFor(s->type, t->type, d.rootOf(from) == d.rootOf(to)
                                          || d.node(d.rootOf(from))->type != "bpmn:participant");
            if (!Types::isEdge(type)) { fail(i, "unknown connection type \"" + type + "\""); continue; }
            Edge e;
            e.id = id.isEmpty() ? d.freshId("Flow") : id;
            e.type = type;
            e.name = o.value("name").toString();
            e.source = from;
            e.target = to;
            mergeProps(e.props, o.value("props").toObject());
            d.edges << e;
            newEdges << e.id;
        } else if (op == "rename" || op == "set" || op == "move") {
            Node *n = d.node(id);
            Edge *e = n ? nullptr : d.edge(id);
            if (!n && !e) { fail(i, "no element \"" + id + "\""); continue; }
            if (o.contains("name")) (n ? n->name : e->name) = o.value("name").toString();
            if (o.contains("type")) {
                const QString type = o.value("type").toString();
                if (!Types::info(type) || Types::isEdge(type) != (e != nullptr)) { fail(i, "\"" + id + "\" cannot become \"" + type + "\""); continue; }
                (n ? n->type : e->type) = type;
            }
            mergeProps(n ? n->props : e->props, o.value("props").toObject());
            if (n && o.contains("parent")) {
                const QString parent = o.value("parent").toString();
                if (!parent.isEmpty() && (!d.node(parent) || parent == id)) { fail(i, "parent \"" + parent + "\" does not exist"); continue; }
                n->parent = parent;
                if (!o.contains("x")) { unplaced << id; }
            }
            if (n && o.contains("x") && o.contains("y")) n->rect.moveTo(o.value("x").toDouble(), o.value("y").toDouble());
            if (n && o.contains("w") && o.contains("h")) n->rect.setSize(QSizeF(o.value("w").toDouble(), o.value("h").toDouble()));
            if (n) moved.insert(id);
        } else if (op == "delete") {
            if (d.node(id)) d.removeNode(id);
            else if (d.edge(id)) d.removeEdge(id);
            else { fail(i, "no element \"" + id + "\""); continue; }
        } else {
            fail(i, "unknown operation \"" + op + "\"");
            continue;
        }
        ++result.applied;
    }

    // New elements arrive without coordinates. A few are fitted in next to
    // their neighbours; a new or rebuilt diagram is laid out as a whole.
    if (layout || (visibleBefore == 0 && !unplaced.isEmpty())) {
        Layout::autoLayout(d);
    } else {
        Layout::placeNew(d, unplaced);
        for (auto &e : d.edges)
            if ((newEdges.contains(e.id) && e.points.size() < 2) || moved.contains(e.source) || moved.contains(e.target))
                Layout::routeEdge(d, e);
    }
    return result;
}

QJsonArray check(const Diagram &d) {
    QJsonArray issues;
    auto add = [&](const QString &level, const QString &id, const QString &message) {
        issues << QJsonObject{{"level", level}, {"id", id}, {"message", message}};
    };
    for (const auto &e : d.edges) {
        if (!d.node(e.source)) add("error", e.id, QString("Flow %1 starts at \"%2\", which does not exist.").arg(e.id, e.source));
        if (!d.node(e.target)) add("error", e.id, QString("Flow %1 ends at \"%2\", which does not exist.").arg(e.id, e.target));
    }
    for (const auto &n : d.nodes) {
        const bool flowNode = Types::isEvent(n.type) || Types::isActivity(n.type) || Types::isGateway(n.type);
        if (!flowNode)
            continue;
        int in = 0, out = 0;
        for (const auto &e : d.edges) {
            if (Types::isAuxEdge(e.type) && e.type != "bpmn:messageFlow") continue;
            in += e.target == n.id;
            out += e.source == n.id;
        }
        const QString label = n.name.isEmpty() ? n.id : "\"" + n.name + "\"";
        const Node *parent = d.node(n.parent);
        const bool eventSub = parent && parent->props.value("triggeredByEvent").toBool();
        if (in == 0 && n.type != "bpmn:startEvent" && n.type != "bpmn:boundaryEvent" && !eventSub
            && !n.props.value("triggeredByEvent").toBool())
            add("warning", n.id, QString("%1 has no incoming flow.").arg(label));
        if (out == 0 && n.type != "bpmn:endEvent" && !n.props.value("triggeredByEvent").toBool())
            add("warning", n.id, QString("%1 has no outgoing flow.").arg(label));
        if (Types::isActivity(n.type) && n.name.trimmed().isEmpty())
            add("warning", n.id, QString("Activity %1 has no name.").arg(n.id));
        if (Types::isGateway(n.type) && in <= 1 && out <= 1)
            add("warning", n.id, QString("Gateway %1 neither splits nor joins the flow.").arg(label));
    }
    return issues;
}

QString spec() {
    QString types;
    QString category;
    for (const auto &t : Types::all()) {
        if (category != t.category) {
            category = t.category;
            types += QString("\n%1: ").arg(category);
        } else {
            types += ", ";
        }
        types += t.type;
    }
    return QStringLiteral(
        "Operations are a JSON array, applied in order:\n"
        "  {\"op\":\"add\",\"id\":\"Task_Check\",\"type\":\"bpmn:userTask\",\"name\":\"Check order\",\"parent\":\"Lane_Sales\"}\n"
        "  {\"op\":\"connect\",\"from\":\"Task_Check\",\"to\":\"Gateway_Ok\",\"name\":\"optional label\"}\n"
        "  {\"op\":\"rename\",\"id\":\"Task_Check\",\"name\":\"Check the order\"}\n"
        "  {\"op\":\"set\",\"id\":\"Task_Check\",\"type\":\"bpmn:serviceTask\",\"parent\":\"Lane_IT\",\"props\":{\"marker\":\"loop\"}}\n"
        "  {\"op\":\"delete\",\"id\":\"Task_Old\"}\n"
        "  {\"op\":\"layout\"}   re-arranges the whole diagram\n"
        "  {\"op\":\"clear\"}    removes everything, to start a new diagram\n"
        "Rules: ids are unique, without spaces. `parent` is the id of a lane, pool (bpmn:participant) or sub-process; "
        "create pools and lanes before what goes in them (a lane's parent is its pool). Leave out coordinates: "
        "elements are placed automatically. Add {\"op\":\"layout\"} whenever you add pools or lanes, add more than "
        "three elements, or restructure the flow. `connect` picks the connection type itself (sequence flow inside "
        "a pool, message flow between pools, association to annotations); set \"type\" only to override it. "
        "Deleting an element deletes its flows.\n"
        "Props: events take \"eventDefinition\" (message, timer, error, escalation, signal, conditional, link, "
        "compensate, cancel, terminate, multiple) and \"interrupting\" (false for non-interrupting); activities take "
        "\"marker\" (loop, parallel, sequential); sub-processes take \"collapsed\"; boundary events take "
        "\"attachedTo\" (activity id); flows take \"default\" and \"conditional\" (true/false).\n"
        "Element types by group:%1\n").arg(types);
}

}

namespace Files {

bool load(const QString &path, Diagram &diagram, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = QCoreApplication::translate("Files", "Could not open %1: %2").arg(path, file.errorString());
        return false;
    }
    const QByteArray data = file.readAll();
    if (data.trimmed().startsWith('{')) {
        QJsonParseError parse;
        const QJsonDocument doc = QJsonDocument::fromJson(data, &parse);
        if (!doc.isObject() || doc.object().value("format") != "swimlane") {
            if (error) *error = QCoreApplication::translate("Files", "%1 is not a Swimlane diagram.").arg(path);
            return false;
        }
        diagram = Diagram::fromJson(doc.object());
    } else if (!BpmnIO::load(data, diagram, error)) {
        return false;
    }
    if (diagram.name.isEmpty())
        diagram.name = QFileInfo(path).completeBaseName();
    Layout::finishImport(diagram);
    return true;
}

bool save(const QString &path, const Diagram &diagram, QString *error) {
    QByteArray data;
    if (QFileInfo(path).suffix().toLower() == "swim") {
        data = QJsonDocument(diagram.toJson()).toJson(QJsonDocument::Indented);
    } else {
        data = BpmnIO::save(diagram, error);
        if (data.isEmpty())
            return false;
    }
    // QSaveFile writes beside the target and renames over it.
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        if (error) *error = QCoreApplication::translate("Files", "Could not write %1: %2").arg(path, file.errorString());
        return false;
    }
    return true;
}

}
