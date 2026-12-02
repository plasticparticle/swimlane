#include "model.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>

namespace {
#define T(type, label, category, w, h) {QStringLiteral(type), QT_TRANSLATE_NOOP("Types", label), QT_TRANSLATE_NOOP("Types", category), w, h, false}
#define E(type, label) {QStringLiteral(type), QT_TRANSLATE_NOOP("Types", label), QT_TRANSLATE_NOOP("Types", "Connections"), 0, 0, true}
const QVector<TypeInfo> kTypes = {
    T("bpmn:startEvent", "Start event", "Events", 36, 36),
    T("bpmn:intermediateCatchEvent", "Intermediate catch event", "Events", 36, 36),
    T("bpmn:intermediateThrowEvent", "Intermediate throw event", "Events", 36, 36),
    T("bpmn:boundaryEvent", "Boundary event", "Events", 36, 36),
    T("bpmn:endEvent", "End event", "Events", 36, 36),

    T("bpmn:task", "Task", "Activities", 120, 80),
    T("bpmn:userTask", "User task", "Activities", 120, 80),
    T("bpmn:serviceTask", "Service task", "Activities", 120, 80),
    T("bpmn:scriptTask", "Script task", "Activities", 120, 80),
    T("bpmn:sendTask", "Send task", "Activities", 120, 80),
    T("bpmn:receiveTask", "Receive task", "Activities", 120, 80),
    T("bpmn:manualTask", "Manual task", "Activities", 120, 80),
    T("bpmn:businessRuleTask", "Business rule task", "Activities", 120, 80),
    T("bpmn:callActivity", "Call activity", "Activities", 120, 80),
    T("bpmn:subProcess", "Sub-process", "Activities", 120, 80),
    T("bpmn:transaction", "Transaction", "Activities", 120, 80),
    T("bpmn:adHocSubProcess", "Ad-hoc sub-process", "Activities", 120, 80),

    T("bpmn:exclusiveGateway", "Exclusive gateway", "Gateways", 50, 50),
    T("bpmn:parallelGateway", "Parallel gateway", "Gateways", 50, 50),
    T("bpmn:inclusiveGateway", "Inclusive gateway", "Gateways", 50, 50),
    T("bpmn:eventBasedGateway", "Event-based gateway", "Gateways", 50, 50),
    T("bpmn:complexGateway", "Complex gateway", "Gateways", 50, 50),

    T("bpmn:dataObjectReference", "Data object", "Data & artifacts", 36, 50),
    T("bpmn:dataStoreReference", "Data store", "Data & artifacts", 50, 50),
    T("bpmn:textAnnotation", "Text annotation", "Data & artifacts", 160, 50),
    T("bpmn:group", "Group", "Data & artifacts", 300, 200),
    T("bpmn:sticker", "Sticky note", "Data & artifacts", 170, 120),

    T("bpmn:participant", "Pool", "Pools & lanes", 800, 250),
    T("bpmn:lane", "Lane", "Pools & lanes", 770, 125),

    T("bpmn:choreographyTask", "Choreography task", "Choreography", 120, 100),
    T("bpmn:conversation", "Conversation", "Choreography", 60, 52),

    T("epc:event", "Event", "EPC", 130, 60),
    T("epc:function", "Function", "EPC", 130, 60),
    T("epc:xor", "XOR connector", "EPC", 40, 40),
    T("epc:and", "AND connector", "EPC", 40, 40),
    T("epc:or", "OR connector", "EPC", 40, 40),
    T("epc:orgUnit", "Organisational unit", "EPC", 130, 54),
    T("epc:infoSystem", "Information system", "EPC", 130, 54),
    T("epc:interface", "Process interface", "EPC", 130, 60),

    T("flow:terminator", "Start / end", "Flowchart", 120, 50),
    T("flow:process", "Process step", "Flowchart", 130, 60),
    T("flow:decision", "Decision", "Flowchart", 120, 80),
    T("flow:io", "Input / output", "Flowchart", 130, 60),
    T("flow:document", "Document", "Flowchart", 130, 70),
    T("flow:database", "Database", "Flowchart", 80, 80),
    T("flow:subroutine", "Subroutine", "Flowchart", 130, 60),
    T("flow:connector", "Connector", "Flowchart", 36, 36),

    T("vc:start", "Chain start", "Value chain", 160, 64),
    T("vc:chevron", "Chain step", "Value chain", 160, 64),

    T("dmn:decision", "Decision", "Decision requirements", 160, 70),
    T("dmn:inputData", "Input data", "Decision requirements", 150, 50),
    T("dmn:businessKnowledgeModel", "Business knowledge", "Decision requirements", 160, 60),
    T("dmn:knowledgeSource", "Knowledge source", "Decision requirements", 150, 64),
    T("dmn:group", "Group", "Decision requirements", 300, 200),

    T("cmmn:casePlan", "Case", "Case model", 520, 320),
    T("cmmn:stage", "Stage", "Case model", 320, 200),
    T("cmmn:humanTask", "Human task", "Case model", 120, 80),
    T("cmmn:processTask", "Process task", "Case model", 120, 80),
    T("cmmn:caseTask", "Case task", "Case model", 120, 80),
    T("cmmn:decisionTask", "Decision task", "Case model", 120, 80),
    T("cmmn:task", "Task", "Case model", 120, 80),
    T("cmmn:milestone", "Milestone", "Case model", 120, 40),
    T("cmmn:eventListener", "Event listener", "Case model", 36, 36),
    T("cmmn:timerListener", "Timer listener", "Case model", 36, 36),
    T("cmmn:userListener", "User listener", "Case model", 36, 36),
    T("cmmn:caseFileItem", "Case file item", "Case model", 60, 70),
    T("cmmn:entryCriterion", "Entry criterion", "Case model", 20, 28),
    T("cmmn:exitCriterion", "Exit criterion", "Case model", 20, 28),

    E("dmn:informationRequirement", "Information requirement"),
    E("dmn:knowledgeRequirement", "Knowledge requirement"),
    E("dmn:authorityRequirement", "Authority requirement"),
    E("cmmn:connector", "Connector"),
    E("bpmn:sequenceFlow", "Sequence flow"),
    E("bpmn:messageFlow", "Message flow"),
    E("bpmn:association", "Association"),
    E("bpmn:dataInputAssociation", "Data input"),
    E("bpmn:dataOutputAssociation", "Data output"),
    E("flow:line", "Connection"),
};
#undef T
#undef E
}

namespace Types {

const QVector<TypeInfo> &all() { return kTypes; }

const TypeInfo *info(const QString &type) {
    for (const auto &t : kTypes)
        if (t.type == type)
            return &t;
    return nullptr;
}

QString label(const QString &type) {
    const TypeInfo *t = info(type);
    return t ? QCoreApplication::translate("Types", t->label) : type;
}

bool isEdge(const QString &type) { const TypeInfo *t = info(type); return t && t->edge; }
bool isBpmn(const QString &type) { return type.startsWith("bpmn:"); }
bool isEvent(const QString &type) { return isBpmn(type) && type.endsWith("Event"); }
bool isGateway(const QString &type) { return isBpmn(type) && type.endsWith("Gateway"); }
bool isSubProcess(const QString &type) {
    return type == "bpmn:subProcess" || type == "bpmn:transaction" || type == "bpmn:adHocSubProcess";
}
bool isActivity(const QString &type) {
    return isBpmn(type) && type != "bpmn:choreographyTask"
        && (type.endsWith("Task") || type == "bpmn:task" || type == "bpmn:callActivity" || isSubProcess(type));
}
bool isContainer(const QString &type) { return type == "bpmn:participant" || type == "bpmn:lane"; }
bool isArtifact(const QString &type) {
    return type == "bpmn:textAnnotation" || isGroup(type) || type == "bpmn:dataObjectReference"
        || type == "bpmn:dataStoreReference";
}
bool isGroup(const QString &type) { return type == "bpmn:group" || type == "dmn:group"; }
bool isFrame(const QString &type) { return type == "cmmn:casePlan" || type == "cmmn:stage"; }
QString family(const QString &type) {
    const QString prefix = type.section(':', 0, 0);
    return prefix == "dmn" || prefix == "cmmn" ? prefix : prefix == "bpmn" ? prefix : QString("other");
}
bool isAuxEdge(const QString &type) {
    return type == "bpmn:messageFlow" || type == "bpmn:association" || type == "bpmn:dataInputAssociation"
        || type == "bpmn:dataOutputAssociation";
}
bool labelOutside(const QString &type) {
    return isEvent(type) || isGateway(type) || type == "bpmn:dataObjectReference" || type == "bpmn:dataStoreReference"
        || type == "bpmn:conversation" || type == "flow:connector" || type.endsWith("Listener") || type == "cmmn:caseFileItem";
}
bool isDecision(const QString &type) {
    return isGateway(type) || type == "flow:decision" || type == "epc:xor" || type == "epc:and" || type == "epc:or";
}

void normalize(QString &type, QVariantMap &props) {
    if (type == "bpmn:sticker") {
        type = "bpmn:textAnnotation";
        if (!props.contains("sticker")) props["sticker"] = "yellow";
    }
}
bool isSticker(const QString &type, const QVariantMap &props) {
    return type == "bpmn:sticker" || (type == "bpmn:textAnnotation" && props.contains("sticker"));
}
bool hasDetails(const QVariantMap &props) {
    return !props.value("notes").toString().trimmed().isEmpty() || !props.value("data").toString().trimmed().isEmpty()
        || !labelsOf(props).isEmpty();
}
QStringList labels(const QVariant &value) {
    QStringList raw;
    if (value.typeId() == QMetaType::QString) raw = value.toString().split(QRegularExpression("[,;\\n]"));
    else for (const auto &v : value.toList()) raw << v.toString().split(QRegularExpression("[,;\\n]"));
    QStringList result;
    for (const QString &part : raw) {
        const QString label = part.simplified();
        bool known = false;
        for (const QString &have : result) known |= have.compare(label, Qt::CaseInsensitive) == 0;
        if (!label.isEmpty() && !known) result << label;
    }
    return result;
}
QStringList labelsOf(const QVariantMap &props) {
    return props.contains("labels") ? labels(props.value("labels")) : QStringList();
}

QString edgeTypeFor(const QString &s, const QString &t, bool samePool) {
    if (s == "bpmn:textAnnotation" || t == "bpmn:textAnnotation" || s == "bpmn:group" || t == "bpmn:group")
        return "bpmn:association";
    const bool sData = s.startsWith("bpmn:data"), tData = t.startsWith("bpmn:data");
    if (sData && !tData) return "bpmn:dataInputAssociation";
    if (tData && !sData) return "bpmn:dataOutputAssociation";
    if (sData && tData) return "bpmn:association";
    if (isBpmn(s) && isBpmn(t))
        return samePool && !isContainer(s) && !isContainer(t) ? "bpmn:sequenceFlow" : "bpmn:messageFlow";
    if (s.startsWith("dmn:") && t.startsWith("dmn:")) {
        if (s == "dmn:knowledgeSource" || t == "dmn:knowledgeSource") return "dmn:authorityRequirement";
        if (s == "dmn:businessKnowledgeModel") return "dmn:knowledgeRequirement";
        return "dmn:informationRequirement";
    }
    if (s.startsWith("cmmn:") && t.startsWith("cmmn:"))
        return "cmmn:connector";
    return "flow:line";
}

}

int Diagram::nodeIndex(const QString &id) const {
    for (int i = 0; i < nodes.size(); ++i)
        if (nodes[i].id == id)
            return i;
    return -1;
}

int Diagram::edgeIndex(const QString &id) const {
    for (int i = 0; i < edges.size(); ++i)
        if (edges[i].id == id)
            return i;
    return -1;
}

Node *Diagram::node(const QString &id) { const int i = nodeIndex(id); return i < 0 ? nullptr : &nodes[i]; }
const Node *Diagram::node(const QString &id) const { const int i = nodeIndex(id); return i < 0 ? nullptr : &nodes[i]; }
Edge *Diagram::edge(const QString &id) { const int i = edgeIndex(id); return i < 0 ? nullptr : &edges[i]; }
const Edge *Diagram::edge(const QString &id) const { const int i = edgeIndex(id); return i < 0 ? nullptr : &edges[i]; }

QString Diagram::freshId(const QString &prefix) const {
    for (int n = 1;; ++n) {
        const QString id = prefix + "_" + QString::number(n);
        if (!contains(id))
            return id;
    }
}

int Diagram::stepsInside(const QString &id) const {
    int count = 0;
    for (const QString &below : descendants(id)) {
        const Node *n = node(below);
        if (n && n->parent == id && n->props.value("attachedTo").toString() != id)
            ++count;
    }
    return count;
}

QStringList Diagram::descendants(const QString &id) const {
    QStringList result;
    QSet<QString> seen{id};
    QStringList queue{id};
    while (!queue.isEmpty()) {
        const QString current = queue.takeFirst();
        for (const auto &n : nodes) {
            if (seen.contains(n.id))
                continue;
            if (n.parent == current || n.props.value("attachedTo").toString() == current) {
                seen.insert(n.id);
                result << n.id;
                queue << n.id;
            }
        }
    }
    return result;
}

QString Diagram::rootOf(const QString &id) const {
    QString current = id;
    for (int guard = 0; guard < 64; ++guard) {
        const Node *n = node(current);
        if (!n || n->parent.isEmpty() || !node(n->parent))
            return current;
        current = n->parent;
    }
    return current;
}

void Diagram::removeNode(const QString &id) {
    QSet<QString> doomed{id};
    for (const auto &d : descendants(id))
        doomed.insert(d);
    edges.removeIf([&](const Edge &e) { return doomed.contains(e.source) || doomed.contains(e.target); });
    nodes.removeIf([&](const Node &n) { return doomed.contains(n.id); });
}

void Diagram::removeEdge(const QString &id) {
    edges.removeIf([&](const Edge &e) { return e.id == id; });
}

QRectF Diagram::bounds() const {
    QRectF r;
    for (const auto &n : nodes)
        if (!n.hidden())
            r = r.isNull() ? n.rect : r.united(n.rect);
    for (const auto &e : edges)
        for (const auto &p : e.points)
            r = r.isNull() ? QRectF(p, QSizeF(1, 1)) : r.united(QRectF(p, QSizeF(1, 1)));
    return r;
}

bool Diagram::hasNonBpmn() const {
    for (const auto &n : nodes)
        if (!Types::isBpmn(n.type))
            return true;
    for (const auto &e : edges)
        if (!Types::isBpmn(e.type))
            return true;
    return false;
}

QJsonObject Diagram::toJson() const {
    QJsonArray ns, es;
    for (const auto &n : nodes) {
        QJsonObject o{{"id", n.id}, {"type", n.type}, {"x", n.rect.x()}, {"y", n.rect.y()},
                      {"w", n.rect.width()}, {"h", n.rect.height()}};
        if (!n.name.isEmpty()) o["name"] = n.name;
        if (!n.parent.isEmpty()) o["parent"] = n.parent;
        if (!n.props.isEmpty()) o["props"] = QJsonObject::fromVariantMap(n.props);
        ns << o;
    }
    for (const auto &e : edges) {
        QJsonArray pts;
        for (const auto &p : e.points)
            pts << QJsonArray{p.x(), p.y()};
        QJsonObject o{{"id", e.id}, {"type", e.type}, {"source", e.source}, {"target", e.target}, {"points", pts}};
        if (!e.name.isEmpty()) o["name"] = e.name;
        if (!e.props.isEmpty()) o["props"] = QJsonObject::fromVariantMap(e.props);
        es << o;
    }
    QVariantMap kept = meta;
    if (usesColors()) kept["colors"] = colors();
    return {{"format", "swimlane"}, {"version", 1}, {"name", name}, {"nodes", ns}, {"edges", es},
            {"meta", QJsonObject::fromVariantMap(kept)}};
}

Diagram Diagram::fromJson(const QJsonObject &object) {
    Diagram d;
    d.name = object.value("name").toString();
    d.meta = object.value("meta").toObject().toVariantMap();
    for (const auto &v : object.value("nodes").toArray()) {
        const QJsonObject o = v.toObject();
        Node n;
        n.id = o.value("id").toString();
        n.type = o.value("type").toString();
        n.name = o.value("name").toString();
        n.parent = o.value("parent").toString();
        n.rect = QRectF(o.value("x").toDouble(), o.value("y").toDouble(), o.value("w").toDouble(), o.value("h").toDouble());
        n.props = o.value("props").toObject().toVariantMap();
        if (!n.id.isEmpty() && Types::info(n.type) && !Types::isEdge(n.type))
            d.nodes << n;
    }
    for (const auto &v : object.value("edges").toArray()) {
        const QJsonObject o = v.toObject();
        Edge e;
        e.id = o.value("id").toString();
        e.type = o.value("type").toString();
        e.name = o.value("name").toString();
        e.source = o.value("source").toString();
        e.target = o.value("target").toString();
        for (const auto &p : o.value("points").toArray())
            e.points << QPointF(p.toArray().at(0).toDouble(), p.toArray().at(1).toDouble());
        e.props = o.value("props").toObject().toVariantMap();
        if (!e.id.isEmpty() && Types::isEdge(e.type))
            d.edges << e;
    }
    return d;
}

QVariantList Diagram::colors() const {
    if (meta.contains("colors"))
        return meta.value("colors").toList();
    static const char *starter[][3] = {{"red", "Red", "#E5534B"}, {"orange", "Orange", "#E8893A"}, {"yellow", "Yellow", "#D9B013"},
                                       {"green", "Green", "#3FA65A"}, {"blue", "Blue", "#3D8BE8"}, {"purple", "Purple", "#9A6BE0"},
                                       {"grey", "Grey", "#8A8F98"}};
    QVariantList list;
    for (const auto &c : starter)
        list << QVariantMap{{"id", c[0]}, {"name", QCoreApplication::translate("Types", c[1])}, {"color", c[2]}};
    return list;
}

void Diagram::setColors(const QVariantList &colors) {
    meta["colors"] = colors;
}

bool Diagram::usesColors() const {
    if (meta.contains("colors"))
        return true;
    for (const auto &n : nodes) if (n.props.contains("color")) return true;
    for (const auto &e : edges) if (e.props.contains("color")) return true;
    return false;
}

QColor Diagram::colorOf(const QVariantMap &props) const {
    const auto it = props.constFind("color");
    if (it == props.constEnd())
        return {};
    const QString id = it->toString();
    for (const auto &v : colors())
        if (v.toMap().value("id").toString() == id)
            return QColor(v.toMap().value("color").toString());
    return {};
}

QString Diagram::colorName(const QVariantMap &props) const {
    const QString id = props.value("color").toString();
    if (!id.isEmpty())
        for (const auto &v : colors())
            if (v.toMap().value("id").toString() == id)
                return v.toMap().value("name").toString();
    return {};
}

QString Diagram::colorId(const QString &idOrName) const {
    const QVariantList list = colors();
    for (const auto &v : list)
        if (v.toMap().value("id").toString() == idOrName)
            return idOrName;
    for (const auto &v : list)
        if (v.toMap().value("name").toString().compare(idOrName.trimmed(), Qt::CaseInsensitive) == 0)
            return v.toMap().value("id").toString();
    return {};
}

QStringList Diagram::find(const QString &query) const {
    // Plain words are looked for everywhere; label:x and color:x ask for
    // exactly that label or colour. Quotes keep words together.
    QStringList words, wantLabels, wantColors;
    static const QRegularExpression token("(?:(\\w+):)?(?:\"([^\"]*)\"|(\\S+))");
    auto it = token.globalMatch(query.toLower());
    while (it.hasNext()) {
        const auto m = it.next();
        const QString key = m.captured(1), value = m.captured(2).isEmpty() ? m.captured(3) : m.captured(2);
        if (value.isEmpty()) continue;
        if (key == "label") wantLabels << value;
        else if (key == "color" || key == "colour") wantColors << value;
        else words << (key.isEmpty() ? value : key + ":" + value);
    }
    QStringList hits;
    if (words.isEmpty() && wantLabels.isEmpty() && wantColors.isEmpty())
        return hits;
    auto matches = [&](const QString &name, const QString &type, const QVariantMap &props) {
        for (const QString &want : wantLabels) {
            bool has = false;
            for (const QString &label : Types::labelsOf(props)) has |= label.toLower() == want;
            if (!has) return false;
        }
        for (const QString &want : wantColors)
            if (colorName(props).toLower() != want && props.value("color").toString().toLower() != want)
                return false;
        const QString hay = (name + '\n' + Types::label(type) + '\n' + props.value("notes").toString() + '\n'
                             + props.value("data").toString() + '\n' + Types::labelsOf(props).join('\n') + '\n'
                             + colorName(props) + '\n' + props.value("link").toString()).toLower();
        for (const QString &word : words)
            if (!hay.contains(word))
                return false;
        return true;
    };
    for (const auto &n : nodes)
        if (!n.hidden() && matches(n.name, Types::isSticker(n.type, n.props) ? QString("bpmn:sticker") : n.type, n.props))
            hits << n.id;
    for (const auto &e : edges)
        if (matches(e.name, e.type, e.props))
            hits << e.id;
    return hits;
}

QJsonObject Diagram::describe() const {
    auto visibleProps = [](const QVariantMap &props) {
        QJsonObject o;
        for (auto it = props.begin(); it != props.end(); ++it) {
            if (it.key().startsWith('_') || it.key() == "labelPos" || it.key() == "process" || it.key() == "route" || it.key().startsWith("sourceS")
                || it.key().startsWith("sourceA") || it.key().startsWith("targetS") || it.key().startsWith("targetA"))
                continue;
            o[it.key()] = QJsonValue::fromVariant(it.value());
        }
        return o;
    };
    QJsonArray ns, es;
    for (const auto &n : nodes) {
        QJsonObject o{{"id", n.id}, {"type", n.type}};
        if (!n.name.isEmpty()) o["name"] = n.name;
        if (!n.parent.isEmpty()) o["parent"] = n.parent;
        const QJsonObject p = visibleProps(n.props);
        if (!p.isEmpty()) o["props"] = p;
        ns << o;
    }
    for (const auto &e : edges) {
        QJsonObject o{{"id", e.id}, {"type", e.type}, {"from", e.source}, {"to", e.target}};
        if (!e.name.isEmpty()) o["name"] = e.name;
        const QJsonObject p = visibleProps(e.props);
        if (!p.isEmpty()) o["props"] = p;
        es << o;
    }
    QJsonObject result{{"name", name}, {"nodes", ns}, {"edges", es}};
    if (usesColors()) result["colors"] = QJsonArray::fromVariantList(colors());
    return result;
}
