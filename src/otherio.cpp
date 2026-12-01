#include "otherio.h"

#include <QCoreApplication>
#include <QDomDocument>
#include <QHash>
#include <QSet>
#include <cmath>
#include <functional>

namespace {

QString local(const QString &tag) {
    const int i = tag.indexOf(':');
    return i < 0 ? tag : tag.mid(i + 1);
}

QDomElement child(const QDomElement &el, const QString &name) {
    for (auto c = el.firstChildElement(); !c.isNull(); c = c.nextSiblingElement())
        if (local(c.tagName()) == name)
            return c;
    return {};
}

// Every element below (and including) one, in document order.
void collect(const QDomElement &el, QVector<QDomElement> &out) {
    out << el;
    for (auto c = el.firstChildElement(); !c.isNull(); c = c.nextSiblingElement())
        collect(c, out);
}

QString textOf(const QDomElement &el) {
    const QDomElement t = child(el, "text");
    return (t.isNull() ? el.text() : t.text()).trimmed();
}

QString esc(const QString &s) {
    QString out = s.toHtmlEscaped();
    out.replace('\n', "&#10;");
    return out;
}

QString num(double v) { return QString::number(std::round(v * 100) / 100.0, 'g', 10); }

// Shapes and edges of a drawing (DMNDI and CMMNDI look the same here).
// Returns how many shapes were placed.
int readDrawing(const QDomElement &root, Diagram &d, const QString &shapeRef,
                QVector<QPair<QDomElement, QVector<QPointF>>> *edges) {
    int shapes = 0;
    QVector<QDomElement> all;
    collect(root, all);
    for (const QDomElement &el : all) {
        const QString name = local(el.tagName());
        if (name.endsWith("Shape") && el.hasAttribute(shapeRef)) {
            Node *n = d.node(el.attribute(shapeRef));
            const QDomElement b = child(el, "Bounds");
            if (!n || b.isNull()) continue;
            n->rect = QRectF(b.attribute("x").toDouble(), b.attribute("y").toDouble(), b.attribute("width").toDouble(),
                             b.attribute("height").toDouble());
            ++shapes;
        } else if (name.endsWith("Edge") && edges) {
            QVector<QPointF> pts;
            for (auto w = el.firstChildElement(); !w.isNull(); w = w.nextSiblingElement())
                if (local(w.tagName()) == "waypoint")
                    pts << QPointF(w.attribute("x").toDouble(), w.attribute("y").toDouble());
            edges->append({el, pts});
        }
    }
    return shapes;
}

bool parse(const QByteArray &xml, QDomDocument &doc, QString *error) {
    const auto result = doc.setContent(xml, QDomDocument::ParseOption::UseNamespaceProcessing);
    if (!result) {
        if (error) *error = QCoreApplication::translate("Files", "The file is not valid XML (line %1): %2").arg(result.errorLine).arg(result.errorMessage);
        return false;
    }
    return true;
}

bool rootHas(const QByteArray &xml, const char *marker) {
    // The namespace of the root element tells the three "definitions" apart.
    const int at = xml.indexOf("definitions");
    if (at < 0) return false;
    const int end = xml.indexOf('>', at);
    return xml.mid(at, end < 0 ? 2000 : end - at).contains(marker);
}

}

namespace DmnIO {

bool isDmn(const QByteArray &xml) { return rootHas(xml, "/DMN/"); }

bool load(const QByteArray &xml, Diagram &d, QString *error) {
    QDomDocument doc;
    if (!parse(xml, doc, error))
        return false;
    const QDomElement root = doc.documentElement();
    d = Diagram();
    d.name = root.attribute("name");
    d.meta["dmn"] = QVariantMap{{"id", root.attribute("id")}, {"namespace", root.attribute("namespace")}};
    static const QHash<QString, QString> kinds{{"decision", "dmn:decision"}, {"inputData", "dmn:inputData"},
                                               {"businessKnowledgeModel", "dmn:businessKnowledgeModel"},
                                               {"knowledgeSource", "dmn:knowledgeSource"}};
    QHash<QString, QString> edgeOfRequirement;
    for (auto el = root.firstChildElement(); !el.isNull(); el = el.nextSiblingElement()) {
        const QString type = kinds.value(local(el.tagName()));
        if (type.isEmpty() || el.attribute("id").isEmpty())
            continue;
        Node n;
        n.id = el.attribute("id");
        n.type = type;
        n.name = el.attribute("name");
        const QString notes = child(el, "description").text().trimmed();
        if (!notes.isEmpty()) n.props["notes"] = notes;
        const QDomElement variable = child(el, "variable");
        if (!variable.attribute("typeRef").isEmpty()) n.props["typeRef"] = variable.attribute("typeRef");
        const QDomElement literal = child(el, "literalExpression");
        if (!literal.isNull()) n.props["expression"] = textOf(literal);
        const QDomElement table = child(el, "decisionTable");
        if (!table.isNull()) {
            QVariantList inputs, outputs, rules;
            for (auto c = table.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
                const QString tag = local(c.tagName());
                if (tag == "input") {
                    const QDomElement expression = child(c, "inputExpression");
                    const QString text = textOf(expression);
                    inputs << QVariantMap{{"label", c.attribute("label").isEmpty() ? text : c.attribute("label")},
                                          {"expression", text}, {"typeRef", expression.attribute("typeRef")}};
                } else if (tag == "output") {
                    outputs << QVariantMap{{"label", c.attribute("label").isEmpty() ? c.attribute("name") : c.attribute("label")},
                                           {"name", c.attribute("name")}, {"typeRef", c.attribute("typeRef")}};
                } else if (tag == "rule") {
                    QVariantList cells;
                    for (auto k = c.firstChildElement(); !k.isNull(); k = k.nextSiblingElement())
                        if (local(k.tagName()) == "inputEntry" || local(k.tagName()) == "outputEntry")
                            cells << textOf(k);
                    rules << QVariant(cells);
                }
            }
            n.props["table"] = QVariantMap{{"hitPolicy", table.attribute("hitPolicy", "UNIQUE")}, {"inputs", inputs},
                                           {"outputs", outputs}, {"rules", rules}};
        }
        d.nodes << n;
        for (auto c = el.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
            const QString tag = local(c.tagName());
            if (!tag.endsWith("Requirement"))
                continue;
            for (auto k = c.firstChildElement(); !k.isNull(); k = k.nextSiblingElement()) {
                if (!local(k.tagName()).startsWith("required"))
                    continue;
                Edge e;
                e.id = c.attribute("id").isEmpty() ? QString("Req_%1").arg(d.edges.size() + 1) : c.attribute("id");
                e.type = "dmn:" + tag;
                e.source = k.attribute("href").section('#', -1);
                e.target = n.id;
                d.edges << e;
            }
        }
    }
    d.edges.removeIf([&](const Edge &e) { return !d.node(e.source); });
    QVector<QPair<QDomElement, QVector<QPointF>>> drawn;
    const int shapes = readDrawing(root, d, "dmnElementRef", &drawn);
    for (const auto &entry : drawn)
        if (Edge *e = d.edge(entry.first.attribute("dmnElementRef")); e && entry.second.size() >= 2)
            e->points = entry.second;
    if (shapes == 0 && !d.nodes.isEmpty())
        d.meta["needsLayout"] = true;
    for (auto &n : d.nodes)
        if (n.rect.width() <= 0)
            if (const TypeInfo *info = Types::info(n.type)) n.rect.setSize(QSizeF(info->w, info->h));
    return true;
}

QByteArray save(const Diagram &d, QString *error) {
    for (const auto &n : d.nodes)
        if (!n.type.startsWith("dmn:")) {
            if (error) *error = QCoreApplication::translate("Files", "A DMN file holds decisions only. Save this diagram as a .swim file instead.");
            return {};
        }
    const QVariantMap meta = d.meta.value("dmn").toMap();
    QString out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    out += "<definitions xmlns=\"https://www.omg.org/spec/DMN/20191111/MODEL/\" xmlns:dmndi=\"https://www.omg.org/spec/DMN/20191111/DMNDI/\" "
           "xmlns:dc=\"http://www.omg.org/spec/DMN/20180521/DC/\" xmlns:di=\"http://www.omg.org/spec/DMN/20180521/DI/\" id=\""
        + esc(meta.value("id", "Definitions_1").toString()) + "\" name=\"" + esc(d.name) + "\" namespace=\""
        + esc(meta.value("namespace", "https://swimlane.app/dmn").toString()) + "\">\n";
    static const QHash<QString, QString> required{{"dmn:decision", "requiredDecision"}, {"dmn:inputData", "requiredInput"},
                                                  {"dmn:businessKnowledgeModel", "requiredKnowledge"},
                                                  {"dmn:knowledgeSource", "requiredAuthority"}};
    for (const auto &n : d.nodes) {
        const QString tag = n.type.mid(4);
        out += "  <" + tag + " id=\"" + esc(n.id) + "\" name=\"" + esc(n.name) + "\">\n";
        if (!n.props.value("notes").toString().trimmed().isEmpty())
            out += "    <description>" + n.props.value("notes").toString().toHtmlEscaped() + "</description>\n";
        if (tag == "decision" || tag == "inputData") {
            out += "    <variable id=\"" + esc(n.id) + "_var\" name=\"" + esc(n.name) + "\"";
            if (n.props.contains("typeRef")) out += " typeRef=\"" + esc(n.props.value("typeRef").toString()) + "\"";
            out += " />\n";
        }
        for (const auto &e : d.edges) {
            if (e.target != n.id || !e.type.startsWith("dmn:"))
                continue;
            const Node *source = d.node(e.source);
            if (!source) continue;
            const QString kind = e.type.mid(4);
            QString ref = required.value(source->type);
            if (kind == "authorityRequirement" && source->type != "dmn:knowledgeSource")
                ref = source->type == "dmn:inputData" ? "requiredInput" : "requiredDecision";
            out += "    <" + kind + " id=\"" + esc(e.id) + "\">\n      <" + ref + " href=\"#" + esc(e.source) + "\" />\n    </" + kind + ">\n";
        }
        if (tag == "decision" && n.props.contains("table")) {
            const QVariantMap table = n.props.value("table").toMap();
            const QVariantList inputs = table.value("inputs").toList(), outputs = table.value("outputs").toList();
            out += "    <decisionTable id=\"" + esc(n.id) + "_table\" hitPolicy=\"" + esc(table.value("hitPolicy", "UNIQUE").toString()) + "\">\n";
            for (int i = 0; i < inputs.size(); ++i) {
                const QVariantMap in = inputs[i].toMap();
                const QString expression = in.value("expression").toString().isEmpty() ? in.value("label").toString() : in.value("expression").toString();
                out += QString("      <input id=\"%1_in%2\" label=\"%3\">\n        <inputExpression id=\"%1_in%2_exp\"%4>\n          <text>%5</text>\n        </inputExpression>\n      </input>\n")
                           .arg(esc(n.id)).arg(i + 1).arg(esc(in.value("label").toString()),
                                in.value("typeRef").toString().isEmpty() ? QString() : " typeRef=\"" + esc(in.value("typeRef").toString()) + "\"",
                                expression.toHtmlEscaped());
            }
            for (int i = 0; i < outputs.size(); ++i) {
                const QVariantMap o = outputs[i].toMap();
                const QString name = o.value("name").toString().isEmpty() ? o.value("label").toString() : o.value("name").toString();
                out += QString("      <output id=\"%1_out%2\" label=\"%3\" name=\"%4\"%5 />\n").arg(esc(n.id)).arg(i + 1)
                           .arg(esc(o.value("label").toString()), esc(name),
                                o.value("typeRef").toString().isEmpty() ? QString() : " typeRef=\"" + esc(o.value("typeRef").toString()) + "\"");
            }
            int r = 0;
            for (const auto &rule : table.value("rules").toList()) {
                const QVariantList cells = rule.toList();
                out += QString("      <rule id=\"%1_rule%2\">\n").arg(esc(n.id)).arg(++r);
                for (int c = 0; c < inputs.size() + outputs.size(); ++c) {
                    const QString entry = c < inputs.size() ? "inputEntry" : "outputEntry";
                    out += QString("        <%1 id=\"%2_r%3c%4\">\n          <text>%5</text>\n        </%1>\n")
                               .arg(entry, esc(n.id)).arg(r).arg(c + 1).arg(cells.value(c).toString().toHtmlEscaped());
                }
                out += "      </rule>\n";
            }
            out += "    </decisionTable>\n";
        } else if (tag == "decision" && !n.props.value("expression").toString().isEmpty()) {
            out += "    <literalExpression id=\"" + esc(n.id) + "_exp\">\n      <text>" + n.props.value("expression").toString().toHtmlEscaped()
                 + "</text>\n    </literalExpression>\n";
        }
        out += "  </" + tag + ">\n";
    }
    out += "  <dmndi:DMNDI>\n    <dmndi:DMNDiagram id=\"DMNDiagram_1\">\n";
    for (const auto &n : d.nodes)
        out += "      <dmndi:DMNShape id=\"" + esc(n.id) + "_di\" dmnElementRef=\"" + esc(n.id) + "\">\n        <dc:Bounds x=\"" + num(n.rect.x())
             + "\" y=\"" + num(n.rect.y()) + "\" width=\"" + num(n.rect.width()) + "\" height=\"" + num(n.rect.height()) + "\" />\n      </dmndi:DMNShape>\n";
    for (const auto &e : d.edges) {
        if (e.points.size() < 2) continue;
        out += "      <dmndi:DMNEdge id=\"" + esc(e.id) + "_di\" dmnElementRef=\"" + esc(e.id) + "\">\n";
        for (const auto &pt : e.points)
            out += "        <di:waypoint x=\"" + num(pt.x()) + "\" y=\"" + num(pt.y()) + "\" />\n";
        out += "      </dmndi:DMNEdge>\n";
    }
    out += "    </dmndi:DMNDiagram>\n  </dmndi:DMNDI>\n</definitions>\n";
    return out.toUtf8();
}

}

namespace CmmnIO {

bool isCmmn(const QByteArray &xml) { return rootHas(xml, "/CMMN/"); }

bool load(const QByteArray &xml, Diagram &d, QString *error) {
    QDomDocument doc;
    if (!parse(xml, doc, error))
        return false;
    const QDomElement root = doc.documentElement();
    d = Diagram();
    static const QHash<QString, QString> kinds{
        {"humanTask", "cmmn:humanTask"}, {"processTask", "cmmn:processTask"}, {"caseTask", "cmmn:caseTask"},
        {"decisionTask", "cmmn:decisionTask"}, {"task", "cmmn:task"}, {"milestone", "cmmn:milestone"},
        {"eventListener", "cmmn:eventListener"}, {"timerEventListener", "cmmn:timerListener"},
        {"userEventListener", "cmmn:userListener"}, {"stage", "cmmn:stage"}};
    // Plan items point at definitions, which may stand anywhere in the case.
    QHash<QString, QDomElement> definitions, sentries;
    QVector<QDomElement> all;
    collect(root, all);
    for (const QDomElement &el : all) {
        if (kinds.contains(local(el.tagName())) || local(el.tagName()) == "casePlanModel") definitions[el.attribute("id")] = el;
        if (local(el.tagName()) == "sentry") sentries[el.attribute("id")] = el;
    }
    QVector<QPair<QString, QString>> criteria;   // criterion id, sentry id
    std::function<void(const QDomElement &, const QString &)> stage = [&](const QDomElement &el, const QString &parent) {
        for (auto c = el.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
            const QString tag = local(c.tagName());
            if (tag == "exitCriterion" || tag == "entryCriterion") {
                Node k;
                k.id = c.attribute("id");
                k.type = tag == "exitCriterion" ? "cmmn:exitCriterion" : "cmmn:entryCriterion";
                k.parent = d.node(parent) ? d.node(parent)->parent : QString();
                if (!k.id.isEmpty()) { d.nodes << k; criteria.append({k.id, c.attribute("sentryRef")}); }
            }
            if (tag != "planItem" || c.attribute("id").isEmpty())
                continue;
            const QDomElement def = definitions.value(c.attribute("definitionRef"));
            Node n;
            n.id = c.attribute("id");
            n.type = kinds.value(local(def.tagName()), "cmmn:task");
            n.name = c.attribute("name").isEmpty() ? def.attribute("name") : c.attribute("name");
            n.parent = parent;
            d.nodes << n;
            for (auto k = c.firstChildElement(); !k.isNull(); k = k.nextSiblingElement()) {
                const QString kt = local(k.tagName());
                if ((kt != "entryCriterion" && kt != "exitCriterion") || k.attribute("id").isEmpty())
                    continue;
                Node crit;
                crit.id = k.attribute("id");
                crit.type = kt == "exitCriterion" ? "cmmn:exitCriterion" : "cmmn:entryCriterion";
                crit.parent = parent;
                crit.props["on"] = n.id;
                d.nodes << crit;
                criteria.append({crit.id, k.attribute("sentryRef")});
            }
            if (n.type == "cmmn:stage")
                stage(def, n.id);
        }
    };
    for (auto c = root.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
        if (local(c.tagName()) != "case")
            continue;
        if (d.name.isEmpty()) d.name = c.attribute("name");
        const QDomElement plan = child(c, "casePlanModel");
        if (!plan.isNull()) {
            Node n;
            n.id = plan.attribute("id");
            n.type = "cmmn:casePlan";
            n.name = plan.attribute("name").isEmpty() ? c.attribute("name") : plan.attribute("name");
            d.nodes << n;
            stage(plan, n.id);
        }
        const QDomElement fileModel = child(c, "caseFileModel");
        for (auto f = fileModel.firstChildElement(); !f.isNull(); f = f.nextSiblingElement())
            if (local(f.tagName()) == "caseFileItem" && !f.attribute("id").isEmpty()) {
                Node n;
                n.id = f.attribute("id");
                n.type = "cmmn:caseFileItem";
                n.name = f.attribute("name");
                n.parent = plan.attribute("id");
                d.nodes << n;
            }
    }
    QVector<QPair<QDomElement, QVector<QPointF>>> drawn;
    const int shapes = readDrawing(root, d, "cmmnElementRef", &drawn);
    QSet<QString> joined;
    for (const auto &entry : drawn) {
        const QString from = entry.first.attribute("sourceCMMNElementRef"), to = entry.first.attribute("targetCMMNElementRef");
        if (!d.node(from) || !d.node(to))
            continue;
        Edge e;
        e.id = entry.first.attribute("id").isEmpty() ? QString("Connector_%1").arg(d.edges.size() + 1) : entry.first.attribute("id");
        e.type = "cmmn:connector";
        e.source = from;
        e.target = to;
        if (entry.second.size() >= 2) e.points = entry.second;
        d.edges << e;
        joined.insert(from + ">" + to);
        joined.insert(to + ">" + from);
    }
    // Without drawn connectors, the sentries say what waits for what.
    for (const auto &c : criteria) {
        const QDomElement sentry = sentries.value(c.second);
        for (auto on = sentry.firstChildElement(); !on.isNull(); on = on.nextSiblingElement()) {
            const QString from = on.attribute("sourceRef");
            if (!local(on.tagName()).endsWith("OnPart") || !d.node(from) || joined.contains(from + ">" + c.first))
                continue;
            Edge e;
            e.id = QString("Connector_%1").arg(d.edges.size() + 1);
            e.type = "cmmn:connector";
            e.source = from;
            e.target = c.first;
            d.edges << e;
        }
    }
    if (d.nodes.isEmpty()) {
        if (error) *error = QCoreApplication::translate("Files", "No case was found in this CMMN file.");
        return false;
    }
    for (auto &n : d.nodes) {
        if (n.rect.width() > 0) continue;
        if (const TypeInfo *info = Types::info(n.type)) n.rect.setSize(QSizeF(info->w, info->h));
        // A criterion without a place of its own sits on the edge of its item.
        if (const Node *on = d.node(n.props.value("on").toString()); on && on->rect.width() > 0 && shapes > 0)
            n.rect.moveCenter(QPointF(n.type == "cmmn:exitCriterion" ? on->rect.right() : on->rect.left(), on->rect.center().y()));
    }
    if (shapes == 0)
        d.meta["needsLayout"] = true;
    return true;
}

}
