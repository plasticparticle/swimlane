#include "docs.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFileInfo>
#include <QPainter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSvgGenerator>
#include <QTextDocument>

#include "renderer.h"

namespace {

QString tr(const char *text) { return QCoreApplication::translate("Docs", text); }

QString svg(const Diagram &d) {
    const QRectF bounds = Render::contentBounds(d).adjusted(-20, -30, 20, 20);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    QSvgGenerator generator;
    generator.setOutputDevice(&buffer);
    generator.setSize(bounds.size().toSize());
    generator.setViewBox(QRectF(QPointF(0, 0), bounds.size()));
    generator.setTitle(d.name);
    QPainter p(&generator);
    p.translate(-bounds.topLeft());
    Render::paint(p, d, Style::lightStyle(QColor("#2f6fed")));
    p.end();
    QString text = QString::fromUtf8(bytes);
    // Only the picture itself goes into the page.
    return text.mid(text.indexOf("<svg"));
}

// Notes are Markdown; the page wants HTML.
QString noteHtml(const QString &markdown) {
    QTextDocument doc;
    doc.setMarkdown(markdown);
    QString html = doc.toHtml();
    const int from = html.indexOf("<body"), to = html.lastIndexOf("</body>");
    html = html.mid(html.indexOf('>', from) + 1, to - html.indexOf('>', from) - 1);
    // Qt writes its own inline styles; the page has a stylesheet. Bold and
    // italic are spans there, so those are turned into proper elements.
    static const QRegularExpression bold("<span style=\"[^\"]*font-weight:(?:600|700)[^\"]*\">(.*?)</span>");
    static const QRegularExpression italic("<span style=\"[^\"]*font-style:italic[^\"]*\">(.*?)</span>");
    static const QRegularExpression code("<span style=\"[^\"]*font-family:[^\"]*mono[^\"]*\">(.*?)</span>", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression style(" style=\"[^\"]*\"");
    html.replace(bold, "<strong>\\1</strong>").replace(italic, "<em>\\1</em>").replace(code, "<code>\\1</code>");
    return html.remove(style).trimmed();
}

struct Field { QString name, type, description; };

QVector<Field> fields(const QString &data) {
    QVector<Field> rows;
    for (const QString &raw : data.split('\n')) {
        const QString line = raw.trimmed();
        if (line.isEmpty()) continue;
        Field f;
        const int colon = line.indexOf(':');
        f.name = colon < 0 ? line : line.left(colon).trimmed();
        QString rest = colon < 0 ? QString() : line.mid(colon + 1).trimmed();
        const int dash = rest.indexOf(" - ");
        if (rest.startsWith("- ")) { f.description = rest.mid(2).trimmed(); rest.clear(); }
        else if (dash >= 0) { f.description = rest.mid(dash + 3).trimmed(); rest = rest.left(dash).trimmed(); }
        f.type = rest;
        rows << f;
    }
    return rows;
}

// The elements in an order a reader can follow: frame by frame, and in
// each from left to right, top to bottom.
struct Section { QString title; QVector<const Node *> nodes; };

QVector<Section> sections(const Diagram &d) {
    QVector<Section> list;
    QHash<QString, int> index;
    auto titleOf = [&](const Node &n) {
        QStringList path;
        for (const Node *up = d.node(n.parent); up; up = d.node(up->parent))
            if (Types::isContainer(up->type) || Types::isFrame(up->type) || Types::isSubProcess(up->type))
                path.prepend(up->name.isEmpty() ? Types::label(up->type) : up->name);
        return path.join(" › ");
    };
    for (const auto &n : d.nodes) {
        if (n.hidden() || Types::isContainer(n.type) || n.type == "cmmn:entryCriterion" || n.type == "cmmn:exitCriterion")
            continue;
        const QString title = titleOf(n);
        if (!index.contains(title)) {
            index[title] = list.size();
            list.append({title, {}});
        }
        list[index[title]].nodes << &n;
    }
    for (auto &s : list)
        std::stable_sort(s.nodes.begin(), s.nodes.end(), [](const Node *a, const Node *b) {
            return std::abs(a->rect.center().x() - b->rect.center().x()) > 30 ? a->rect.center().x() < b->rect.center().x()
                                                                             : a->rect.center().y() < b->rect.center().y();
        });
    return list;
}

QString typeName(const Node &n) { return Types::label(Types::isSticker(n.type, n.props) ? QString("bpmn:sticker") : n.type); }

QStringList leadsTo(const Diagram &d, const Node &n) {
    QStringList next;
    for (const auto &e : d.edges) {
        if (e.source != n.id) continue;
        const Node *t = d.node(e.target);
        if (!t || t->hidden()) continue;
        const QString name = t->name.isEmpty() ? Types::label(t->type) : t->name.simplified();
        next << (e.name.isEmpty() ? name : name + " (" + e.name.simplified() + ")");
    }
    return next;
}

}

namespace Docs {

QString html(const Diagram &d) {
    auto h = [](const QString &s) { return s.toHtmlEscaped(); };
    QString out = "<!doctype html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n<title>"
                + h(d.name) + "</title>\n<style>\n"
                  "body{font:15px/1.55 system-ui,sans-serif;color:#1c1d21;max-width:960px;margin:2.5rem auto;padding:0 1.25rem}\n"
                  "h1{font-size:1.9rem;margin:0 0 .3rem}h2{font-size:1.25rem;margin:2.4rem 0 .6rem;padding-bottom:.3rem;border-bottom:1px solid #d9dbe1}\n"
                  "h3{font-size:1.05rem;margin:1.6rem 0 .2rem}.kind{color:#666b75;font-size:.85rem}\n"
                  ".picture{overflow-x:auto;border:1px solid #d9dbe1;border-radius:6px;padding:.5rem;margin:1.2rem 0}.picture svg{max-width:100%;height:auto}\n"
                  ".pill{display:inline-block;background:#e8eefc;color:#1d3f91;border-radius:999px;padding:.05rem .6rem;font-size:.8rem;margin-right:.3rem}\n"
                  ".dot{display:inline-block;width:.7rem;height:.7rem;border-radius:50%;vertical-align:baseline;margin-right:.3rem}\n"
                  "table{border-collapse:collapse;margin:.6rem 0;font-size:.9rem}th,td{border:1px solid #d9dbe1;padding:.3rem .6rem;text-align:left;vertical-align:top}\n"
                  "th{background:#f3f4f7}th.in{background:#e3edfd}th.out{background:#e2f4e6}td.mono,code{font-family:ui-monospace,monospace;font-size:.85rem}\n"
                  ".next{color:#666b75;font-size:.9rem}footer{margin-top:3rem;color:#8a8f98;font-size:.8rem}\n"
                  "</style>\n</head>\n<body>\n<h1>" + h(d.name) + "</h1>\n";
    int steps = 0;
    for (const auto &n : d.nodes) steps += !n.hidden() && !Types::isContainer(n.type) && !Types::isArtifact(n.type);
    out += "<p class=\"kind\">" + h(tr("%1 elements, %2 connections").arg(steps).arg(d.edges.size())) + "</p>\n";
    out += "<div class=\"picture\">" + svg(d) + "</div>\n";
    for (const Section &s : sections(d)) {
        out += "<h2>" + h(s.title.isEmpty() ? tr("Elements") : s.title) + "</h2>\n";
        for (const Node *n : s.nodes) {
            const QColor colour = d.colorOf(n->props);
            out += "<h3 id=\"" + h(n->id) + "\">" + (colour.isValid() ? "<span class=\"dot\" style=\"background:" + colour.name() + "\" title=\"" + h(d.colorName(n->props)) + "\"></span>" : QString())
                 + h(n->name.isEmpty() ? typeName(*n) : n->name.simplified()) + "</h3>\n<p class=\"kind\">" + h(typeName(*n));
            for (const QString &label : Types::labelsOf(n->props)) out += " <span class=\"pill\">" + h(label) + "</span>";
            out += "</p>\n";
            if (!n->props.value("notes").toString().trimmed().isEmpty())
                out += noteHtml(n->props.value("notes").toString()) + "\n";
            const QVector<Field> data = fields(n->props.value("data").toString());
            if (!data.isEmpty()) {
                out += "<table><tr><th>" + h(tr("Field")) + "</th><th>" + h(tr("Type")) + "</th><th>" + h(tr("Meaning")) + "</th></tr>\n";
                for (const Field &f : data)
                    out += "<tr><td class=\"mono\">" + h(f.name) + "</td><td class=\"mono\">" + h(f.type) + "</td><td>" + h(f.description) + "</td></tr>\n";
                out += "</table>\n";
            }
            if (n->props.contains("table")) {
                const QVariantMap table = n->props.value("table").toMap();
                const QVariantList inputs = table.value("inputs").toList(), outputs = table.value("outputs").toList();
                out += "<table><tr><th>" + h(table.value("hitPolicy").toString()) + "</th>";
                for (const auto &v : inputs) out += "<th class=\"in\">" + h(v.toMap().value("label").toString()) + "</th>";
                for (const auto &v : outputs) out += "<th class=\"out\">" + h(v.toMap().value("label").toString()) + "</th>";
                out += "</tr>\n";
                int r = 0;
                for (const auto &rule : table.value("rules").toList()) {
                    out += QString("<tr><td>%1</td>").arg(++r);
                    for (int c = 0; c < inputs.size() + outputs.size(); ++c) {
                        const QString cell = rule.toList().value(c).toString();
                        out += "<td class=\"mono\">" + (cell.isEmpty() ? QString("–") : h(cell)) + "</td>";
                    }
                    out += "</tr>\n";
                }
                out += "</table>\n";
            }
            if (!n->props.value("expression").toString().isEmpty())
                out += "<p><code>" + h(n->props.value("expression").toString()) + "</code></p>\n";
            if (!n->props.value("link").toString().isEmpty())
                out += "<p class=\"next\">↗ <a href=\"" + h(n->props.value("link").toString()) + "\">" + h(n->props.value("link").toString()) + "</a></p>\n";
            const QStringList next = leadsTo(d, *n);
            if (!next.isEmpty())
                out += "<p class=\"next\">→ " + h(next.join(" · ")) + "</p>\n";
        }
    }
    QString flows;
    for (const auto &e : d.edges) {
        if (!Types::hasDetails(e.props)) continue;
        const Node *s = d.node(e.source), *t = d.node(e.target);
        flows += "<h3>" + h((s ? s->name.simplified() : e.source) + " → " + (t ? t->name.simplified() : e.target)) + "</h3>\n";
        if (!e.name.isEmpty()) flows += "<p class=\"kind\">" + h(e.name) + "</p>\n";
        for (const QString &label : Types::labelsOf(e.props)) flows += "<span class=\"pill\">" + h(label) + "</span>";
        flows += noteHtml(e.props.value("notes").toString()) + "\n";
    }
    if (!flows.isEmpty())
        out += "<h2>" + h(tr("Connections with notes")) + "</h2>\n" + flows;
    out += "<footer>" + h(tr("Written by Swimlane.")) + "</footer>\n</body>\n</html>\n";
    return out;
}

QString markdown(const Diagram &d, const QString &imageName) {
    QString out = "# " + d.name + "\n\n![" + d.name + "](" + imageName + ")\n";
    for (const Section &s : sections(d)) {
        out += "\n## " + (s.title.isEmpty() ? tr("Elements") : s.title) + "\n";
        for (const Node *n : s.nodes) {
            out += "\n### " + (n->name.isEmpty() ? typeName(*n) : n->name.simplified()) + "\n\n*" + typeName(*n) + "*";
            const QStringList labels = Types::labelsOf(n->props);
            if (!labels.isEmpty()) out += " · `" + labels.join("` `") + "`";
            if (!d.colorName(n->props).isEmpty()) out += " · " + d.colorName(n->props);
            out += "\n";
            if (!n->props.value("notes").toString().trimmed().isEmpty())
                out += "\n" + n->props.value("notes").toString().trimmed() + "\n";
            const QVector<Field> data = fields(n->props.value("data").toString());
            if (!data.isEmpty()) {
                out += "\n| " + tr("Field") + " | " + tr("Type") + " | " + tr("Meaning") + " |\n| --- | --- | --- |\n";
                for (const Field &f : data)
                    out += "| `" + f.name + "` | " + (f.type.isEmpty() ? QString() : "`" + f.type + "`") + " | " + f.description + " |\n";
            }
            if (n->props.contains("table")) {
                const QVariantMap table = n->props.value("table").toMap();
                const QVariantList inputs = table.value("inputs").toList(), outputs = table.value("outputs").toList();
                QString head = "\n| " + table.value("hitPolicy").toString(), rule = "| --- ";
                for (const auto &v : inputs + outputs) { head += " | " + v.toMap().value("label").toString(); rule += "| --- "; }
                out += head + " |\n" + rule + "|\n";
                int r = 0;
                for (const auto &row : table.value("rules").toList()) {
                    out += QString("| %1").arg(++r);
                    for (int c = 0; c < inputs.size() + outputs.size(); ++c) {
                        QString cell = row.toList().value(c).toString();
                        out += " | " + (cell.isEmpty() ? QString("–") : "`" + cell.replace('|', "\\|") + "`");
                    }
                    out += " |\n";
                }
            }
            if (!n->props.value("expression").toString().isEmpty())
                out += "\n`" + n->props.value("expression").toString() + "`\n";
            if (!n->props.value("link").toString().isEmpty())
                out += "\n↗ [" + n->props.value("link").toString() + "](" + n->props.value("link").toString() + ")\n";
            const QStringList next = leadsTo(d, *n);
            if (!next.isEmpty())
                out += "\n→ " + next.join(" · ") + "\n";
        }
    }
    return out;
}

bool write(const Diagram &d, const QString &path, QString *error) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    QString text;
    if (suffix == "md" || suffix == "markdown") {
        const QString image = QFileInfo(path).completeBaseName() + ".svg";
        if (!Render::exportFile(d, QFileInfo(path).absolutePath() + "/" + image, false, QColor("#2f6fed"), error))
            return false;
        text = markdown(d, image);
    } else {
        text = html(d);
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(text.toUtf8()) < 0 || !file.commit()) {
        if (error) *error = QCoreApplication::translate("Files", "Could not write %1: %2").arg(path, file.errorString());
        return false;
    }
    return true;
}

}
