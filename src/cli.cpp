#include "cli.h"
#include "docs.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

#include <QCoreApplication>
#include <QEventLoop>

#include "assistant.h"
#include "document.h"
#include "layout.h"
#include "history.h"
#include "ops.h"
#include "project.h"
#include "renderer.h"

namespace {

QTextStream &out() { static QTextStream s(stdout); return s; }
QTextStream &err() { static QTextStream s(stderr); return s; }

const char *kHelp =
    "swimlane - business process diagrams (BPMN 2.0, EPC, flowcharts, value chains)\n\n"
    "  swimlane [FILE|FOLDER]               open the modeler; a folder opens as a project\n"
    "  swimlane describe FILE [--json]      elements and flows, without geometry\n"
    "  swimlane check FILE [--json]         load the file and list modelling problems\n"
    "  swimlane export FILE OUT [--dark]    render to .svg, .pdf, or .png\n"
    "  swimlane layout FILE -o OUT          arrange the diagram automatically\n"
    "  swimlane reroute FILE -o OUT         draw all flows afresh, shapes stay in place\n"
    "  swimlane apply FILE OPS [-o OUT]     apply operations (JSON file, or - for stdin);\n"
    "                                       creates FILE when it does not exist\n"
    "  swimlane ask FILE QUESTION [--provider claude|copilot] [--project FOLDER] [--apply -o OUT]\n"
    "                                       ask the AI assistant about the diagram; with\n"
    "                                       --apply its changes are saved, with --project it\n"
    "                                       also knows the notes and diagrams in that folder\n"
    "  swimlane project FOLDER [--json]     the files of a project and what kind they are\n"
    "  swimlane versions FILE [--project FOLDER] [--json]\n"
    "                                       the saved states kept for a diagram, newest first;\n"
    "                                       each is a file that every other command can read\n"
    "  swimlane ops                         the operation format and element types\n"
    "  swimlane skill install               install the agent skill for Claude Code\n\n"
    "Files: .bpmn / .xml (BPMN 2.0) and .swim (all notations).\n";

int fail(const QString &message, bool json) {
    if (json) out() << QJsonDocument(QJsonObject{{"ok", false}, {"error", message}}).toJson(QJsonDocument::Compact) << "\n";
    err() << "swimlane: " << message << "\n";
    return 1;
}

}

namespace Cli {

bool isCommand(const QString &word) {
    static const QStringList commands{"describe", "check", "export", "layout", "reroute", "apply", "ask", "ops", "skill", "project", "versions",
                                      "help", "--help", "-h", "--version", "-v"};
    return commands.contains(word);
}

int run(const QStringList &arguments) {
    QStringList args = arguments;
    const QString command = args.takeFirst();
    const bool json = args.removeAll("--json") > 0;
    const bool dark = args.removeAll("--dark") > 0;
    QString output;
    if (const int i = args.indexOf("-o"); i >= 0 && i + 1 < args.size()) {
        output = args[i + 1];
        args.remove(i, 2);
    }

    if (command == "help" || command == "--help" || command == "-h") {
        out() << kHelp;
        return 0;
    }
    if (command == "--version" || command == "-v") {
        out() << "swimlane " << "0.2.0" << "\n";
        return 0;
    }
    if (command == "ops") {
        out() << Ops::spec();
        return 0;
    }
    if (command == "skill") {
        if (args.value(0) != "install")
            return fail("usage: swimlane skill install", json);
        QFile bundled(":/skill/SKILL.md");
        const QString dir = QDir::homePath() + "/.claude/skills/swimlane";
        QFile target(dir + "/SKILL.md");
        if (!bundled.open(QIODevice::ReadOnly) || !QDir().mkpath(dir) || !target.open(QIODevice::WriteOnly))
            return fail("could not write " + target.fileName(), json);
        target.write(bundled.readAll());
        out() << "Installed " << target.fileName() << "\n";
        return 0;
    }

    if (command == "project") {
        Project project(false);
        if (args.isEmpty() || !project.openFolder(args.first()))
            return fail("usage: swimlane project FOLDER [--json]", json);
        const QJsonObject described = project.describe();
        if (json) {
            out() << QJsonDocument(described).toJson(QJsonDocument::Indented);
            return 0;
        }
        out() << project.name() << "\n";
        for (const auto &v : described.value("files").toArray())
            out() << "  " << v.toObject().value("path").toString() << "  [" << v.toObject().value("kind").toString() << "]\n";
        return 0;
    }

    if (command == "versions") {
        if (const int i = args.indexOf("--project"); i >= 0 && i + 1 < args.size()) {
            History::setProject(QFileInfo(args[i + 1]).absoluteFilePath());
            args.remove(i, 2);
        }
        if (args.isEmpty())
            return fail("usage: swimlane versions FILE [--project FOLDER] [--json]", json);
        const QVariantList kept = History::versions(args.first());
        if (json) {
            QJsonArray list;
            for (const auto &v : kept)
                list.append(QJsonObject{{"file", v.toMap().value("id").toString()}, {"time", v.toMap().value("time").toString()}});
            out() << QJsonDocument(QJsonObject{{"ok", true}, {"versions", list}}).toJson(QJsonDocument::Indented);
        } else {
            for (const auto &v : kept)
                out() << v.toMap().value("time").toString() << "  " << v.toMap().value("id").toString() << "\n";
        }
        return 0;
    }

    if (args.isEmpty())
        return fail("missing FILE. See swimlane --help.", json);
    const QString path = args.takeFirst();
    Diagram d;
    QString error;
    const bool exists = QFileInfo::exists(path);
    if (!(command == "apply" && !exists) && !Files::load(path, d, &error))
        return fail(error, json);

    if (command == "ask") {
        const bool applyChanges = args.removeAll("--apply") > 0;
        QString provider;
        if (const int i = args.indexOf("--provider"); i >= 0 && i + 1 < args.size()) {
            provider = args[i + 1];
            args.remove(i, 2);
        }
        QString folder;
        if (const int i = args.indexOf("--project"); i >= 0 && i + 1 < args.size()) {
            folder = args[i + 1];
            args.remove(i, 2);
        }
        if (args.isEmpty())
            return fail("usage: swimlane ask FILE QUESTION [--provider claude|copilot] [--project FOLDER] [--apply -o OUT]", json);
        Project project(false);
        if (!folder.isEmpty() && !project.openFolder(folder))
            return fail(folder + " is not a folder", json);
        Document document;
        if (!document.open(path))
            return fail(document.message(), json);
        Assistant assistant(&document);
        assistant.setProject(&project);
        if (!provider.isEmpty()) assistant.setProvider(provider);
        QEventLoop loop;
        QObject::connect(&assistant, &Assistant::busyChanged, &loop, [&] { if (!assistant.busy()) loop.quit(); });
        assistant.send(args.join(' '));
        if (assistant.busy()) loop.exec();
        QCoreApplication::processEvents();
        const QVariantMap last = assistant.messages().isEmpty() ? QVariantMap() : assistant.messages().last().toMap();
        const bool ok = last.value("role") == "assistant";
        if (json) {
            out() << QJsonDocument(QJsonObject{{"ok", ok}, {"answer", last.value("text").toString()},
                                               {"note", last.value("note").toString()}}).toJson(QJsonDocument::Indented);
        } else {
            (ok ? out() : err()) << last.value("text").toString() << "\n";
            if (!last.value("note").toString().isEmpty()) out() << "\n[" << last.value("note").toString() << "]\n";
        }
        if (ok && applyChanges && document.dirty()) {
            const QString target = output.isEmpty() ? path : output;
            if (!Files::save(target, document.diagram(), &error))
                return fail(error, json);
            if (!json) out() << "Wrote " << target << "\n";
        }
        return ok ? 0 : 1;
    }

    if (command == "describe") {
        if (json) {
            out() << QJsonDocument(d.describe()).toJson(QJsonDocument::Indented);
            return 0;
        }
        out() << d.name << "\n";
        for (const auto &n : d.nodes)
            out() << "  " << n.id << "  [" << n.type << "]  " << QString(n.name).replace('\n', ' ')
                  << (n.parent.isEmpty() ? "" : "  (in " + n.parent + ")") << "\n";
        for (const auto &e : d.edges)
            out() << "  " << e.source << " -> " << e.target << (e.name.isEmpty() ? "" : "  \"" + e.name + "\"")
                  << "  [" << e.type << "]\n";
        return 0;
    }
    if (command == "check") {
        const QJsonArray issues = Ops::check(d);
        int errors = 0;
        for (const auto &v : issues) errors += v.toObject().value("level") == "error";
        if (json) {
            out() << QJsonDocument(QJsonObject{{"ok", errors == 0}, {"nodes", d.nodes.size()}, {"edges", d.edges.size()},
                                               {"issues", issues}}).toJson(QJsonDocument::Indented);
        } else {
            out() << d.nodes.size() << " elements, " << d.edges.size() << " flows, " << issues.size() << " findings\n";
            for (const auto &v : issues)
                out() << "  " << v.toObject().value("level").toString() << ": " << v.toObject().value("message").toString() << "\n";
        }
        return errors == 0 ? 0 : 1;
    }
    if (command == "export") {
        if (args.isEmpty())
            return fail("usage: swimlane export FILE OUT.svg|.pdf|.png|.html|.md [--dark]", json);
        const QString kind = QFileInfo(args.first()).suffix().toLower();
        const bool written = kind == "html" || kind == "htm" || kind == "md" ? Docs::write(d, args.first(), &error)
                                                                             : Render::exportFile(d, args.first(), dark, QColor("#FFD60A"), &error);
        if (!written)
            return fail(error, json);
        if (json) out() << QJsonDocument(QJsonObject{{"ok", true}, {"file", args.first()}}).toJson(QJsonDocument::Compact) << "\n";
        else out() << "Wrote " << args.first() << "\n";
        return 0;
    }
    if (command == "layout" || command == "reroute") {
        if (output.isEmpty())
            return fail(command + " needs -o OUT, so the original stays as it is", json);
        if (command == "layout") Layout::autoLayout(d);
        else Layout::rerouteAll(d);
        if (!Files::save(output, d, &error))
            return fail(error, json);
        if (json) out() << QJsonDocument(QJsonObject{{"ok", true}, {"file", output}}).toJson(QJsonDocument::Compact) << "\n";
        else out() << "Wrote " << output << "\n";
        return 0;
    }
    if (command == "apply") {
        if (args.isEmpty())
            return fail("usage: swimlane apply FILE OPS.json [-o OUT]", json);
        QFile source(args.first());
        const bool opened = args.first() == "-" ? source.open(stdin, QIODevice::ReadOnly) : source.open(QIODevice::ReadOnly);
        if (!opened)
            return fail("could not read " + args.first(), json);
        QJsonParseError parse;
        const QJsonDocument doc = QJsonDocument::fromJson(source.readAll(), &parse);
        if (!doc.isArray())
            return fail("operations must be a JSON array: " + parse.errorString(), json);
        if (!exists) d.name = QFileInfo(path).completeBaseName();
        const Ops::Result result = Ops::apply(d, doc.array());
        const QString target = output.isEmpty() ? path : output;
        if (result.applied > 0 && !Files::save(target, d, &error))
            return fail(error, json);
        if (result.applied > 0 && d.meta.contains("colors"))
            Palette::adopt(target, d.colors());
        if (json) {
            out() << QJsonDocument(QJsonObject{{"ok", result.errors.isEmpty()}, {"applied", result.applied}, {"file", target},
                                               {"errors", QJsonArray::fromStringList(result.errors)}}).toJson(QJsonDocument::Compact) << "\n";
        } else {
            out() << result.applied << " operations applied to " << target << "\n";
        }
        for (const QString &e : result.errors) err() << "swimlane: " << e << "\n";
        return result.errors.isEmpty() ? 0 : 1;
    }
    return fail("unknown command " + command, json);
}

}
