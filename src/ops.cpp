#include "ops.h"
#include <cmath>

#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>

#include "bpmnio.h"
#include "otherio.h"
#include "history.h"
#include "layout.h"
#include "renderer.h"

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

// Returns what is wrong, or nothing.
QString mergeProps(const Diagram &d, QVariantMap &props, const QJsonObject &incoming) {
    QString problem;
    for (auto it = incoming.begin(); it != incoming.end(); ++it) {
        if (it.key().startsWith('_'))
            continue;
        if (it.value().isNull() || (it.key() == "color" && it.value().toString().isEmpty())) {
            props.remove(it.key());
        } else if (it.key() == "color") {
            // By id or by name; a colour has to be in the palette first.
            const QString id = d.colorId(it.value().toString());
            if (id.isEmpty()) problem = "no colour \"" + it.value().toString() + "\" in the palette; add it with the \"color\" operation";
            else props.insert("color", id);
        } else if (it.key() == "labels") {
            const QStringList labels = Types::labels(it.value().toVariant());
            if (labels.isEmpty()) props.remove("labels");
            else props.insert("labels", labels);
        } else {
            props.insert(it.key(), it.value().toVariant());
        }
    }
    return problem;
}

}

namespace Ops {

Result apply(Diagram &d, const QJsonArray &ops) {
    Result result;
    bool layout = false, groups = false;
    int visibleBefore = 0;
    for (const auto &n : d.nodes) visibleBefore += !n.hidden();
    QStringList unplaced, newEdges, refold;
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
            groups |= o.value("groups").toBool();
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
            const QString problem = mergeProps(d, n.props, o.value("props").toObject());
            if (!problem.isEmpty()) fail(i, problem);
            Types::normalize(n.type, n.props);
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
            const QString problem = mergeProps(d, e.props, o.value("props").toObject());
            if (!problem.isEmpty()) fail(i, problem);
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
                if (n) Types::normalize(n->type, n->props);
            }
            const QString problem = mergeProps(d, n ? n->props : e->props, o.value("props").toObject());
            if (!problem.isEmpty()) fail(i, problem);
            // Opening or closing a sub-process rearranges what is in it.
            if (n && Types::isSubProcess(n->type) && o.value("props").toObject().contains("collapsed")) {
                refold << id;
            }
            if (n && o.contains("parent")) {
                const QString parent = o.value("parent").toString();
                if (!parent.isEmpty() && (!d.node(parent) || parent == id)) { fail(i, "parent \"" + parent + "\" does not exist"); continue; }
                n->parent = parent;
                if (!o.contains("x")) { unplaced << id; }
            }
            if (n && o.contains("x") && o.contains("y")) n->rect.moveTo(o.value("x").toDouble(), o.value("y").toDouble());
            if (n && o.contains("w") && o.contains("h")) n->rect.setSize(QSizeF(o.value("w").toDouble(), o.value("h").toDouble()));
            if (n) moved.insert(id);
        } else if (op == "color") {
            // Adds a colour to the palette, changes one, or (with
            // "remove") takes it out; what used it goes back to normal.
            const QString name = o.value("name").toString().simplified();
            const QString value = o.value("value").toString();
            QString known = d.colorId(id.isEmpty() ? name : id);
            QVariantList list = d.colors();
            if (o.value("remove").toBool()) {
                if (known.isEmpty()) { fail(i, "no colour \"" + (id.isEmpty() ? name : id) + "\" in the palette"); continue; }
                for (int k = list.size() - 1; k >= 0; --k)
                    if (list[k].toMap().value("id").toString() == known) list.removeAt(k);
                for (auto &node : d.nodes) if (node.props.value("color").toString() == known) node.props.remove("color");
                for (auto &edge : d.edges) if (edge.props.value("color").toString() == known) edge.props.remove("color");
            } else if (known.isEmpty()) {
                if (name.isEmpty() || !QColor::isValidColorName(value)) { fail(i, "a new colour needs a \"name\" and a \"value\" like \"#3D8BE8\""); continue; }
                known = id;
                for (int k = 1; known.isEmpty() || !d.colorId(known).isEmpty(); ++k) known = QString("c%1").arg(k);
                list << QVariantMap{{"id", known}, {"name", name}, {"color", QColor(value).name()}};
            } else {
                if (!value.isEmpty() && !QColor::isValidColorName(value)) { fail(i, "\"" + value + "\" is not a colour"); continue; }
                for (auto &v : list) {
                    QVariantMap entry = v.toMap();
                    if (entry.value("id").toString() != known) continue;
                    if (!name.isEmpty()) entry["name"] = name;
                    if (!value.isEmpty()) entry["color"] = QColor(value).name();
                    v = entry;
                }
            }
            d.setColors(list);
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
    // A decision that shows its rules in the diagram is as big as they are.
    QStringList fit;
    for (auto &n : d.nodes) {
        if (n.type != "dmn:decision" || !n.props.contains("expanded"))
            continue;
        if (!n.props.value("expanded").toBool() || !n.props.contains("table")) { n.props.remove("expanded"); continue; }
        const QSizeF size = Render::expandedSize(n);
        if (std::abs(n.rect.width() - std::ceil(size.width())) < 1 && std::abs(n.rect.height() - std::ceil(size.height())) < 1)
            continue;
        fit << n.id;
    }
    // Sizes come first: an arrangement of the whole works with them, and a
    // shape without a place yet has nobody to push aside.
    for (const QString &id : fit) {
        const QSizeF size = Render::expandedSize(*d.node(id));
        if (layout || unplaced.contains(id)) d.node(id)->rect.setSize(QSizeF(std::ceil(size.width()), std::ceil(size.height())));
        else Layout::resizeInPlace(d, id, size);
    }
    // A step added to a stage has to fit inside it, and the stage inside
    // its case: boxes in boxes are arranged as a whole.
    for (const QString &id : unplaced) {
        const Node *n = d.node(id), *parent = n ? d.node(n->parent) : nullptr;
        layout |= n && (Types::isFrame(n->type) || (parent && Types::isFrame(parent->type)));
    }
    if (layout || (visibleBefore == 0 && !unplaced.isEmpty())) {
        if (groups) Layout::groupDecisions(d);
        else Layout::autoLayout(d);
    } else {
        Layout::placeNew(d, unplaced);
        for (auto &e : d.edges)
            if ((newEdges.contains(e.id) && e.points.size() < 2) || moved.contains(e.source) || moved.contains(e.target))
                Layout::routeEdge(d, e);
    }
    // Last, once everything has its place.
    for (const QString &id : refold) {
        const Node *n = d.node(id);
        if (!n) continue;
        if (n->props.value("collapsed").toBool()) Layout::closeSubProcess(d, id);
        else Layout::openSubProcess(d, id);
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
        "  {\"op\":\"color\",\"name\":\"Urgent\",\"value\":\"#E5534B\"}   adds a palette colour, or changes the one of that name; "
        "\"remove\":true deletes it\n"
        "  {\"op\":\"layout\"}   re-arranges the whole diagram; in a decision model, \"groups\":true also draws a\n"
        "                    group (dmn:group) around each decision with its inputs and knowledge sources\n"
        "  {\"op\":\"clear\"}    removes everything, to start a new diagram\n"
        "Rules: ids are unique, without spaces. `parent` is the id of a lane, pool (bpmn:participant) or sub-process; "
        "create pools and lanes before what goes in them (a lane's parent is its pool). Leave out coordinates: "
        "elements are placed automatically. Add {\"op\":\"layout\"} whenever you add pools or lanes, add more than "
        "three elements, or restructure the flow. `connect` picks the connection type itself (sequence flow inside "
        "a pool, message flow between pools, association to annotations); set \"type\" only to override it. "
        "Deleting an element deletes its flows.\n"
        "Props: events take \"eventDefinition\" (message, timer, error, escalation, signal, conditional, link, "
        "compensate, cancel, terminate, multiple) and \"interrupting\" (false for non-interrupting); activities take "
        "\"marker\" (loop, parallel, sequential); sub-processes take \"collapsed\" (false opens one up and arranges its steps inside, true closes it); boundary events take "
        "\"attachedTo\" (activity id); flows take \"default\" and \"conditional\" (true/false). Every element and "
        "flow takes \"notes\" (free Markdown: background, rules, open questions) and \"data\" (the data it uses "
        "or produces, one field per line, e.g. \"orderId: string - the shop's order number\"); read them as part "
        "of the model. A dmn:decision takes \"table\": {\"hitPolicy\":\"FIRST\",\"inputs\":[{\"label\":\"Loyalty\",\"expression\":\"loyalty\"}],"
        "\"outputs\":[{\"label\":\"Discount\",\"name\":\"discount\"}],\"rules\":[[\"\\\"gold\\\"\",\"15\"]]} with one cell per input "
        "and output in every rule, or \"expression\" for a literal expression; \"expanded\":true shows the table inside the shape in the diagram. Every element and flow also takes \"labels\" (a list of short tags, "
        "e.g. [\"manual\",\"GDPR\"]) and \"color\" (the id or name of a colour in the palette, listed as \"colors\" "
        "with the diagram; null takes the colour off; a colour that is not in the palette has to be added first). "
        "Any element takes \"link\": the path of another file of the project it "
        "leads to (the diagram a call activity runs, the .dmn file behind a business rule task, a note). "
        "A bpmn:sticker is a sticky note placed on the diagram for the reader: its name is the text, "
        "\"sticker\" its colour (yellow, green, blue, pink, orange).\n"
        "Element types by group:%1\n").arg(types);
}

}

namespace Files {

bool read(const QByteArray &data, Diagram &diagram, QString *error) {
    if (data.trimmed().startsWith('{')) {
        const QJsonDocument doc = QJsonDocument::fromJson(data);
        if (!doc.isObject() || doc.object().value("format") != "swimlane")
            return false;
        diagram = Diagram::fromJson(doc.object());
        return true;
    }
    if (DmnIO::isDmn(data)) return DmnIO::load(data, diagram, error);
    if (CmmnIO::isCmmn(data)) return CmmnIO::load(data, diagram, error);
    return BpmnIO::load(data, diagram, error);
}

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
    } else if (DmnIO::isDmn(data) ? !DmnIO::load(data, diagram, error)
               : CmmnIO::isCmmn(data) ? !CmmnIO::load(data, diagram, error) : !BpmnIO::load(data, diagram, error)) {
        return false;
    }
    if (diagram.name.isEmpty())
        diagram.name = QFileInfo(path).completeBaseName();
    // In a project the project's palette counts, not the copy in the file.
    // Colours that came in from another tool join it, though.
    // A colour the file uses and the project does not know joins it too:
    // the file was coloured elsewhere (a command, another copy of the
    // project). Only a colour that was deleted from the project stays gone.
    QVariantList shared, removed, own = diagram.meta.value("colors").toList();
    const bool project = Palette::read(Palette::home(path), &shared, &removed);
    QSet<QString> used;
    for (const auto &n : diagram.nodes) used << n.props.value("color").toString();
    for (const auto &e : diagram.edges) used << e.props.value("color").toString();
    auto among = [](const QVariantList &list, const QVariantMap &entry) {
        for (const auto &v : list)
            if (v.toMap().value("id") == entry.value("id")
                && QColor(v.toMap().value("color").toString()) == QColor(entry.value("color").toString()))
                return true;
        return false;
    };
    QHash<QString, QString> renamed;
    for (auto &v : own) {
        QVariantMap entry = v.toMap();
        const bool foreign = entry.take("imported").toBool();
        const bool stray = project && used.contains(entry.value("id").toString())
                           && !among(shared, entry) && !among(removed, entry);
        v = entry;
        if (!foreign && !stray) continue;
        if (!project) continue;
        QString id;
        for (const auto &s : shared)
            if (QColor(s.toMap().value("color").toString()) == QColor(entry.value("color").toString()))
                id = s.toMap().value("id").toString();
        if (id.isEmpty()) {
            id = entry.value("id").toString();
            auto taken = [&](const QString &candidate) {
                for (const auto &s : shared) if (s.toMap().value("id").toString() == candidate) return true;
                return false;
            };
            for (int k = 1; taken(id); ++k) id = QString("c%1").arg(k);
            QVariantMap added = entry;
            added["id"] = id;
            shared << added;
        }
        renamed[entry.value("id").toString()] = id;
    }
    if (project) {
        for (auto &n : diagram.nodes)
            if (renamed.contains(n.props.value("color").toString())) n.props["color"] = renamed.value(n.props.value("color").toString());
        for (auto &e : diagram.edges)
            if (renamed.contains(e.props.value("color").toString())) e.props["color"] = renamed.value(e.props.value("color").toString());
        diagram.setColors(shared);
    } else if (diagram.meta.contains("colors")) {
        diagram.setColors(own);
    }
    Layout::finishImport(diagram);
    return true;
}

bool save(const QString &path, const Diagram &diagram, QString *error) {
    QByteArray data;
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == "swim") {
        data = QJsonDocument(diagram.toJson()).toJson(QJsonDocument::Indented);
    } else if (suffix == "dmn") {
        data = DmnIO::save(diagram, error);
        if (data.isEmpty())
            return false;
    } else if (suffix == "cmmn") {
        data = CmmnIO::save(diagram, error);
        if (data.isEmpty())
            return false;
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
