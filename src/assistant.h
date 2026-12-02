#pragma once

#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QVariantList>

#include "document.h"
#include "project.h"

// The chat in the side panel. It talks to an AI through the command-line
// tool the user already has signed in (Claude Code or GitHub Copilot), hands
// it the open diagram and the project around it as context, and applies the
// changes it proposes as one undoable step.
class Assistant : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList messages READ messages NOTIFY messagesChanged)
    Q_PROPERTY(QVariantList providers READ providers NOTIFY providersChanged)
    Q_PROPERTY(QString provider READ provider WRITE setProvider NOTIFY providerChanged)
    Q_PROPERTY(bool available READ available NOTIFY providerChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    // While an answer is on its way: what the tool has done so far (files
    // read, searches, its thoughts where the tool hands them out) and the
    // answer as far as it is written.
    Q_PROPERTY(QStringList steps READ steps NOTIFY progressChanged)
    Q_PROPERTY(QString draft READ draft NOTIFY progressChanged)

public:
    explicit Assistant(Document *document, QObject *parent = nullptr);
    // With a project, the assistant also gets its notes and other diagrams,
    // and may read (never write) the files in its folder.
    void setProject(Project *project);
    // Applies the operations of a reply: those without a file to the open
    // diagram, the others to the project file they name. Returns what to
    // tell the user about it.
    QString applyReply(const QJsonArray &ops);
    ~Assistant() override;

    QVariantList messages() const { return m_messages; }
    QVariantList providers() const { return m_providers; }
    QString provider() const { return m_provider; }
    void setProvider(const QString &provider);
    bool available() const;
    bool busy() const { return m_process.state() != QProcess::NotRunning; }
    QStringList steps() const { return m_steps; }
    QString draft() const;
    // Takes what the tool printed, in whatever pieces it arrives.
    void feed(const QByteArray &output);

    Q_INVOKABLE void send(const QString &text);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void clear();
    Q_INVOKABLE void refreshProviders();

    static QString systemPrompt(bool withProject = false);
    QString buildPrompt(const QString &text) const;
    // Splits a reply into what to show and the operations it carries.
    static QString extractOps(const QString &reply, QJsonArray *ops);

signals:
    void messagesChanged();
    void providersChanged();
    void providerChanged();
    void busyChanged();
    void progressChanged();

private:
    void append(const QString &role, const QString &text, const QString &note = {}, const QStringList &steps = {});
    void finished(int code, QProcess::ExitStatus status);
    QString chatFile() const;
    void store() const;
    void restore();
    QString executable(const QString &provider) const;

    Document *m_doc;
    Project *m_project = nullptr;
    QVariantList m_messages, m_providers;
    QString m_provider;
    QProcess m_process;
    bool m_stopped = false;
    void event(const QJsonObject &event);
    void step(const QString &text);
    // The run in progress: whether its output is a stream of events, the
    // part of a line not yet complete, and what came of it so far.
    bool m_streaming = false, m_answered = false, m_failed = false;
    QByteArray m_pending;
    QStringList m_steps;
    QString m_draft, m_thought, m_answer;
};
