#include "otherio.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <QCoreApplication>
#include <QDomDocument>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QTextStream>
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

QString rawXml(const QDomNode &node) {
    QString s;
    QTextStream stream(&s);
    node.save(stream, 2);
    return s.trimmed();
}

QVariantMap extraAttrs(const QDomElement &el, const QStringList &managed) {
    QVariantMap result;
    const auto attrs = el.attributes();
    for (int i = 0; i < attrs.count(); ++i)
        if (!managed.contains(attrs.item(i).toAttr().name()))
            result.insert(attrs.item(i).toAttr().name(), attrs.item(i).toAttr().value());
    return result;
}

QVariantList rawChildren(const QDomElement &el, const QStringList &known);

QString textOf(const QDomElement &el) {
    const QDomElement t = child(el, "text");
    return (t.isNull() ? el.text() : t.text()).trimmed();
}

QVariantList rawChildren(const QDomElement &el, const QStringList &known) {
    QVariantList raw;
    for (auto c = el.firstChildElement(); !c.isNull(); c = c.nextSiblingElement())
        if (!known.contains(local(c.tagName())))
            raw << QVariantMap{{"n", local(c.tagName())}, {"x", rawXml(c)}};
    return raw;
}

QString esc(const QString &s) {
    QString out = s.toHtmlEscaped();
    out.replace('\n', "&#10;");
    return out;
}

QString num(double v) { return QString::number(std::round(v * 100) / 100.0, 'g', 10); }

// What these notations have no place for (a link to another file, a colour,
// labels, the name on a connector) travels as one attribute of our own on
// the drawing, so a diagram comes back from its file as it went in.
QString kept(const QVariantMap &props, const QString &name, bool notes) {
    QJsonObject keep;
    // "_folded" is how an unfolded decision finds its way back.
    for (const char *key : {"link", "color", "labels", "data", "sticker", "_folded"})
        if (props.contains(key)) keep[key] = QJsonValue::fromVariant(props.value(key));
    if (notes && !props.value("notes").toString().trimmed().isEmpty()) keep["notes"] = props.value("notes").toString();
    if (!name.trimmed().isEmpty()) keep["name"] = name;
    return keep.isEmpty() ? QString() : " swim:keep=\"" + esc(QString::fromUtf8(QJsonDocument(keep).toJson(QJsonDocument::Compact))) + "\"";
}

void unkeep(const QDomElement &el, QVariantMap &props, QString *name) {
    const QJsonObject keep = QJsonDocument::fromJson(el.attribute("swim:keep").toUtf8()).object();
    for (auto it = keep.begin(); it != keep.end(); ++it) {
        if (it.key() == "name") { if (name) *name = it.value().toString(); }
        else props[it.key()] = it.value().toVariant();
    }
}

// The palette and the declaration of our namespace on the root element.
void ownRootAttrs(const Diagram &d, QVariantList &rootAttrs, bool notes) {
    bool needed = d.usesColors(), declared = false;
    for (const auto &n : d.nodes) needed |= n.props.value("expanded").toBool() || !kept(n.props, {}, notes).isEmpty();
    for (const auto &e : d.edges) needed |= !kept(e.props, e.name, true).isEmpty();
    for (const auto &v : rootAttrs) declared |= v.toList().value(0).toString() == "xmlns:swim";
    if (needed && !declared) rootAttrs << QVariant(QVariantList{"xmlns:swim", "https://swimlane.app/ns/1"});
    if (d.usesColors())
        rootAttrs << QVariant(QVariantList{"swim:palette", QString::fromUtf8(QJsonDocument(QJsonArray::fromVariantList(d.colors())).toJson(QJsonDocument::Compact))});
}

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
            if (el.attribute("swim:expanded") == "true") n->props["expanded"] = true;
            unkeep(el, n->props, nullptr);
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
    const auto result = doc.setContent(xml);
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

// What Swimlane does not model is carried along as it was written: the
// attributes and child elements it has no use for, on the element they
// belong to, and whole elements of the root it does not know.
bool load(const QByteArray &xml, Diagram &d, QString *error) {
    QDomDocument doc;
    if (!parse(xml, doc, error))
        return false;
    const QDomElement root = doc.documentElement();
    d = Diagram();
    d.name = root.attribute("name");
    QVariantList rootAttrs, rawRoot;
    const auto attrs = root.attributes();
    for (int i = 0; i < attrs.count(); ++i) {
        const QDomAttr a = attrs.item(i).toAttr();
        if (a.name() == "swim:palette") d.setColors(QJsonDocument::fromJson(a.value().toUtf8()).array().toVariantList());
        else if (a.name() != "name") rootAttrs << QVariant(QVariantList{a.name(), a.value()});
    }
    const int colon = root.tagName().indexOf(':');
    static const QHash<QString, QString> kinds{{"decision", "dmn:decision"}, {"inputData", "dmn:inputData"},
                                               {"businessKnowledgeModel", "dmn:businessKnowledgeModel"},
                                               {"knowledgeSource", "dmn:knowledgeSource"}, {"group", "dmn:group"}};
    for (auto el = root.firstChildElement(); !el.isNull(); el = el.nextSiblingElement()) {
        const QString type = kinds.value(local(el.tagName()));
        if (type.isEmpty() || el.attribute("id").isEmpty()) {
            if (local(el.tagName()) != "DMNDI") rawRoot << rawXml(el);
            continue;
        }
        Node n;
        n.id = el.attribute("id");
        n.type = type;
        n.name = el.attribute("name");
        const QVariantMap extra = extraAttrs(el, {"id", "name"});
        if (!extra.isEmpty()) n.props["_attrs"] = extra;
        QVariantList raw;
        for (auto c = el.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
            const QString tag = local(c.tagName());
            if (tag == "description") {
                n.props["notes"] = c.text().trimmed();
            } else if (tag == "literalExpression" && type == "dmn:decision") {
                n.props["expression"] = textOf(c);
                n.props["_expression"] = QVariantMap{{"attrs", extraAttrs(c, {})}, {"raw", rawChildren(c, {"text"})}};
            } else if (tag == "decisionTable") {
                QVariantList inputs, outputs, rules, ruleMeta;
                for (auto k = c.firstChildElement(); !k.isNull(); k = k.nextSiblingElement()) {
                    const QString kt = local(k.tagName());
                    if (kt == "input") {
                        const QDomElement expression = child(k, "inputExpression");
                        const QString text = textOf(expression);
                        inputs << QVariantMap{{"label", k.attribute("label").isEmpty() ? text : k.attribute("label")},
                                              {"expression", text}, {"typeRef", expression.attribute("typeRef")},
                                              {"attrs", extraAttrs(k, {"label"})}, {"exprAttrs", extraAttrs(expression, {"typeRef"})},
                                              {"raw", rawChildren(k, {"inputExpression"})}};
                    } else if (kt == "output") {
                        outputs << QVariantMap{{"label", k.attribute("label").isEmpty() ? k.attribute("name") : k.attribute("label")},
                                               {"name", k.attribute("name")}, {"typeRef", k.attribute("typeRef")},
                                               {"attrs", extraAttrs(k, {"label", "name", "typeRef"})}, {"raw", rawChildren(k, {})}};
                    } else if (kt == "rule") {
                        QVariantList cells;
                        for (auto e = k.firstChildElement(); !e.isNull(); e = e.nextSiblingElement())
                            if (local(e.tagName()) == "inputEntry" || local(e.tagName()) == "outputEntry")
                                cells << textOf(e);
                        rules << QVariant(cells);
                        ruleMeta << QVariantMap{{"attrs", extraAttrs(k, {})}, {"raw", rawChildren(k, {"inputEntry", "outputEntry"})}};
                    }
                }
                n.props["table"] = QVariantMap{{"hitPolicy", c.attribute("hitPolicy", "UNIQUE")}, {"inputs", inputs}, {"outputs", outputs},
                                               {"rules", rules}, {"ruleMeta", ruleMeta}, {"attrs", extraAttrs(c, {"hitPolicy"})},
                                               {"raw", rawChildren(c, {"input", "output", "rule"})}};
            } else if (tag.endsWith("Requirement")) {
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
            } else {
                raw << QVariantMap{{"n", tag}, {"x", rawXml(c)}};
            }
        }
        if (!raw.isEmpty()) n.props["_xml"] = raw;
        d.nodes << n;
    }
    d.meta["dmn"] = QVariantMap{{"prefix", colon < 0 ? QString() : root.tagName().left(colon + 1)}, {"rootAttrs", rootAttrs}, {"rawRoot", rawRoot}};
    d.edges.removeIf([&](const Edge &e) { return !d.node(e.source); });
    QVector<QPair<QDomElement, QVector<QPointF>>> drawn;
    const int shapes = readDrawing(root, d, "dmnElementRef", &drawn);
    for (const auto &entry : drawn)
        if (Edge *e = d.edge(entry.first.attribute("dmnElementRef")); e && entry.second.size() >= 2) {
            e->points = entry.second;
            unkeep(entry.first, e->props, &e->name);
        }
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
    const QString p = meta.value("prefix").toString();
    QVariantList rootAttrs = meta.value("rootAttrs").toList();
    if (rootAttrs.isEmpty())
        rootAttrs = {QVariantList{"xmlns", "https://www.omg.org/spec/DMN/20191111/MODEL/"}, QVariantList{"id", "Definitions_1"},
                     QVariantList{"namespace", "https://swimlane.app/dmn"}};
    // The drawing is written with whatever prefixes the file declares for
    // it; a file without any gets the DMN 1.3 ones.
    QString di, dc, ddi;
    for (const auto &v : rootAttrs) {
        const QString name = v.toList().value(0).toString(), value = v.toList().value(1).toString();
        if (!name.startsWith("xmlns:")) continue;
        if (value.endsWith("/DMNDI/")) di = name.mid(6);
        else if (value.endsWith("/DC/")) dc = name.mid(6);
        else if (value.endsWith("/DI/")) ddi = name.mid(6);
    }
    if (di.isEmpty()) { di = "dmndi"; rootAttrs << QVariant(QVariantList{"xmlns:dmndi", "https://www.omg.org/spec/DMN/20191111/DMNDI/"}); }
    if (dc.isEmpty()) { dc = "dc"; rootAttrs << QVariant(QVariantList{"xmlns:dc", "http://www.omg.org/spec/DMN/20180521/DC/"}); }
    if (ddi.isEmpty()) { ddi = "di"; rootAttrs << QVariant(QVariantList{"xmlns:di", "http://www.omg.org/spec/DMN/20180521/DI/"}); }
    ownRootAttrs(d, rootAttrs, false);
    auto attrText = [](const QVariantMap &attrs) {
        QString text;
        for (auto it = attrs.begin(); it != attrs.end(); ++it)
            text += " " + it.key() + "=\"" + esc(it.value().toString()) + "\"";
        return text;
    };
    QString out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<" + p + "definitions";
    for (const auto &v : rootAttrs)
        out += " " + v.toList().value(0).toString() + "=\"" + esc(v.toList().value(1).toString()) + "\"";
    out += " name=\"" + esc(d.name) + "\">\n";
    auto rawLines = [&](int indent, const QVariantList &raw) {
        for (const auto &v : raw) {
            const QString xml = v.typeId() == QMetaType::QVariantMap ? v.toMap().value("x").toString() : v.toString();
            for (const QString &line : xml.split('\n'))
                out += QString(indent * 2, ' ') + line + "\n";
        }
    };
    rawLines(1, meta.value("rawRoot").toList());
    static const QHash<QString, QString> required{{"dmn:decision", "requiredDecision"}, {"dmn:inputData", "requiredInput"},
                                                  {"dmn:businessKnowledgeModel", "requiredKnowledge"},
                                                  {"dmn:knowledgeSource", "requiredAuthority"}};
    // The schema wants artifacts such as groups after what they surround.
    QVector<const Node *> written;
    for (const bool groups : {false, true})
        for (const auto &n : d.nodes)
            if (Types::isGroup(n.type) == groups) written << &n;
    for (const Node *each : written) {
        const Node &n = *each;
        const QString tag = n.type.mid(4);
        const QVariantList raw = n.props.value("_xml").toList();
        out += "  <" + p + tag + " id=\"" + esc(n.id) + "\" name=\"" + esc(n.name) + "\"" + attrText(n.props.value("_attrs").toMap()) + ">\n";
        if (!n.props.value("notes").toString().trimmed().isEmpty())
            out += "    <" + p + "description>" + n.props.value("notes").toString().toHtmlEscaped() + "</" + p + "description>\n";
        // The schema wants extension elements first, then the variable.
        QVariantList early, late;
        bool hasVariable = false;
        for (const auto &v : raw) {
            const QString name = v.toMap().value("n").toString();
            hasVariable |= name == "variable";
            (name == "extensionElements" || name == "question" || name == "allowedAnswers" || name == "variable" ? early : late) << v;
        }
        rawLines(2, early);
        if (!hasVariable && (tag == "decision" || tag == "inputData"))
            out += "    <" + p + "variable id=\"" + esc(n.id) + "_var\" name=\"" + esc(n.name) + "\" />\n";
        for (const auto &e : d.edges) {
            if (e.target != n.id || !e.type.startsWith("dmn:"))
                continue;
            const Node *source = d.node(e.source);
            if (!source) continue;
            const QString kind = e.type.mid(4);
            QString ref = required.value(source->type);
            if (kind == "authorityRequirement" && source->type != "dmn:knowledgeSource")
                ref = source->type == "dmn:inputData" ? "requiredInput" : "requiredDecision";
            out += "    <" + p + kind + " id=\"" + esc(e.id) + "\">\n      <" + p + ref + " href=\"#" + esc(e.source) + "\" />\n    </" + p + kind + ">\n";
        }
        rawLines(2, late);
        if (tag == "decision" && n.props.contains("table")) {
            const QVariantMap table = n.props.value("table").toMap();
            const QVariantList inputs = table.value("inputs").toList(), outputs = table.value("outputs").toList();
            const QVariantList ruleMeta = table.value("ruleMeta").toList();
            QVariantMap tableAttrs = table.value("attrs").toMap();
            if (!tableAttrs.contains("id")) tableAttrs["id"] = n.id + "_table";
            out += "    <" + p + "decisionTable hitPolicy=\"" + esc(table.value("hitPolicy", "UNIQUE").toString()) + "\"" + attrText(tableAttrs) + ">\n";
            for (int i = 0; i < inputs.size(); ++i) {
                const QVariantMap in = inputs[i].toMap();
                QVariantMap a = in.value("attrs").toMap(), ea = in.value("exprAttrs").toMap();
                if (!a.contains("id")) a["id"] = QString("%1_in%2").arg(n.id).arg(i + 1);
                if (!ea.contains("id")) ea["id"] = a.value("id").toString() + "_exp";
                if (!in.value("typeRef").toString().isEmpty()) ea["typeRef"] = in.value("typeRef");
                const QString expression = in.value("expression").toString().isEmpty() ? in.value("label").toString() : in.value("expression").toString();
                out += "      <" + p + "input label=\"" + esc(in.value("label").toString()) + "\"" + attrText(a) + ">\n        <" + p + "inputExpression"
                     + attrText(ea) + ">\n          <" + p + "text>" + expression.toHtmlEscaped() + "</" + p + "text>\n        </" + p + "inputExpression>\n";
                rawLines(4, in.value("raw").toList());
                out += "      </" + p + "input>\n";
            }
            for (int i = 0; i < outputs.size(); ++i) {
                const QVariantMap o = outputs[i].toMap();
                QVariantMap a = o.value("attrs").toMap();
                if (!a.contains("id")) a["id"] = QString("%1_out%2").arg(n.id).arg(i + 1);
                if (!o.value("typeRef").toString().isEmpty()) a["typeRef"] = o.value("typeRef");
                const QString name = o.value("name").toString().isEmpty() ? o.value("label").toString() : o.value("name").toString();
                out += "      <" + p + "output label=\"" + esc(o.value("label").toString()) + "\" name=\"" + esc(name) + "\"" + attrText(a);
                const QVariantList inner = o.value("raw").toList();
                if (inner.isEmpty()) {
                    out += " />\n";
                } else {
                    out += ">\n";
                    rawLines(4, inner);
                    out += "      </" + p + "output>\n";
                }
            }
            rawLines(3, table.value("raw").toList());
            int r = 0;
            for (const auto &rule : table.value("rules").toList()) {
                const QVariantList cells = rule.toList();
                const QVariantMap extra = ruleMeta.value(r).toMap();
                QVariantMap a = extra.value("attrs").toMap();
                ++r;
                if (!a.contains("id")) a["id"] = QString("%1_rule%2").arg(n.id).arg(r);
                out += "      <" + p + "rule" + attrText(a) + ">\n";
                // A description comes before the entries, annotations after.
                QVariantList before, after;
                for (const auto &v : extra.value("raw").toList())
                    (v.toMap().value("n").toString() == "annotationEntry" ? after : before) << v;
                rawLines(4, before);
                for (int c = 0; c < inputs.size() + outputs.size(); ++c) {
                    const QString entry = c < inputs.size() ? "inputEntry" : "outputEntry";
                    out += QString("        <%1%2 id=\"%3_r%4c%5\">\n          <%1text>%6</%1text>\n        </%1%2>\n")
                               .arg(p, entry, esc(a.value("id").toString())).arg(r).arg(c + 1).arg(cells.value(c).toString().toHtmlEscaped());
                }
                rawLines(4, after);
                out += "      </" + p + "rule>\n";
            }
            out += "    </" + p + "decisionTable>\n";
        } else if (tag == "decision" && !n.props.value("expression").toString().isEmpty()) {
            const QVariantMap kept = n.props.value("_expression").toMap();
            QVariantMap a = kept.value("attrs").toMap();
            if (!a.contains("id")) a["id"] = n.id + "_exp";
            out += "    <" + p + "literalExpression" + attrText(a) + ">\n      <" + p + "text>" + n.props.value("expression").toString().toHtmlEscaped()
                 + "</" + p + "text>\n";
            rawLines(3, kept.value("raw").toList());
            out += "    </" + p + "literalExpression>\n";
        }
        out += "  </" + p + tag + ">\n";
    }
    out += "  <" + di + ":DMNDI>\n    <" + di + ":DMNDiagram id=\"DMNDiagram_1\">\n";
    for (const auto &n : d.nodes)
        out += "      <" + di + ":DMNShape id=\"" + esc(n.id) + "_di\" dmnElementRef=\"" + esc(n.id) + "\""
             + (n.props.value("expanded").toBool() ? " swim:expanded=\"true\"" : "") + kept(n.props, {}, false) + ">\n        <" + dc + ":Bounds x=\"" + num(n.rect.x())
             + "\" y=\"" + num(n.rect.y()) + "\" width=\"" + num(n.rect.width()) + "\" height=\"" + num(n.rect.height()) + "\" />\n      </" + di + ":DMNShape>\n";
    for (const auto &e : d.edges) {
        if (e.points.size() < 2) continue;
        out += "      <" + di + ":DMNEdge id=\"" + esc(e.id) + "_di\" dmnElementRef=\"" + esc(e.id) + "\"" + kept(e.props, e.name, true) + ">\n";
        for (const auto &pt : e.points)
            out += "        <" + ddi + ":waypoint x=\"" + num(pt.x()) + "\" y=\"" + num(pt.y()) + "\" />\n";
        out += "      </" + di + ":DMNEdge>\n";
    }
    out += "    </" + di + ":DMNDiagram>\n  </" + di + ":DMNDI>\n</" + p + "definitions>\n";
    return out.toUtf8();
}

}

namespace DmnIO {

namespace {

// 1 matches, 0 does not, -1 cannot tell.
int matchUnary(QString test, const QString &given) {
    test = test.trimmed();
    if (test.isEmpty() || test == "-")
        return 1;
    bool isNumber = false;
    const double value = given.trimmed().toDouble(&isNumber);
    auto text = [](QString s) {
        s = s.trimmed();
        if (s.size() >= 2 && s.startsWith('"') && s.endsWith('"')) s = s.mid(1, s.size() - 2);
        return s;
    };
    static const QRegularExpression compare("^(<=|>=|<|>|=)\\s*(-?[0-9.]+)$");
    static const QRegularExpression range("^([\\[\\(\\]])\\s*(-?[0-9.]+)\\s*\\.\\.\\s*(-?[0-9.]+)\\s*([\\]\\)\\[])$");
    if (const auto m = compare.match(test); m.hasMatch()) {
        if (!isNumber) return 0;
        const double limit = m.captured(2).toDouble();
        const QString op = m.captured(1);
        return op == "<" ? value < limit : op == "<=" ? value <= limit : op == ">" ? value > limit : op == ">=" ? value >= limit : value == limit;
    }
    if (const auto m = range.match(test); m.hasMatch()) {
        if (!isNumber) return 0;
        const double low = m.captured(2).toDouble(), high = m.captured(3).toDouble();
        const bool lowIn = m.captured(1) == "[", highIn = m.captured(4) == "]";
        return (lowIn ? value >= low : value > low) && (highIn ? value <= high : value < high);
    }
    bool testNumber = false;
    const double number = test.toDouble(&testNumber);
    if (testNumber)
        return isNumber && value == number;
    if (test == "true" || test == "false")
        return given.trimmed().toLower() == test;
    if (test.startsWith('"') && test.endsWith('"') && test.count('"') == 2)
        return text(test) == text(given);
    return -1;
}

int matchEntry(QString test, const QString &given) {
    test = test.trimmed();
    if (test.startsWith("not(") && test.endsWith(')')) {
        const int inner = matchEntry(test.mid(4, test.size() - 5), given);
        return inner < 0 ? -1 : !inner;
    }
    // A list means: any of these. Commas inside quotes do not split.
    QStringList parts;
    QString part;
    bool quoted = false;
    for (const QChar ch : test) {
        if (ch == '"') quoted = !quoted;
        if (ch == ',' && !quoted) { parts << part; part.clear(); }
        else part += ch;
    }
    parts << part;
    bool unclear = false;
    for (const QString &one : parts) {
        const int result = matchUnary(one, given);
        if (result == 1) return 1;
        unclear |= result < 0;
    }
    return unclear ? -1 : 0;
}

}

QVariantMap evaluate(const QVariantMap &table, const QStringList &inputs) {
    const int columns = table.value("inputs").toList().size();
    const QString policy = table.value("hitPolicy", "UNIQUE").toString();
    QVariantList matches, outputs, unclear;
    int row = 0;
    for (const auto &rule : table.value("rules").toList()) {
        const QVariantList cells = rule.toList();
        int verdict = 1;
        for (int c = 0; c < columns && verdict != 0; ++c) {
            const int one = matchEntry(cells.value(c).toString(), inputs.value(c));
            if (one == 0) verdict = 0;
            else if (one < 0) verdict = -1;
        }
        if (verdict == 1) {
            matches << row;
            outputs << QVariant(cells.mid(columns));
        } else if (verdict < 0) {
            unclear << row;
        }
        ++row;
    }
    // FIRST stops at the first rule that applies; the others list them all,
    // so that two hits under UNIQUE show up as the mistake they are.
    if (policy == "FIRST" && matches.size() > 1) {
        matches = {matches.first()};
        outputs = {outputs.first()};
    }
    return {{"matches", matches}, {"outputs", outputs}, {"unclear", unclear},
            {"conflict", (policy == "UNIQUE") && matches.size() > 1}};
}

}

namespace CmmnIO {

bool isCmmn(const QByteArray &xml) { return rootHas(xml, "/CMMN/"); }

namespace {
const QHash<QString, QString> &kinds() {
    static const QHash<QString, QString> map{
        {"humanTask", "cmmn:humanTask"}, {"processTask", "cmmn:processTask"}, {"caseTask", "cmmn:caseTask"},
        {"decisionTask", "cmmn:decisionTask"}, {"task", "cmmn:task"}, {"milestone", "cmmn:milestone"},
        {"eventListener", "cmmn:eventListener"}, {"timerEventListener", "cmmn:timerListener"},
        {"userEventListener", "cmmn:userListener"}, {"stage", "cmmn:stage"}};
    return map;
}
bool isCriterion(const QString &type) { return type == "cmmn:entryCriterion" || type == "cmmn:exitCriterion"; }
}

bool load(const QByteArray &xml, Diagram &d, QString *error) {
    QDomDocument doc;
    if (!parse(xml, doc, error))
        return false;
    const QDomElement root = doc.documentElement();
    d = Diagram();
    QStringList definitionTags = kinds().keys();
    // Plan items point at definitions, which may stand anywhere in the case.
    QHash<QString, QDomElement> definitions, sentries;
    QVector<QDomElement> all;
    collect(root, all);
    for (const QDomElement &el : all) {
        if (kinds().contains(local(el.tagName())) || local(el.tagName()) == "casePlanModel") definitions[el.attribute("id")] = el;
        if (local(el.tagName()) == "sentry") sentries[el.attribute("id")] = el;
    }
    QVector<QPair<QString, QString>> criteria;   // criterion id, sentry id
    auto criterion = [&](const QDomElement &el, const QString &parent, const QString &on) {
        Node k;
        k.id = el.attribute("id");
        if (k.id.isEmpty()) return;
        k.type = local(el.tagName()) == "exitCriterion" ? "cmmn:exitCriterion" : "cmmn:entryCriterion";
        k.name = el.attribute("name");
        k.parent = parent;
        k.props["on"] = on;
        const QDomElement sentry = sentries.value(el.attribute("sentryRef"));
        QVariantMap events;
        for (auto part = sentry.firstChildElement(); !part.isNull(); part = part.nextSiblingElement())
            if (local(part.tagName()) == "planItemOnPart")
                events[part.attribute("sourceRef")] = child(part, "standardEvent").text().trimmed();
        k.props["_sentry"] = QVariantMap{{"id", sentry.attribute("id")}, {"events", events},
                                         {"raw", rawChildren(sentry, {"planItemOnPart"})}};
        d.nodes << k;
        criteria.append({k.id, el.attribute("sentryRef")});
    };
    std::function<void(const QDomElement &, const QString &)> stage = [&](const QDomElement &el, const QString &parent) {
        for (auto c = el.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
            const QString tag = local(c.tagName());
            // Criteria of the frame itself stand beside it, one level up.
            if (tag == "exitCriterion" || tag == "entryCriterion")
                criterion(c, d.node(parent) ? d.node(parent)->parent : QString(), parent);
            if (tag != "planItem" || c.attribute("id").isEmpty())
                continue;
            const QDomElement def = definitions.value(c.attribute("definitionRef"));
            Node n;
            n.id = c.attribute("id");
            n.type = kinds().value(local(def.tagName()), "cmmn:task");
            n.name = c.attribute("name").isEmpty() ? def.attribute("name") : c.attribute("name");
            n.parent = parent;
            n.props["_item"] = QVariantMap{{"attrs", extraAttrs(c, {"id", "name", "definitionRef"})},
                                           {"raw", rawChildren(c, {"entryCriterion", "exitCriterion"})}};
            n.props["_def"] = QVariantMap{{"id", def.attribute("id")}, {"attrs", extraAttrs(def, {"id", "name"})},
                                          {"raw", rawChildren(def, definitionTags + QStringList{"planItem", "sentry"})}};
            d.nodes << n;
            for (auto k = c.firstChildElement(); !k.isNull(); k = k.nextSiblingElement())
                if (local(k.tagName()) == "entryCriterion" || local(k.tagName()) == "exitCriterion")
                    criterion(k, parent, n.id);
            if (n.type == "cmmn:stage")
                stage(def, n.id);
        }
    };
    QVariantList rootAttrs, rawRoot;
    const auto attrs = root.attributes();
    for (int i = 0; i < attrs.count(); ++i) {
        const QDomAttr a = attrs.item(i).toAttr();
        if (a.name() == "swim:palette") d.setColors(QJsonDocument::fromJson(a.value().toUtf8()).array().toVariantList());
        else rootAttrs << QVariant(QVariantList{a.name(), a.value()});
    }
    for (auto c = root.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
        if (local(c.tagName()) != "case") {
            if (local(c.tagName()) != "CMMNDI") rawRoot << rawXml(c);
            continue;
        }
        if (d.name.isEmpty()) d.name = c.attribute("name");
        const QDomElement plan = child(c, "casePlanModel");
        if (!plan.isNull()) {
            Node n;
            n.id = plan.attribute("id");
            n.type = "cmmn:casePlan";
            n.name = plan.attribute("name").isEmpty() ? c.attribute("name") : plan.attribute("name");
            n.props["_case"] = QVariantMap{{"id", c.attribute("id")}, {"name", c.attribute("name")}, {"attrs", extraAttrs(c, {"id", "name"})},
                                           {"raw", rawChildren(c, {"casePlanModel", "caseFileModel"})},
                                           {"fileModel", child(c, "caseFileModel").attribute("id")}};
            n.props["_def"] = QVariantMap{{"attrs", extraAttrs(plan, {"id", "name"})},
                                          {"raw", rawChildren(plan, definitionTags + QStringList{"planItem", "sentry", "exitCriterion", "entryCriterion"})}};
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
                n.props["_item"] = QVariantMap{{"attrs", extraAttrs(f, {"id", "name"})}, {"raw", rawChildren(f, {})}};
                d.nodes << n;
            }
    }
    const int colon = root.tagName().indexOf(':');
    d.meta["cmmn"] = QVariantMap{{"prefix", colon < 0 ? QString() : root.tagName().left(colon + 1)}, {"rootAttrs", rootAttrs}, {"rawRoot", rawRoot}};
    QVector<QPair<QDomElement, QVector<QPointF>>> drawn;
    const int shapes = readDrawing(root, d, "cmmnElementRef", &drawn);
    QSet<QString> joined;
    for (const auto &entry : drawn) {
        const QString from = entry.first.attribute("sourceCMMNElementRef"), to = entry.first.attribute("targetCMMNElementRef");
        if (!d.node(from) || !d.node(to))
            continue;
        Edge e;
        e.id = entry.first.attribute("id").isEmpty() ? QString("Connector_%1").arg(d.edges.size() + 1) : entry.first.attribute("id");
        // Saving names the drawn line after the connector; take that off again.
        while (e.id.endsWith("_di") && e.id.size() > 3) e.id.chop(3);
        e.type = "cmmn:connector";
        unkeep(entry.first, e.props, &e.name);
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

QByteArray save(const Diagram &d, QString *error) {
    QVector<const Node *> plans;
    for (const auto &n : d.nodes) {
        if (!n.type.startsWith("cmmn:")) {
            if (error) *error = QCoreApplication::translate("Files", "A CMMN file holds case models only. Save this diagram as a .swim file instead.");
            return {};
        }
        if (n.type == "cmmn:casePlan") plans << &n;
    }
    if (plans.isEmpty()) {
        if (error) *error = QCoreApplication::translate("Files", "A CMMN file needs a case: add the Case shape and put the rest into it.");
        return {};
    }
    const QVariantMap meta = d.meta.value("cmmn").toMap();
    QVariantList rootAttrs = meta.value("rootAttrs").toList();
    QString p = meta.value("prefix").toString();
    if (rootAttrs.isEmpty()) {
        p = "cmmn:";
        rootAttrs = {QVariantList{"xmlns:cmmn", "http://www.omg.org/spec/CMMN/20151109/MODEL"}, QVariantList{"id", "Definitions_1"},
                     QVariantList{"targetNamespace", "https://swimlane.app/cmmn"}};
    }
    QString di, dc, ddi;
    for (const auto &v : rootAttrs) {
        const QString name = v.toList().value(0).toString(), value = v.toList().value(1).toString();
        if (!name.startsWith("xmlns:")) continue;
        if (value.endsWith("/CMMNDI")) di = name.mid(6);
        else if (value.endsWith("/DC")) dc = name.mid(6);
        else if (value.endsWith("/DI")) ddi = name.mid(6);
    }
    if (di.isEmpty()) { di = "cmmndi"; rootAttrs << QVariant(QVariantList{"xmlns:cmmndi", "http://www.omg.org/spec/CMMN/20151109/CMMNDI"}); }
    if (dc.isEmpty()) { dc = "dc"; rootAttrs << QVariant(QVariantList{"xmlns:dc", "http://www.omg.org/spec/CMMN/20151109/DC"}); }
    if (ddi.isEmpty()) { ddi = "di"; rootAttrs << QVariant(QVariantList{"xmlns:di", "http://www.omg.org/spec/CMMN/20151109/DI"}); }
    ownRootAttrs(d, rootAttrs, true);

    QString out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<" + p + "definitions";
    for (const auto &v : rootAttrs)
        out += " " + v.toList().value(0).toString() + "=\"" + esc(v.toList().value(1).toString()) + "\"";
    out += ">\n";
    auto attrText = [](const QVariantMap &attrs) {
        QString text;
        for (auto it = attrs.begin(); it != attrs.end(); ++it)
            text += " " + it.key() + "=\"" + esc(it.value().toString()) + "\"";
        return text;
    };
    auto rawLines = [&](int indent, const QVariantList &raw) {
        for (const auto &v : raw) {
            const QString xml = v.typeId() == QMetaType::QVariantMap ? v.toMap().value("x").toString() : v.toString();
            for (const QString &line : xml.split('\n'))
                out += QString(indent * 2, ' ') + line + "\n";
        }
    };
    auto pad = [](int indent) { return QString(indent * 2, ' '); };
    rawLines(1, meta.value("rawRoot").toList());

    // A criterion belongs to the item it was read with, or else to the one
    // whose outline it sits on.
    QHash<QString, QString> hostOf;
    for (const auto &n : d.nodes) {
        if (!isCriterion(n.type))
            continue;
        QString host = n.props.value("on").toString();
        if (!d.node(host)) {
            double best = 14;
            for (const auto &o : d.nodes) {
                if (isCriterion(o.type) || o.type == "cmmn:caseFileItem") continue;
                const QPointF c = n.rect.center();
                const QRectF r = o.rect;
                if (!r.adjusted(-14, -14, 14, 14).contains(c)) continue;
                const double edge = std::min(std::min(std::abs(c.x() - r.left()), std::abs(c.x() - r.right())),
                                             std::min(std::abs(c.y() - r.top()), std::abs(c.y() - r.bottom())));
                if (edge < best) { best = edge; host = o.id; }
            }
        }
        hostOf[n.id] = host;
    }
    QHash<QString, QString> tagOf;
    for (auto it = kinds().begin(); it != kinds().end(); ++it) tagOf[it.value()] = it.key();
    auto defId = [](const Node &n) {
        const QString id = n.props.value("_def").toMap().value("id").toString();
        return id.isEmpty() ? "Def_" + n.id : id;
    };
    auto sentryId = [](const Node &c) {
        const QString id = c.props.value("_sentry").toMap().value("id").toString();
        return id.isEmpty() ? "Sentry_" + c.id : id;
    };
    auto criteriaOf = [&](int indent, const QString &host) {
        for (const auto &c : d.nodes)
            if (isCriterion(c.type) && hostOf.value(c.id) == host)
                out += pad(indent) + "<" + p + c.type.mid(5) + " id=\"" + esc(c.id) + "\"" + (c.name.isEmpty() ? QString() : " name=\"" + esc(c.name) + "\"")
                     + " sentryRef=\"" + esc(sentryId(c)) + "\" />\n";
    };
    std::function<void(int, const QString &)> body = [&](int indent, const QString &frame) {
        QVector<const Node *> items;
        for (const auto &n : d.nodes)
            if (n.parent == frame && tagOf.contains(n.type))
                items << &n;
        for (const Node *n : items) {
            const QVariantMap item = n->props.value("_item").toMap();
            out += pad(indent) + "<" + p + "planItem id=\"" + esc(n->id) + "\" definitionRef=\"" + esc(defId(*n)) + "\"" + attrText(item.value("attrs").toMap()) + ">\n";
            rawLines(indent + 1, item.value("raw").toList());
            criteriaOf(indent + 1, n->id);
            out += pad(indent) + "</" + p + "planItem>\n";
        }
        // The sentries of everything on this level, with what they wait for.
        for (const auto &c : d.nodes) {
            if (!isCriterion(c.type))
                continue;
            const Node *host = d.node(hostOf.value(c.id));
            if (!host || (host->id != frame && host->parent != frame))
                continue;
            if (host->id == frame && d.node(frame)->type != "cmmn:casePlan")
                continue;   // a stage's own criteria are written one level up
            const QVariantMap kept = c.props.value("_sentry").toMap();
            out += pad(indent) + "<" + p + "sentry id=\"" + esc(sentryId(c)) + "\">\n";
            int part = 0;
            for (const auto &e : d.edges) {
                const QString from = e.target == c.id ? e.source : e.source == c.id ? e.target : QString();
                const Node *source = d.node(from);
                if (!source || !tagOf.contains(source->type))
                    continue;
                QString event = kept.value("events").toMap().value(from).toString();
                if (event.isEmpty())
                    event = source->type == "cmmn:milestone" || source->type.endsWith("Listener") ? "occur" : "complete";
                out += pad(indent + 1) + "<" + p + "planItemOnPart id=\"" + esc(sentryId(c)) + QString("_on%1").arg(++part) + "\" sourceRef=\"" + esc(from)
                     + "\">\n" + pad(indent + 2) + "<" + p + "standardEvent>" + event + "</" + p + "standardEvent>\n" + pad(indent + 1) + "</" + p + "planItemOnPart>\n";
            }
            rawLines(indent + 1, kept.value("raw").toList());
            out += pad(indent) + "</" + p + "sentry>\n";
        }
        for (const Node *n : items) {
            const QVariantMap def = n->props.value("_def").toMap();
            const QString tag = tagOf.value(n->type);
            out += pad(indent) + "<" + p + tag + " id=\"" + esc(defId(*n)) + "\" name=\"" + esc(n->name) + "\"" + attrText(def.value("attrs").toMap()) + ">\n";
            rawLines(indent + 1, def.value("raw").toList());
            if (n->type == "cmmn:stage")
                body(indent + 1, n->id);
            out += pad(indent) + "</" + p + tag + ">\n";
        }
    };
    for (const Node *plan : plans) {
        const QVariantMap kept = plan->props.value("_case").toMap();
        const QString caseId = kept.value("id").toString().isEmpty() ? "Case_" + plan->id : kept.value("id").toString();
        const QString caseName = kept.contains("name") ? kept.value("name").toString() : plan->name;
        out += "  <" + p + "case id=\"" + esc(caseId) + "\"" + (caseName.isEmpty() ? QString() : " name=\"" + esc(caseName) + "\"")
             + attrText(kept.value("attrs").toMap()) + ">\n";
        QVector<const Node *> files;
        for (const auto &n : d.nodes)
            if (n.type == "cmmn:caseFileItem" && d.rootOf(n.id) == plan->id)
                files << &n;
        if (!files.isEmpty()) {
            const QString modelId = kept.value("fileModel").toString().isEmpty() ? caseId + "_files" : kept.value("fileModel").toString();
            out += "    <" + p + "caseFileModel id=\"" + esc(modelId) + "\">\n";
            for (const Node *f : files) {
                const QVariantMap item = f->props.value("_item").toMap();
                const QVariantList inner = item.value("raw").toList();
                out += "      <" + p + "caseFileItem id=\"" + esc(f->id) + "\" name=\"" + esc(f->name) + "\"" + attrText(item.value("attrs").toMap());
                if (inner.isEmpty()) {
                    out += " />\n";
                } else {
                    out += ">\n";
                    rawLines(4, inner);
                    out += "      </" + p + "caseFileItem>\n";
                }
            }
            out += "    </" + p + "caseFileModel>\n";
        }
        const QVariantMap def = plan->props.value("_def").toMap();
        out += "    <" + p + "casePlanModel id=\"" + esc(plan->id) + "\" name=\"" + esc(plan->name) + "\"" + attrText(def.value("attrs").toMap()) + ">\n";
        rawLines(3, def.value("raw").toList());
        body(3, plan->id);
        criteriaOf(3, plan->id);
        out += "    </" + p + "casePlanModel>\n";
        rawLines(2, kept.value("raw").toList());
        out += "  </" + p + "case>\n";
    }
    out += "  <" + di + ":CMMNDI>\n    <" + di + ":CMMNDiagram id=\"CMMNDiagram_1\">\n";
    for (const auto &n : d.nodes)
        out += "      <" + di + ":CMMNShape id=\"" + esc(n.id) + "_di\" cmmnElementRef=\"" + esc(n.id) + "\"" + kept(n.props, {}, true) + ">\n        <" + dc + ":Bounds x=\"" + num(n.rect.x())
             + "\" y=\"" + num(n.rect.y()) + "\" width=\"" + num(n.rect.width()) + "\" height=\"" + num(n.rect.height()) + "\" />\n      </" + di + ":CMMNShape>\n";
    for (const auto &e : d.edges) {
        if (e.points.size() < 2) continue;
        out += "      <" + di + ":CMMNEdge id=\"" + esc(e.id) + "_di\" sourceCMMNElementRef=\"" + esc(e.source) + "\" targetCMMNElementRef=\"" + esc(e.target) + "\"" + kept(e.props, e.name, true) + ">\n";
        for (const auto &pt : e.points)
            out += "        <" + ddi + ":waypoint x=\"" + num(pt.x()) + "\" y=\"" + num(pt.y()) + "\" />\n";
        out += "      </" + di + ":CMMNEdge>\n";
    }
    out += "    </" + di + ":CMMNDiagram>\n  </" + di + ":CMMNDI>\n</" + p + "definitions>\n";
    return out.toUtf8();
}

}
