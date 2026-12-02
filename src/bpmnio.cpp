#include "bpmnio.h"

#include "renderer.h"
#include "router.h"

#include <QCoreApplication>
#include <QDomDocument>
#include <QJsonArray>
#include <QJsonDocument>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QTextStream>

namespace {

const char *kModelNs = "http://www.omg.org/spec/BPMN/20100524/MODEL";
const char *kDiNs = "http://www.omg.org/spec/BPMN/20100524/DI";
const char *kDcNs = "http://www.omg.org/spec/DD/20100524/DC";
const char *kDdiNs = "http://www.omg.org/spec/DD/20100524/DI";

QString local(const QString &tag) {
    const int i = tag.indexOf(':');
    return i < 0 ? tag : tag.mid(i + 1);
}

QString rawXml(const QDomNode &node) {
    QString s;
    QTextStream stream(&s);
    node.save(stream, 0);
    return s.trimmed();
}

QVariantMap extraAttrs(const QDomElement &el, const QStringList &managed) {
    QVariantMap result;
    const auto attrs = el.attributes();
    for (int i = 0; i < attrs.count(); ++i) {
        const QDomAttr a = attrs.item(i).toAttr();
        if (!managed.contains(a.name()))
            result.insert(a.name(), a.value());
    }
    return result;
}

// Notes are BPMN's own documentation element, so other tools show them
// too. The data description is a second one, told apart by its format.
const char *kDataFormat = "application/x-swimlane-data";

// Takes a documentation element into the properties; false leaves it to be
// kept as raw XML (a second free-text documentation, say).
bool takeDocumentation(const QDomElement &el, QVariantMap &props) {
    if (el.attribute("textFormat") == kDataFormat) {
        props["data"] = el.text();
        return true;
    }
    if (props.contains("notes"))
        return false;
    props["notes"] = el.text();
    return true;
}

// The colour and the labels of an element are attributes in Swimlane's own
// namespace, which other BPMN tools skip.
const QStringList kSwimAttrs{"swim:sticker", "swim:color", "swim:labels", "swim:link"};

void takeSwim(const QDomElement &el, QVariantMap &props) {
    if (el.hasAttribute("swim:sticker")) props["sticker"] = el.attribute("swim:sticker");
    if (el.hasAttribute("swim:color")) props["color"] = el.attribute("swim:color");
    if (el.hasAttribute("swim:link")) props["link"] = el.attribute("swim:link");
    const QStringList labels = Types::labels(el.attribute("swim:labels"));
    if (!labels.isEmpty()) props["labels"] = labels;
}

bool usesSwim(const QVariantMap &props) {
    return props.contains("sticker") || props.contains("color") || props.contains("link") || !Types::labelsOf(props).isEmpty();
}

// A colour another BPMN tool gave an element (bpmn.io's attribute, or the
// one from the BPMN-in-Color proposal) joins the palette, unless the
// element already has a colour of Swimlane's own.
void foreignColor(Diagram &d, const QDomElement &shape, QVariantMap &props) {
    if (props.contains("color"))
        return;
    QString value = shape.attribute("bioc:stroke");
    if (value.isEmpty()) value = shape.attribute("color:border-color");
    if (!QColor::isValidColorName(value))
        return;
    const QString name = QColor(value).name();
    QVariantList list = d.colors();
    for (const auto &v : list)
        if (QColor(v.toMap().value("color").toString()).name() == name) {
            props["color"] = v.toMap().value("id");
            d.setColors(list);
            return;
        }
    QString id;
    for (int i = 1; id.isEmpty() || !d.colorId(id).isEmpty(); ++i) id = QString("c%1").arg(i);
    list << QVariantMap{{"id", id}, {"name", name}, {"color", name}, {"imported", true}};
    d.setColors(list);
    props["color"] = id;
}

QVariantMap rawEntry(const QDomElement &el) {
    return {{"n", local(el.tagName())}, {"x", rawXml(el)}};
}

QString eventDefinitionOf(const QVariantList &raw, const QVariantMap &attrs) {
    QStringList found;
    for (const auto &v : raw) {
        const QString n = v.toMap().value("n").toString();
        if (n.endsWith("EventDefinition"))
            found << n.left(n.size() - 15);
    }
    if (found.size() > 1)
        return attrs.value("parallelMultiple").toString() == "true" ? "parallelMultiple" : "multiple";
    return found.value(0);
}

QString markerOf(const QVariantList &raw) {
    for (const auto &v : raw) {
        const QVariantMap m = v.toMap();
        if (m.value("n") == "standardLoopCharacteristics")
            return "loop";
        if (m.value("n") == "multiInstanceLoopCharacteristics")
            return m.value("x").toString().section('>', 0, 0).contains("isSequential=\"true\"") ? "sequential" : "parallel";
    }
    return {};
}

struct Loader {
    Diagram &d;
    QHash<QString, QString> laneOfNode;
    QSet<QString> defaults;

    void laneSet(const QDomElement &el, const QString &process, const QString &parentLane) {
        for (auto c = el.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
            if (local(c.tagName()) != "lane")
                continue;
            Node lane;
            lane.id = c.attribute("id");
            lane.type = "bpmn:lane";
            lane.name = c.attribute("name");
            lane.parent = parentLane;
            lane.props["process"] = process;
            const QVariantMap attrs = extraAttrs(c, QStringList{"id", "name"} + kSwimAttrs);
            if (!attrs.isEmpty()) lane.props["_attrs"] = attrs;
            takeSwim(c, lane.props);
            QVariantList raw;
            QVector<QDomElement> nested;
            for (auto k = c.firstChildElement(); !k.isNull(); k = k.nextSiblingElement()) {
                const QString n = local(k.tagName());
                if (n == "flowNodeRef") laneOfNode[k.text().trimmed()] = lane.id;
                else if (n == "childLaneSet") nested << k;
                else if (n == "documentation" && takeDocumentation(k, lane.props)) continue;
                else raw << rawEntry(k);
            }
            if (!raw.isEmpty()) lane.props["_xml"] = raw;
            d.nodes << lane;
            // Nested lanes come after their parent's own references, so the
            // deepest lane that names a node wins.
            for (const auto &k : nested)
                laneSet(k, process, lane.id);
        }
    }

    void dataAssociation(const QDomElement &el, const QString &owner, bool input) {
        Edge e;
        e.id = el.attribute("id");
        e.type = input ? "bpmn:dataInputAssociation" : "bpmn:dataOutputAssociation";
        QVariantList raw;
        QString other;
        for (auto k = el.firstChildElement(); !k.isNull(); k = k.nextSiblingElement()) {
            const QString n = local(k.tagName());
            if ((input && n == "sourceRef") || (!input && n == "targetRef")) other = k.text().trimmed();
            else raw << rawEntry(k);
        }
        e.source = input ? other : owner;
        e.target = input ? owner : other;
        if (!raw.isEmpty()) e.props["_xml"] = raw;
        if (!e.id.isEmpty() && !other.isEmpty())
            d.edges << e;
    }

    void edge(const QDomElement &el, const QString &type) {
        Edge e;
        e.id = el.attribute("id");
        e.type = type;
        e.name = el.attribute("name");
        e.source = el.attribute("sourceRef");
        e.target = el.attribute("targetRef");
        const QVariantMap attrs = extraAttrs(el, QStringList{"id", "name", "sourceRef", "targetRef"} + kSwimAttrs);
        if (!attrs.isEmpty()) e.props["_attrs"] = attrs;
        takeSwim(el, e.props);
        QVariantList raw;
        for (auto k = el.firstChildElement(); !k.isNull(); k = k.nextSiblingElement()) {
            if (local(k.tagName()) == "conditionExpression") e.props["conditional"] = true;
            if (local(k.tagName()) == "documentation" && takeDocumentation(k, e.props)) continue;
            raw << rawEntry(k);
        }
        if (!raw.isEmpty()) e.props["_xml"] = raw;
        if (!e.id.isEmpty())
            d.edges << e;
    }

    void flowNode(const QDomElement &el, const QString &type, const QString &process, const QString &parent) {
        Node n;
        n.id = el.attribute("id");
        if (n.id.isEmpty())
            return;
        n.type = type;
        n.name = el.attribute("name");
        n.parent = parent;
        if (!process.isEmpty()) n.props["process"] = process;
        if (type == "bpmn:participant") {
            n.props["processRef"] = el.attribute("processRef");
        }
        if (el.hasAttribute("attachedToRef")) n.props["attachedTo"] = el.attribute("attachedToRef");
        if (el.attribute("cancelActivity") == "false" || el.attribute("isInterrupting") == "false")
            n.props["interrupting"] = false;
        if (el.attribute("triggeredByEvent") == "true") n.props["triggeredByEvent"] = true;
        if (el.hasAttribute("default")) defaults.insert(el.attribute("default"));
        const QVariantMap attrs = extraAttrs(el, QStringList{"id", "name", "processRef", "attachedToRef", "cancelActivity",
                                                             "isInterrupting", "triggeredByEvent", "default"} + kSwimAttrs);
        if (!attrs.isEmpty()) n.props["_attrs"] = attrs;
        takeSwim(el, n.props);
        if (type == "bpmn:textAnnotation")
            for (auto k = el.firstChildElement(); !k.isNull(); k = k.nextSiblingElement())
                if (local(k.tagName()) == "text")
                    n.name = k.text();

        const int index = d.nodes.size();
        d.nodes << n;
        QVariantList raw;
        QVariantMap own;
        flowContainer(el, process, n.id, raw, &own);
        Node &stored = d.nodes[index];
        for (auto it = own.begin(); it != own.end(); ++it)
            stored.props[it.key()] = it.value();
        if (!raw.isEmpty()) stored.props["_xml"] = raw;
        if (Types::isEvent(type)) {
            const QString def = eventDefinitionOf(raw, attrs);
            if (!def.isEmpty()) stored.props["eventDefinition"] = def;
        }
        if (Types::isActivity(type)) {
            const QString marker = markerOf(raw);
            if (!marker.isEmpty()) stored.props["marker"] = marker;
        }
    }

    // Reads the children of a process, sub-process, collaboration, or of a
    // single flow node; what is not modelled lands in `raw`.
    void flowContainer(const QDomElement &el, const QString &process, const QString &parent, QVariantList &raw,
                       QVariantMap *own = nullptr) {
        const bool annotation = local(el.tagName()) == "textAnnotation";
        for (auto c = el.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
            const QString n = local(c.tagName());
            const QString type = "bpmn:" + n;
            if (n == "incoming" || n == "outgoing" || (annotation && n == "text"))
                continue;
            if (own && n == "documentation" && takeDocumentation(c, *own))
                continue;
            if (n == "laneSet") laneSet(c, process, {});
            else if (n == "dataInputAssociation") dataAssociation(c, parent, true);
            else if (n == "dataOutputAssociation") dataAssociation(c, parent, false);
            else if (n == "sequenceFlow" || n == "messageFlow" || n == "association") edge(c, type);
            else if (n != "lane" && Types::info(type) && !Types::isEdge(type)) flowNode(c, type, process, parent);
            else raw << rawEntry(c);
        }
    }
};

QString esc(const QString &s) {
    QString out = s.toHtmlEscaped();
    out.replace('\n', "&#10;");
    return out;
}

QString num(double v) {
    return QString::number(qRound(v * 100) / 100.0, 'f', 2).remove(QRegularExpression("\\.?0+$"));
}

struct Saver {
    const Diagram &d;
    QString p;                       // prefix of the model namespace, with colon
    QString out;
    QVariantList processes;
    QHash<QString, QString> procOf;  // node id -> process id
    QHash<QString, QString> participantProcess;
    QString fallbackProcess;

    explicit Saver(const Diagram &diagram) : d(diagram) {}

    static QString attrText(const QVariantMap &attrs) {
        QString s;
        for (auto it = attrs.begin(); it != attrs.end(); ++it)
            s += " " + it.key() + "=\"" + esc(it.value().toString()) + "\"";
        return s;
    }

    bool hasProcess(const QString &id) const {
        for (const auto &v : processes)
            if (v.toMap().value("id") == id)
                return true;
        return false;
    }

    QString newProcess() {
        QString id;
        for (int n = 1;; ++n) {
            id = "Process_" + QString::number(n);
            if (!hasProcess(id) && !d.contains(id))
                break;
        }
        processes << QVariantMap{{"id", id}, {"tag", "process"}, {"attrs", QVariantMap{{"isExecutable", "false"}}}};
        return id;
    }

    void assignProcesses() {
        processes = d.meta.value("processes").toList();
        for (const auto &n : d.nodes) {
            if (n.type != "bpmn:participant")
                continue;
            QString ref = n.props.value("processRef").toString();
            if (!hasProcess(ref))
                ref = d.descendants(n.id).isEmpty() ? QString() : newProcess();
            participantProcess[n.id] = ref;
        }
        const QSet<QString> owned(participantProcess.begin(), participantProcess.end());
        for (const auto &n : d.nodes) {
            if (n.type == "bpmn:participant")
                continue;
            const Node *root = d.node(d.rootOf(n.id));
            if (root && root->type == "bpmn:participant") {
                procOf[n.id] = participantProcess.value(root->id);
                continue;
            }
            const QString own = n.props.value("process").toString();
            if (hasProcess(own) && !owned.contains(own)) {
                procOf[n.id] = own;
                continue;
            }
            if (fallbackProcess.isEmpty()) {
                for (const auto &v : processes)
                    if (!owned.contains(v.toMap().value("id").toString())) {
                        fallbackProcess = v.toMap().value("id").toString();
                        break;
                    }
                if (fallbackProcess.isEmpty())
                    fallbackProcess = newProcess();
            }
            procOf[n.id] = fallbackProcess;
        }
    }

    // The process or sub-process whose XML element holds this node.
    QString containerOf(const Node &n) const {
        const Node *parent = d.node(n.parent);
        if (parent && Types::isSubProcess(parent->type))
            return parent->id;
        return procOf.value(n.id);
    }

    QString containerOfEdge(const Edge &e) const {
        const Node *s = d.node(e.source), *t = d.node(e.target);
        if (s && !Types::isContainer(s->type)) return containerOf(*s);
        if (t && !Types::isContainer(t->type)) return containerOf(*t);
        return {};
    }

    void line(int indent, const QString &text) { out += QString(indent * 2, ' ') + text + "\n"; }

    void rawChildren(int indent, const QVariantList &raw, const QStringList &skip = {}) {
        for (const auto &v : raw) {
            const QVariantMap m = v.toMap();
            if (!skip.contains(m.value("n").toString()))
                line(indent, m.value("x").toString());
        }
    }

    // Notes and the data description, written before everything else as
    // the schema wants documentation to come first.
    // The same colour once more in the two forms other BPMN tools read
    // (bpmn.io's, and the one from the BPMN-in-Color proposal).
    QString foreignColor(const QVariantMap &props, bool shape) {
        const QColor c = d.colorOf(props);
        if (!c.isValid())
            return {};
        QString text = " bioc:stroke=\"" + c.name() + "\" color:border-color=\"" + c.name() + "\"";
        if (shape) {
            const QColor fill = QColor::fromRgbF(1 + (c.redF() - 1) * 0.18, 1 + (c.greenF() - 1) * 0.18, 1 + (c.blueF() - 1) * 0.18);
            text += " bioc:fill=\"" + fill.name() + "\" color:background-color=\"" + fill.name() + "\"";
        }
        return text;
    }

    QString swim(const QVariantMap &props) {
        QString text;
        if (props.contains("sticker")) text += " swim:sticker=\"" + esc(props.value("sticker").toString()) + "\"";
        if (props.contains("color")) text += " swim:color=\"" + esc(props.value("color").toString()) + "\"";
        if (props.contains("link")) text += " swim:link=\"" + esc(props.value("link").toString()) + "\"";
        const QStringList labels = Types::labelsOf(props);
        if (!labels.isEmpty()) text += " swim:labels=\"" + esc(labels.join(", ")) + "\"";
        return text;
    }

    void details(int indent, const QVariantMap &props) {
        const QString notes = props.value("notes").toString(), data = props.value("data").toString();
        if (!notes.trimmed().isEmpty())
            line(indent, "<" + p + "documentation textFormat=\"text/markdown\">" + notes.toHtmlEscaped() + "</" + p + "documentation>");
        if (!data.trimmed().isEmpty())
            line(indent, "<" + p + "documentation textFormat=\"" + kDataFormat + "\">" + data.toHtmlEscaped() + "</" + p + "documentation>");
    }

    void edgeElement(int indent, const Edge &e) {
        const QString tag = p + e.type.mid(5);
        QString head = "<" + tag + " id=\"" + esc(e.id) + "\"";
        if (!e.name.isEmpty()) head += " name=\"" + esc(e.name) + "\"";
        head += " sourceRef=\"" + esc(e.source) + "\" targetRef=\"" + esc(e.target) + "\"";
        head += swim(e.props) + attrText(e.props.value("_attrs").toMap());
        QVariantList raw = e.props.value("_xml").toList();
        bool hasCondition = false;
        for (const auto &v : raw)
            hasCondition |= v.toMap().value("n") == "conditionExpression";
        const bool addCondition = e.props.value("conditional").toBool() && !hasCondition && e.type == "bpmn:sequenceFlow";
        const bool documented = !e.props.value("notes").toString().trimmed().isEmpty()
                             || !e.props.value("data").toString().trimmed().isEmpty();
        if (raw.isEmpty() && !addCondition && !documented) {
            line(indent, head + " />");
            return;
        }
        line(indent, head + ">");
        details(indent + 1, e.props);
        rawChildren(indent + 1, raw);
        if (addCondition) line(indent + 1, "<" + p + "conditionExpression />");
        line(indent, "</" + tag + ">");
    }

    void content(int indent, const QString &container) {
        for (const auto &n : d.nodes)
            if (!Types::isContainer(n.type) && containerOf(n) == container)
                nodeElement(indent, n);
        for (const auto &e : d.edges)
            if ((e.type == "bpmn:sequenceFlow" || e.type == "bpmn:association") && containerOfEdge(e) == container)
                edgeElement(indent, e);
    }

    void nodeElement(int indent, const Node &n) {
        const QString tag = p + n.type.mid(5);
        QString head = "<" + tag + " id=\"" + esc(n.id) + "\"";
        if (!n.name.isEmpty() && n.type != "bpmn:textAnnotation") head += " name=\"" + esc(n.name) + "\"";
        if (n.type == "bpmn:participant" && !participantProcess.value(n.id).isEmpty())
            head += " processRef=\"" + esc(participantProcess.value(n.id)) + "\"";
        const QString host = n.props.value("attachedTo").toString();
        if (n.type == "bpmn:boundaryEvent" && !host.isEmpty()) head += " attachedToRef=\"" + esc(host) + "\"";
        if (n.props.contains("interrupting") && !n.props.value("interrupting").toBool())
            head += n.type == "bpmn:boundaryEvent" ? " cancelActivity=\"false\"" : " isInterrupting=\"false\"";
        if (n.props.value("triggeredByEvent").toBool()) head += " triggeredByEvent=\"true\"";
        for (const auto &e : d.edges)
            if (e.source == n.id && e.props.value("default").toBool() && e.type == "bpmn:sequenceFlow") {
                head += " default=\"" + esc(e.id) + "\"";
                break;
            }
        QVariantMap attrs = n.props.value("_attrs").toMap();
        const QVariantList raw = n.props.value("_xml").toList();
        const QString eventDef = n.props.value("eventDefinition").toString();
        const bool newEventDef = Types::isEvent(n.type) && eventDef != eventDefinitionOf(raw, attrs);
        if (newEventDef) attrs.remove("parallelMultiple");
        if (newEventDef && eventDef == "parallelMultiple") attrs["parallelMultiple"] = "true";
        head += swim(n.props) + attrText(attrs);
        const QString marker = n.props.value("marker").toString();
        const bool newMarker = Types::isActivity(n.type) && marker != markerOf(raw);

        QStringList body;
        const int in = indent + 1;
        const QString saved = out;
        out.clear();
        const QStringList first{"documentation", "extensionElements"};
        details(in, n.props);
        for (const auto &v : raw)
            if (first.contains(v.toMap().value("n").toString()))
                line(in, v.toMap().value("x").toString());
        if (Types::isEvent(n.type) || Types::isActivity(n.type) || Types::isGateway(n.type) || n.type == "bpmn:choreographyTask") {
            for (const auto &e : d.edges)
                if (e.type == "bpmn:sequenceFlow" && e.target == n.id)
                    line(in, "<" + p + "incoming>" + esc(e.id) + "</" + p + "incoming>");
            for (const auto &e : d.edges)
                if (e.type == "bpmn:sequenceFlow" && e.source == n.id)
                    line(in, "<" + p + "outgoing>" + esc(e.id) + "</" + p + "outgoing>");
        }
        for (const auto &v : raw) {
            const QString name = v.toMap().value("n").toString();
            if (first.contains(name) || (newEventDef && name.endsWith("EventDefinition"))
                || (newMarker && name.endsWith("LoopCharacteristics")))
                continue;
            line(in, v.toMap().value("x").toString());
        }
        if (n.type == "bpmn:textAnnotation")
            line(in, "<" + p + "text>" + n.name.toHtmlEscaped() + "</" + p + "text>");
        if (newEventDef && !eventDef.isEmpty()) {
            if (eventDef == "multiple" || eventDef == "parallelMultiple") {
                line(in, "<" + p + "messageEventDefinition />");
                line(in, "<" + p + "timerEventDefinition />");
            } else {
                line(in, "<" + p + eventDef + "EventDefinition />");
            }
        }
        if (newMarker && marker == "loop") line(in, "<" + p + "standardLoopCharacteristics />");
        if (newMarker && marker == "parallel") line(in, "<" + p + "multiInstanceLoopCharacteristics />");
        if (newMarker && marker == "sequential") line(in, "<" + p + "multiInstanceLoopCharacteristics isSequential=\"true\" />");
        for (const auto &e : d.edges) {
            const bool input = e.type == "bpmn:dataInputAssociation" && e.target == n.id;
            const bool output = e.type == "bpmn:dataOutputAssociation" && e.source == n.id;
            if (!input && !output)
                continue;
            const QString t = p + e.type.mid(5);
            line(in, "<" + t + " id=\"" + esc(e.id) + "\">");
            rawChildren(in + 1, e.props.value("_xml").toList());
            line(in + 1, input ? "<" + p + "sourceRef>" + esc(e.source) + "</" + p + "sourceRef>"
                               : "<" + p + "targetRef>" + esc(e.target) + "</" + p + "targetRef>");
            line(in, "</" + t + ">");
        }
        if (Types::isSubProcess(n.type))
            content(in, n.id);
        const QString inner = out;
        out = saved;
        if (inner.isEmpty()) {
            line(indent, head + " />");
        } else {
            line(indent, head + ">");
            out += inner;
            line(indent, "</" + tag + ">");
        }
    }

    void lanes(int indent, const QString &process, const QString &parentLane, const QString &setTag, const QString &setId) {
        QVector<const Node *> list;
        for (const auto &n : d.nodes) {
            if (n.type != "bpmn:lane" || procOf.value(n.id) != process)
                continue;
            const Node *parent = d.node(n.parent);
            const bool nested = parent && parent->type == "bpmn:lane";
            if (parentLane.isEmpty() ? !nested : n.parent == parentLane)
                list << &n;
        }
        if (list.isEmpty())
            return;
        line(indent, "<" + p + setTag + " id=\"" + esc(setId) + "\">");
        for (const Node *lane : list) {
            QString head = "<" + p + "lane id=\"" + esc(lane->id) + "\"";
            if (!lane->name.isEmpty()) head += " name=\"" + esc(lane->name) + "\"";
            head += swim(lane->props) + attrText(lane->props.value("_attrs").toMap());
            line(indent + 1, head + ">");
            details(indent + 2, lane->props);
            rawChildren(indent + 2, lane->props.value("_xml").toList());
            for (const auto &n : d.nodes)
                if (n.parent == lane->id
                    && (Types::isEvent(n.type) || Types::isActivity(n.type) || Types::isGateway(n.type)
                        || n.type == "bpmn:choreographyTask"))
                    line(indent + 2, "<" + p + "flowNodeRef>" + esc(n.id) + "</" + p + "flowNodeRef>");
            lanes(indent + 2, process, lane->id, "childLaneSet", "LaneSet_" + lane->id);
            line(indent + 1, "</" + p + "lane>");
        }
        line(indent, "</" + p + setTag + ">");
    }

    QByteArray run(QString *error) {
        if (d.hasNonBpmn()) {
            if (error)
                *error = QCoreApplication::translate("BpmnIO", "This diagram uses shapes outside BPMN. Save it as a .swim file instead.");
            return {};
        }
        p = d.meta.value("prefix", "bpmn:").toString();
        assignProcesses();

        QVariantList rootAttrs = d.meta.value("rootAttrs").toList();
        if (rootAttrs.isEmpty()) {
            p = "bpmn:";
            rootAttrs = {QVariantList{"xmlns:bpmn", kModelNs}, QVariantList{"id", "Definitions_1"},
                         QVariantList{"targetNamespace", "http://bpmn.io/schema/bpmn"}};
        }
        QString di, dc, ddi;
        for (const auto &v : rootAttrs) {
            const QString name = v.toList().value(0).toString(), value = v.toList().value(1).toString();
            if (!name.startsWith("xmlns:")) continue;
            if (value == kDiNs) di = name.mid(6);
            if (value == kDcNs) dc = name.mid(6);
            if (value == kDdiNs) ddi = name.mid(6);
        }
        if (di.isEmpty()) { di = "bpmndi"; rootAttrs << QVariant(QVariantList{"xmlns:bpmndi", kDiNs}); }
        if (dc.isEmpty()) { dc = "dc"; rootAttrs << QVariant(QVariantList{"xmlns:dc", kDcNs}); }
        if (ddi.isEmpty()) { ddi = "di"; rootAttrs << QVariant(QVariantList{"xmlns:di", kDdiNs}); }
        // Ends the user docked by hand are kept in a namespace of their own,
        // which other BPMN tools skip.
        bool docked = false, declared = false;
        for (const auto &e : d.edges) docked |= e.props.contains("sourceSide") || e.props.contains("targetSide") || e.props.contains("route");
        for (const auto &e : d.edges) docked |= usesSwim(e.props);
        for (const auto &n : d.nodes) docked |= usesSwim(n.props);
        // The palette travels with the file, as one attribute of the root.
        if (d.usesColors()) {
            docked = true;
            rootAttrs << QVariant(QVariantList{"swim:palette", QString::fromUtf8(QJsonDocument(QJsonArray::fromVariantList(d.colors())).toJson(QJsonDocument::Compact))});
        }
        for (const auto &v : rootAttrs) declared |= v.toList().value(0).toString() == "xmlns:swim";
        bool colored = false, bioc = false, omg = false;
        for (const auto &e : d.edges) colored |= d.colorOf(e.props).isValid();
        for (const auto &n : d.nodes) colored |= d.colorOf(n.props).isValid();
        for (const auto &v : rootAttrs) {
            bioc |= v.toList().value(0).toString() == "xmlns:bioc";
            omg |= v.toList().value(0).toString() == "xmlns:color";
        }
        if (colored && !bioc) rootAttrs << QVariant(QVariantList{"xmlns:bioc", "http://bpmn.io/schema/bpmn/biocolor/1.0"});
        if (colored && !omg) rootAttrs << QVariant(QVariantList{"xmlns:color", "http://www.omg.org/spec/BPMN/non-normative/color/1.0"});
        if (docked && !declared) rootAttrs << QVariant(QVariantList{"xmlns:swim", "https://swimlane.app/ns/1"});

        out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<" + p + "definitions";
        for (const auto &v : rootAttrs)
            out += " " + v.toList().value(0).toString() + "=\"" + esc(v.toList().value(1).toString()) + "\"";
        out += ">\n";
        for (const auto &v : d.meta.value("rawRoot").toList())
            line(1, v.toString());

        bool participants = false, messages = false;
        for (const auto &n : d.nodes) participants |= n.type == "bpmn:participant";
        for (const auto &e : d.edges) messages |= e.type == "bpmn:messageFlow";
        const QVariantMap collaboration = d.meta.value("collaboration").toMap();
        QString collaborationId = collaboration.value("id").toString();
        const bool hasCollaboration = participants || messages || !collaborationId.isEmpty();
        if (hasCollaboration) {
            if (collaborationId.isEmpty()) collaborationId = "Collaboration_1";
            line(1, "<" + p + "collaboration id=\"" + esc(collaborationId) + "\"" + attrText(collaboration.value("attrs").toMap()) + ">");
            rawChildren(2, collaboration.value("raw").toList());
            for (const auto &n : d.nodes)
                if (n.type == "bpmn:participant")
                    nodeElement(2, n);
            for (const auto &n : d.nodes)
                if (!Types::isContainer(n.type) && containerOf(n).isEmpty())
                    nodeElement(2, n);
            for (const auto &e : d.edges)
                if (e.type == "bpmn:messageFlow" || (e.type == "bpmn:association" && containerOfEdge(e).isEmpty()))
                    edgeElement(2, e);
            line(1, "</" + p + "collaboration>");
        }

        for (const auto &v : processes) {
            const QVariantMap process = v.toMap();
            const QString id = process.value("id").toString();
            const QString tag = p + process.value("tag", "process").toString();
            line(1, "<" + tag + " id=\"" + esc(id) + "\"" + attrText(process.value("attrs").toMap()) + ">");
            rawChildren(2, process.value("raw").toList());
            lanes(2, id, {}, "laneSet", "LaneSet_" + id);
            content(2, id);
            line(1, "</" + tag + ">");
        }

        const QString plane = hasCollaboration ? collaborationId : processes.value(0).toMap().value("id").toString();
        line(1, "<" + di + ":BPMNDiagram id=\"BPMNDiagram_1\">");
        line(2, "<" + di + ":BPMNPlane id=\"BPMNPlane_1\" bpmnElement=\"" + esc(plane) + "\">");
        for (const auto &n : d.nodes) {
            if (n.hidden())
                continue;
            QString head = "<" + di + ":BPMNShape id=\"" + esc(n.id) + "_di\" bpmnElement=\"" + esc(n.id) + "\"";
            if (Types::isContainer(n.type))
                head += QString(" isHorizontal=\"%1\"").arg(n.props.value("horizontal", true).toBool() ? "true" : "false");
            if (Types::isSubProcess(n.type) && !n.props.value("collapsed").toBool()) head += " isExpanded=\"true\"";
            if (n.type == "bpmn:exclusiveGateway") head += " isMarkerVisible=\"true\"";
            head += foreignColor(n.props, true);
            line(3, head + ">");
            line(4, "<" + dc + ":Bounds x=\"" + num(n.rect.x()) + "\" y=\"" + num(n.rect.y()) + "\" width=\""
                        + num(n.rect.width()) + "\" height=\"" + num(n.rect.height()) + "\" />");
            if (const QRectF label = Render::nodeLabelRect(n); !label.isNull()) {
                line(4, "<" + di + ":BPMNLabel>");
                line(5, "<" + dc + ":Bounds x=\"" + num(label.x()) + "\" y=\"" + num(label.y()) + "\" width=\""
                            + num(label.width()) + "\" height=\"" + num(label.height()) + "\" />");
                line(4, "</" + di + ":BPMNLabel>");
            }
            line(3, "</" + di + ":BPMNShape>");
        }
        for (const auto &e : d.edges) {
            const Node *s = d.node(e.source), *t = d.node(e.target);
            if (!s || !t || s->hidden() || t->hidden() || e.points.size() < 2)
                continue;
            QString docking;
            if (e.props.contains("sourceSide"))
                docking += " swim:sourceAnchor=\"" + e.props.value("sourceSide").toString() + ":" + num(e.props.value("sourceAt", 0.5).toDouble()) + "\"";
            if (e.props.contains("targetSide"))
                docking += " swim:targetAnchor=\"" + e.props.value("targetSide").toString() + ":" + num(e.props.value("targetAt", 0.5).toDouble()) + "\"";
            line(3, "<" + di + ":BPMNEdge id=\"" + esc(e.id) + "_di\" bpmnElement=\"" + esc(e.id) + "\"" + docking
                        + (e.props.value("route").toString() == "manual" ? QString(" swim:route=\"manual\"") : QString()) + foreignColor(e.props, false) + ">");
            for (const auto &pt : e.points)
                line(4, "<" + ddi + ":waypoint x=\"" + num(pt.x()) + "\" y=\"" + num(pt.y()) + "\" />");
            line(3, "</" + di + ":BPMNEdge>");
        }
        line(2, "</" + di + ":BPMNPlane>");
        line(1, "</" + di + ":BPMNDiagram>");
        for (const auto &v : d.meta.value("rawDiagrams").toList())
            line(1, v.toString());
        out += "</" + p + "definitions>\n";
        return out.toUtf8();
    }
};

}

namespace BpmnIO {

bool load(const QByteArray &xml, Diagram &diagram, QString *error) {
    QDomDocument doc;
    const auto result = doc.setContent(xml);
    if (!result) {
        if (error)
            *error = QCoreApplication::translate("BpmnIO", "Not valid XML (line %1): %2").arg(result.errorLine).arg(result.errorMessage);
        return false;
    }
    const QDomElement root = doc.documentElement();
    if (local(root.tagName()) != "definitions") {
        if (error)
            *error = QCoreApplication::translate("BpmnIO", "This is not a BPMN 2.0 file: the root element is <%1>.").arg(root.tagName());
        return false;
    }

    Diagram d;
    Loader loader{d, {}, {}};
    const int colon = root.tagName().indexOf(':');
    d.meta["prefix"] = colon < 0 ? QString() : root.tagName().left(colon + 1);
    QVariantList rootAttrs;
    const auto attrs = root.attributes();
    for (int i = 0; i < attrs.count(); ++i) {
        const QDomAttr a = attrs.item(i).toAttr();
        if (a.name() == "swim:palette")
            d.setColors(QJsonDocument::fromJson(a.value().toUtf8()).array().toVariantList());
        else
            rootAttrs << QVariant(QVariantList{a.name(), a.value()});
    }
    d.meta["rootAttrs"] = rootAttrs;

    QVariantList processes, rawRoot, rawDiagrams;
    QDomElement diagramElement;
    QString title;
    for (auto c = root.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
        const QString n = local(c.tagName());
        if (n == "process" || n == "choreography") {
            QVariantList raw;
            loader.flowContainer(c, c.attribute("id"), {}, raw);
            processes << QVariantMap{{"id", c.attribute("id")}, {"tag", n}, {"attrs", extraAttrs(c, {"id"})}, {"raw", raw}};
            if (title.isEmpty()) title = c.attribute("name");
        } else if (n == "collaboration") {
            QVariantList raw;
            loader.flowContainer(c, {}, {}, raw);
            d.meta["collaboration"] = QVariantMap{{"id", c.attribute("id")}, {"attrs", extraAttrs(c, {"id"})}, {"raw", raw}};
        } else if (n == "BPMNDiagram") {
            if (diagramElement.isNull()) diagramElement = c;
            else rawDiagrams << rawXml(c);
        } else {
            rawRoot << rawXml(c);
        }
    }
    d.meta["processes"] = processes;
    d.meta["rawRoot"] = rawRoot;
    d.meta["rawDiagrams"] = rawDiagrams;

    QHash<QString, QString> participantOf;
    for (const auto &n : d.nodes)
        if (n.type == "bpmn:participant")
            participantOf[n.props.value("processRef").toString()] = n.id;
    for (auto &n : d.nodes) {
        if (n.type == "bpmn:participant" || !n.parent.isEmpty())
            continue;
        const QString lane = loader.laneOfNode.value(n.id);
        if (!lane.isEmpty() && n.type != "bpmn:lane") n.parent = lane;
        else n.parent = participantOf.value(n.props.value("process").toString());
    }
    for (auto &e : d.edges)
        if (loader.defaults.contains(e.id))
            e.props["default"] = true;

    int shapes = 0;
    QSet<QString> placed;
    const QDomElement plane = diagramElement.firstChildElement();
    for (auto c = plane.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
        const QString n = local(c.tagName());
        const QString ref = c.attribute("bpmnElement");
        if (n == "BPMNShape") {
            Node *node = d.node(ref);
            if (!node) continue;
            for (auto b = c.firstChildElement(); !b.isNull(); b = b.nextSiblingElement()) {
                if (local(b.tagName()) == "Bounds")
                    node->rect = QRectF(b.attribute("x").toDouble(), b.attribute("y").toDouble(),
                                        b.attribute("width").toDouble(), b.attribute("height").toDouble());
                // A label drawn above its shape stays above.
                const QDomElement lb = b.firstChildElement();
                if (local(b.tagName()) == "BPMNLabel" && !lb.isNull() && Types::labelOutside(node->type)
                    && lb.attribute("y").toDouble() + lb.attribute("height").toDouble() / 2 < node->rect.top())
                    node->props["labelPos"] = "top";
            }
            if (c.attribute("isHorizontal") == "false") node->props["horizontal"] = false;
            if (Types::isSubProcess(node->type) && c.attribute("isExpanded") != "true") node->props["collapsed"] = true;
            foreignColor(d, c, node->props);
            placed.insert(ref);
            ++shapes;
        } else if (n == "BPMNEdge") {
            Edge *edge = d.edge(ref);
            if (!edge) continue;
            if (c.attribute("swim:route") == "manual") edge->props["route"] = "manual";
            foreignColor(d, c, edge->props);
            for (bool source : {true, false}) {
                const QString anchor = c.attribute(source ? "swim:sourceAnchor" : "swim:targetAnchor");
                if (Router::sideFromName(anchor.section(':', 0, 0)) < 0) continue;
                edge->props[source ? "sourceSide" : "targetSide"] = anchor.section(':', 0, 0);
                edge->props[source ? "sourceAt" : "targetAt"] = anchor.section(':', 1, 1).toDouble();
            }
            for (auto w = c.firstChildElement(); !w.isNull(); w = w.nextSiblingElement())
                if (local(w.tagName()) == "waypoint")
                    edge->points << QPointF(w.attribute("x").toDouble(), w.attribute("y").toDouble());
        }
    }
    // With a drawing present, an element without a shape is one the author
    // chose not to show (the inside of a collapsed sub-process). Without any
    // drawing, everything needs laying out.
    if (shapes > 0) {
        for (auto &n : d.nodes)
            if (!placed.contains(n.id))
                n.props["hidden"] = true;
    } else if (!d.nodes.isEmpty()) {
        d.meta["needsLayout"] = true;
    }

    // One pool names the diagram; several are a collaboration, which is
    // better named after its file.
    int poolCount = 0;
    for (const auto &n : d.nodes)
        poolCount += n.type == "bpmn:participant";
    if (poolCount > 1)
        title.clear();
    for (const auto &n : d.nodes)
        if (title.isEmpty() && poolCount == 1 && n.type == "bpmn:participant")
            title = n.name;
    d.name = title;
    diagram = d;
    return true;
}

QByteArray save(const Diagram &diagram, QString *error) {
    Saver saver(diagram);
    return saver.run(error);
}

}
