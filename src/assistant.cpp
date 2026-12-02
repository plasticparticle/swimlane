#include "assistant.h"
#include <QJsonArray>
#include <QHash>
#include <QSaveFile>
#include "history.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>

#include "ops.h"

namespace {

QString findTool(const QString &name) {
    QString found = QStandardPaths::findExecutable(name);
    if (!found.isEmpty())
        return found;
    // Started from the launcher, the app does not see the shell's PATH, so
    // look where these tools usually get installed.
    const QString home = QDir::homePath();
    const QStringList extra{home + "/.local/bin", home + "/.local/share/mise/shims",
                            home + "/.local/share/mise/command-wrappers/bin", home + "/.bun/bin",
                            home + "/.npm-global/bin", home + "/.claude/local", "/usr/local/bin", "/opt/homebrew/bin"};
    return QStandardPaths::findExecutable(name, extra);
}

}

Assistant::Assistant(Document *document, QObject *parent) : QObject(parent), m_doc(document) {
    connect(&m_process, &QProcess::finished, this, &Assistant::finished);
    connect(&m_process, &QProcess::stateChanged, this, &Assistant::busyChanged);
    connect(&m_process, &QProcess::readyReadStandardOutput, this, [this] {
        if (m_streaming) feed(m_process.readAllStandardOutput());
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            append("error", tr("Could not start %1.").arg(m_process.program()));
    });
    refreshProviders();
    const QString saved = QSettings().value("assistant/provider").toString();
    m_provider = saved.isEmpty() ? "claude" : saved;
    // Fall back to whichever tool is installed.
    if (!available())
        for (const auto &p : m_providers)
            if (p.toMap().value("available").toBool())
                m_provider = p.toMap().value("id").toString();
}

Assistant::~Assistant() {
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
        m_process.waitForFinished(1000);
    }
}

void Assistant::refreshProviders() {
    m_providers = {
        QVariantMap{{"id", "claude"}, {"name", "Claude"}, {"tool", "claude"}, {"path", findTool("claude")}},
        QVariantMap{{"id", "copilot"}, {"name", "GitHub Copilot"}, {"tool", "copilot"}, {"path", findTool("copilot")}},
    };
    for (auto &p : m_providers) {
        QVariantMap m = p.toMap();
        m["available"] = !m.value("path").toString().isEmpty();
        p = m;
    }
    emit providersChanged();
    emit providerChanged();
}

QString Assistant::executable(const QString &provider) const {
    for (const auto &p : m_providers)
        if (p.toMap().value("id") == provider)
            return p.toMap().value("path").toString();
    return {};
}

bool Assistant::available() const { return !executable(m_provider).isEmpty(); }

void Assistant::setProvider(const QString &provider) {
    if (provider == m_provider)
        return;
    m_provider = provider;
    QSettings().setValue("assistant/provider", provider);
    emit providerChanged();
}

void Assistant::append(const QString &role, const QString &text, const QString &note, const QStringList &steps) {
    m_messages << QVariantMap{{"role", role}, {"text", text}, {"note", note}, {"steps", steps}};
    store();
    emit messagesChanged();
}

void Assistant::clear() {
    stop();
    m_messages.clear();
    store();
    emit messagesChanged();
}

void Assistant::setProject(Project *project) {
    m_project = project;
    // Each project has its own conversation, which is there again next time.
    connect(project, &Project::changed, this, &Assistant::restore);
    restore();
}

QString Assistant::chatFile() const {
    if (m_project && m_project->isOpen())
        return m_project->path() + "/.swimlane/chat.json";
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/chat.json";
}

void Assistant::store() const {
    const QString path = chatFile();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(QJsonArray::fromVariantList(m_messages.mid(std::max<qsizetype>(0, m_messages.size() - 200)))).toJson(QJsonDocument::Compact));
    file.commit();
}

void Assistant::restore() {
    if (busy())
        return;
    QFile file(chatFile());
    m_messages = file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).array().toVariantList() : QVariantList();
    emit messagesChanged();
}

QString Assistant::applyReply(const QJsonArray &ops) {
    QJsonArray here;
    QStringList order;
    QHash<QString, QJsonArray> elsewhere;
    QStringList lines;
    const bool project = m_project && m_project->isOpen();
    for (const auto &v : ops) {
        const QJsonObject op = v.toObject();
        const QString file = QDir::cleanPath(op.value("file").toString());
        if (!op.contains("file") || (project && m_project->absolute(file) == m_doc->filePath())) {
            here << op;
            continue;
        }
        // Only inside the project, and never into its hidden folders.
        if (!project || QDir::isAbsolutePath(file) || file.startsWith("..") || file.startsWith('.') || file.contains("/.")) {
            lines << tr("%1: outside the project, left alone").arg(op.value("file").toString());
            continue;
        }
        if (!elsewhere.contains(file)) order << file;
        elsewhere[file] << op;
    }
    if (!here.isEmpty()) {
        QStringList problems;
        const int applied = m_doc->applyOps(here, &problems);
        lines << (applied > 0 ? tr("%n change(s) applied · Ctrl+Z undoes them", "", applied) : tr("No changes could be applied"));
        lines << problems;
    }
    for (const QString &file : order) {
        const QString path = m_project->absolute(file), suffix = QFileInfo(file).suffix().toLower();
        const QJsonArray list = elsewhere.value(file);
        bool open = false;
        for (const auto &tab : m_doc->tabs()) open |= tab.toMap().value("path").toString() == path;
        if (open) {
            lines << tr("%1 is open in another tab; bring it to the front and ask again").arg(file);
            continue;
        }
        QDir().mkpath(QFileInfo(path).absolutePath());
        if (list.first().toObject().value("op") == "note") {
            if (!Project::isNote(path)) { lines << tr("%1: notes are Markdown or text files").arg(file); continue; }
            History::keep(path);
            QSaveFile out(path);
            const QByteArray text = list.last().toObject().value("text").toString().toUtf8();
            if (out.open(QIODevice::WriteOnly) && out.write(text) == text.size() && out.commit()) {
                History::keep(path);
                lines << tr("%1 written · the earlier version is kept").arg(file);
            } else {
                lines << tr("Could not write %1.").arg(file);
            }
            continue;
        }
        if (!QStringList{"bpmn", "swim", "dmn", "cmmn"}.contains(suffix)) { lines << tr("%1: not a diagram file").arg(file); continue; }
        Diagram d;
        QString error;
        if (QFileInfo::exists(path) && !Files::load(path, d, &error)) { lines << error; continue; }
        if (d.name.isEmpty()) d.name = QFileInfo(path).completeBaseName();
        const Ops::Result result = Ops::apply(d, list);
        if (QFileInfo::exists(path)) History::keep(path);
        if (result.applied == 0 || !Files::save(path, d, &error)) {
            lines << (error.isEmpty() ? tr("%1: no changes could be applied").arg(file) : error);
        } else {
            if (d.meta.contains("colors")) Palette::adopt(path, d.colors());
            History::keep(path);
            lines << tr("%1: %n change(s) saved · the earlier version is kept", "", result.applied).arg(file);
        }
        lines << result.errors;
    }
    if (!order.isEmpty()) m_project->refresh();
    return lines.join("\n");
}

void Assistant::feed(const QByteArray &output) {
    m_pending += output;
    for (qsizetype end; (end = m_pending.indexOf('\n')) >= 0; m_pending.remove(0, end + 1)) {
        const QJsonDocument line = QJsonDocument::fromJson(m_pending.left(end));
        if (line.isObject())
            event(line.object());
    }
}

void Assistant::step(const QString &text) {
    const QString clean = text.trimmed();
    if (clean.isEmpty() || (!m_steps.isEmpty() && m_steps.last() == clean))
        return;
    m_steps << clean;
    emit progressChanged();
}

void Assistant::event(const QJsonObject &event) {
    const QString type = event.value("type").toString();
    if (type == "stream_event") {
        const QJsonObject inner = event.value("event").toObject();
        const QString kind = inner.value("type").toString();
        const QJsonObject delta = inner.value("delta").toObject();
        if (kind == "message_start") {
            // Text before a tool was used was a remark on the way, not the
            // answer: it joins the steps and the answer starts afresh.
            step(draft());
            m_draft.clear();
            emit progressChanged();
        } else if (kind == "content_block_delta" && delta.value("type") == "text_delta") {
            m_draft += delta.value("text").toString();
            emit progressChanged();
        } else if (kind == "content_block_delta" && delta.value("type") == "thinking_delta") {
            // Most tools keep the thoughts to themselves and send nothing
            // here; what does arrive is shown as it is.
            m_thought += delta.value("thinking").toString();
        } else if (kind == "content_block_stop" && !m_thought.trimmed().isEmpty()) {
            step(m_thought);
            m_thought.clear();
        }
    } else if (type == "assistant") {
        const QString root = m_process.workingDirectory();
        auto shorter = [&](QString path) { return path.startsWith(root + "/") ? path.mid(root.size() + 1) : path; };
        for (const auto &v : event.value("message").toObject().value("content").toArray()) {
            const QJsonObject block = v.toObject();
            if (block.value("type") != "tool_use")
                continue;
            const QString tool = block.value("name").toString();
            const QJsonObject input = block.value("input").toObject();
            if (tool == "Read") step(tr("Reads %1").arg(shorter(input.value("file_path").toString())));
            else if (tool == "Glob") step(tr("Looks for files named %1").arg(input.value("pattern").toString()));
            else if (tool == "Grep") step(tr("Searches the project for “%1”").arg(input.value("pattern").toString()));
            else step(tr("Uses %1").arg(tool));
        }
    } else if (type == "result") {
        m_answered = true;
        m_failed = event.value("is_error").toBool();
        m_answer = event.value("result").toString();
    }
}

QString Assistant::draft() const {
    // The operations at the end are for the app, not for reading along.
    const qsizetype block = m_draft.indexOf("```bpmops");
    return (block < 0 ? m_draft : m_draft.left(block)).trimmed();
}

void Assistant::stop() {
    if (m_process.state() == QProcess::NotRunning)
        return;
    m_stopped = true;
    m_process.kill();
}

QString Assistant::systemPrompt(bool withProject) {
    const QString files = withProject
        ? QStringLiteral(
            "The diagram is part of a project: a folder with further diagrams, notes, images, and other material. "
            "The list of its files, the text of its notes, and its other diagrams come with every message; treat "
            "them as background the user wants you to know and use. Your working directory is the project folder, "
            "and you have read-only file tools: use them to look at an image, a PDF, or a file that was cut or "
            "left out, when the question needs it. You cannot run commands or write files yourself. Besides the "
            "open diagram you can change or create other diagrams of the project: put \"file\":\"relative/path.bpmn\" "
            "on each operation meant for that file (.bpmn, .dmn, .cmmn, or .swim; it is created if missing, and "
            "saved at once with the earlier version kept). {\"op\":\"note\",\"file\":\"notes/name.md\",\"text\":\"...\"} "
            "writes a Markdown note in full. Operations without \"file\" go to the open diagram. A decision model "
            "(DMN) or a case model (CMMN) is a diagram of its own: when asked for one, create it as a new .dmn or "
            ".cmmn file of the project, never as shapes inside a BPMN diagram, and set the prop \"link\" of the "
            "element it belongs to (a business rule task, a call activity) to that file. The same goes for any "
            "further process: a new diagram is a new file. Say which files you are changing. ")
        : QStringLiteral("You cannot run tools or read files. ");
    return QStringLiteral(
        "You are the assistant built into Swimlane, a desktop modeler for business process diagrams (BPMN 2.0, EPC, "
        "flowcharts, value chains). The user is looking at one diagram, which you receive as JSON with every "
        "message. Help them understand it, review it, and change it.\n\n"
        "Answer in the language the user writes in. Be brief and concrete: refer to elements by their name, not "
        "their id. Use short Markdown; no headings for short answers.\n\n") + files + QStringLiteral(
        "The only way you change the diagram is by ending your reply with ONE "
        "fenced code block tagged bpmops that holds a JSON array of operations; the app applies it and the user can "
        "undo it. Emit operations only when the user asks for a change, and never say you changed something "
        "without emitting them. Before the block, say in a sentence or two what you are changing. Keep existing "
        "ids; do not rebuild what already exists.\n\n") + Ops::spec();
}

QString Assistant::buildPrompt(const QString &text) const {
    QString prompt;
    const bool project = m_project && m_project->isOpen();
    // Copilot takes the whole prompt as one argument, which the system
    // limits to 128 kB; Claude reads it from its input.
    if (project)
        prompt += m_project->context(m_doc->filePath(), m_provider == "copilot" ? 50000 : 150000) + "\n";
    prompt += "The open diagram";
    if (project && m_project->contains(m_doc->filePath()))
        prompt += " (" + m_project->relative(m_doc->filePath()) + ")";
    prompt += ":\n";
    prompt += QString::fromUtf8(QJsonDocument(m_doc->diagram().describe()).toJson(QJsonDocument::Compact));
    if (!m_doc->selection().isEmpty())
        prompt += "\n\nSelected by the user right now: " + m_doc->selection().join(", ");
    // The diagram is sent fresh every time, so only the talk itself is
    // repeated, and only the recent part of it.
    QStringList history;
    const int from = std::max<int>(0, m_messages.size() - 12);
    for (int i = from; i < m_messages.size(); ++i) {
        const QVariantMap m = m_messages[i].toMap();
        if (m.value("role") == "user") history << "User: " + m.value("text").toString();
        else if (m.value("role") == "assistant") history << "Assistant: " + m.value("text").toString();
    }
    if (!history.isEmpty())
        prompt += "\n\nThe conversation so far:\n" + history.join("\n\n");
    prompt += "\n\nUser: " + text;
    return prompt;
}

QString Assistant::extractOps(const QString &reply, QJsonArray *ops) {
    static const QRegularExpression block("```(bpmops|json)?[ \\t]*\\n(.*?)```", QRegularExpression::DotMatchesEverythingOption);
    QString shown = reply;
    auto it = block.globalMatch(reply);
    while (it.hasNext()) {
        const auto match = it.next();
        const QJsonDocument doc = QJsonDocument::fromJson(match.captured(2).toUtf8());
        // A JSON block only counts when it really is a list of operations.
        if (!doc.isArray() || doc.array().isEmpty() || !doc.array().first().toObject().contains("op"))
            continue;
        if (match.captured(1) != "bpmops" && !ops->isEmpty())
            continue;
        for (const auto &v : doc.array())
            ops->append(v);
        shown.remove(match.captured(0));
    }
    return shown.trimmed();
}

void Assistant::send(const QString &text) {
    const QString message = text.trimmed();
    if (message.isEmpty() || busy())
        return;
    const QString tool = executable(m_provider);
    if (tool.isEmpty()) {
        append("error", m_provider == "copilot"
               ? tr("The GitHub Copilot CLI is not installed. Install it and sign in with \"copilot login\".")
               : tr("Claude Code is not installed. Install it and sign in by running \"claude\" once in a terminal."));
        return;
    }
    const QString prompt = buildPrompt(message);
    append("user", message);
    m_stopped = false;
    m_streaming = m_provider != "copilot";
    m_answered = m_failed = false;
    m_pending.clear();
    m_steps.clear();
    m_draft.clear();
    m_thought.clear();
    m_answer.clear();
    emit progressChanged();

    // Without a project the tool runs in an empty directory of its own and
    // gets no tools at all. With one it runs in the project folder and may
    // read there, nothing more: no writing, no commands, no network.
    const bool project = m_project && m_project->isOpen();
    QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/assistant";
    QDir().mkpath(dir);
    if (project)
        dir = m_project->path();
    const QString system = systemPrompt(project);
    m_process.setWorkingDirectory(dir);
    m_process.setProcessChannelMode(QProcess::SeparateChannels);
    if (m_provider == "copilot") {
        const QString whole = system + "\n\n" + prompt;
        if (whole.toUtf8().size() > 120000) {
            append("error", tr("This diagram is too large to send to Copilot in one message."));
            return;
        }
        QStringList arguments{"-p", whole, "-s", "--no-color", "--no-custom-instructions", "--no-ask-user", "--disable-builtin-mcps"};
        if (project)
            arguments << "--available-tools" << "view" << "rg" << "glob";
        m_process.start(tool, arguments);
        m_process.closeWriteChannel();
    } else {
        // Only the user's own settings are loaded, so a project folder that
        // came from somewhere else cannot bring hooks or permissions along.
        m_process.start(tool, {"-p", "--output-format", "stream-json", "--verbose", "--include-partial-messages", "--tools", project ? "Read,Glob,Grep" : "", "--strict-mcp-config",
                               "--no-session-persistence", "--setting-sources", "user", "--system-prompt", system});
        m_process.write(prompt.toUtf8());
        m_process.closeWriteChannel();
    }
}

void Assistant::finished(int code, QProcess::ExitStatus status) {
    QString reply;
    if (m_streaming) {
        feed(m_process.readAllStandardOutput() + "\n");
        reply = (m_answered ? m_answer : m_draft).trimmed();
        if (m_failed) code = code == 0 ? 1 : code;
    } else {
        reply = QString::fromUtf8(m_process.readAllStandardOutput()).trimmed();
    }
    const QString errors = QString::fromUtf8(m_process.readAllStandardError()).trimmed();
    // The steps stay with the message, so the way to an answer can be
    // looked at afterwards.
    const QStringList steps = m_steps;
    m_steps.clear();
    m_draft.clear();
    emit progressChanged();
    if (m_stopped) {
        append("error", tr("Stopped."), {}, steps);
        return;
    }
    if (status != QProcess::NormalExit || code != 0 || reply.isEmpty()) {
        QString detail = errors.isEmpty() ? reply : errors;
        if (detail.size() > 600) detail = detail.left(600) + "…";
        append("error", tr("The assistant did not answer (exit code %1).").arg(code) + (detail.isEmpty() ? "" : "\n\n" + detail), {}, steps);
        return;
    }
    QJsonArray ops;
    const QString shown = extractOps(reply, &ops);
    const QString note = ops.isEmpty() ? QString() : applyReply(ops);
    append("assistant", shown.isEmpty() ? tr("Done.") : shown, note, steps);
}
