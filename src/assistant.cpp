#include "assistant.h"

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

void Assistant::append(const QString &role, const QString &text, const QString &note) {
    m_messages << QVariantMap{{"role", role}, {"text", text}, {"note", note}};
    emit messagesChanged();
}

void Assistant::clear() {
    stop();
    m_messages.clear();
    emit messagesChanged();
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
            "left out, when the question needs it. You cannot write files or run commands, and you can only "
            "change the diagram that is open, not the other files. ")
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
        m_process.start(tool, {"-p", "--output-format", "text", "--tools", project ? "Read,Glob,Grep" : "", "--strict-mcp-config",
                               "--no-session-persistence", "--setting-sources", "user", "--system-prompt", system});
        m_process.write(prompt.toUtf8());
        m_process.closeWriteChannel();
    }
}

void Assistant::finished(int code, QProcess::ExitStatus status) {
    const QString reply = QString::fromUtf8(m_process.readAllStandardOutput()).trimmed();
    const QString errors = QString::fromUtf8(m_process.readAllStandardError()).trimmed();
    if (m_stopped) {
        append("error", tr("Stopped."));
        return;
    }
    if (status != QProcess::NormalExit || code != 0 || reply.isEmpty()) {
        QString detail = errors.isEmpty() ? reply : errors;
        if (detail.size() > 600) detail = detail.left(600) + "…";
        append("error", tr("The assistant did not answer (exit code %1).").arg(code) + (detail.isEmpty() ? "" : "\n\n" + detail));
        return;
    }
    QJsonArray ops;
    const QString shown = extractOps(reply, &ops);
    QString note;
    if (!ops.isEmpty()) {
        QStringList problems;
        const int applied = m_doc->applyOps(ops, &problems);
        note = applied > 0 ? tr("%n change(s) applied · Ctrl+Z undoes them", "", applied) : tr("No changes could be applied");
        if (!problems.isEmpty())
            note += "\n" + problems.join("\n");
    }
    append("assistant", shown.isEmpty() ? tr("Done.") : shown, note);
}
