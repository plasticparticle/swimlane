#pragma once

#include <QDateTime>
#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonObject>
#include <QObject>

#include "model.h"
#include <QTimer>
#include <QUrl>
#include <QVariantList>

// A project is a folder: the diagrams in it, and whatever else belongs to
// the work (notes, images, spreadsheets). Nothing is stored about it beyond
// the folder itself, so a project can be copied, synced, or put under
// version control like any other folder. The assistant reads from it.
class Project : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool open READ isOpen NOTIFY changed)
    Q_PROPERTY(QString path READ path NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QVariantList files READ files NOTIFY filesChanged)
    Q_PROPERTY(int fileCount READ fileCount NOTIFY filesChanged)
    Q_PROPERTY(QVariantList recent READ recent NOTIFY recentChanged)

public:
    // Tests pass remember = false, so they leave the user's settings alone.
    explicit Project(bool remember = true, QObject *parent = nullptr);

    bool isOpen() const { return !m_path.isEmpty(); }
    QString path() const { return m_path; }
    QString name() const;
    // One row per folder and file, folders before what they hold.
    QVariantList files() const { return m_files; }
    int fileCount() const { return m_count; }
    QVariantList recent() const;

    Q_INVOKABLE bool openFolder(const QString &path);
    Q_INVOKABLE bool openUrl(const QUrl &url);
    // A new project is a new, empty folder.
    Q_INVOKABLE bool create(const QString &path);
    Q_INVOKABLE QString defaultParent() const;
    Q_INVOKABLE void close();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void forget(const QString &path);
    Q_INVOKABLE QString lastProject() const;

    Q_INVOKABLE QString absolute(const QString &relative) const;
    Q_INVOKABLE bool contains(const QString &absolutePath) const;
    Q_INVOKABLE QString relative(const QString &absolutePath) const;
    Q_INVOKABLE bool isFolder(const QUrl &url) const;

    // Copies files into the project; a file of the same name is never
    // replaced, the copy gets a number instead. Returns how many arrived.
    Q_INVOKABLE int addFiles(const QStringList &paths);
    Q_INVOKABLE int addUrls(const QList<QUrl> &urls);
    // Creates an empty Markdown note and returns its path in the project.
    Q_INVOKABLE QString newNote(const QString &title);
    // A new diagram as a file of the project right away: kind is "bpmn",
    // "dmn", or "cmmn". Returns its full path, or nothing.
    Q_INVOKABLE QString newDiagram(const QString &title, const QString &kind);
    Q_INVOKABLE bool trash(const QString &relative);
    // Gives a file another name in its folder; the ending stays unless the
    // new name brings one. Its earlier versions move along. Returns the new
    // path within the project, or nothing when it could not be done.
    Q_INVOKABLE QString rename(const QString &relative, const QString &name);
    // Opens with whatever the desktop uses for that kind of file.
    Q_INVOKABLE bool openExternally(const QString &relative) const;
    Q_INVOKABLE bool showFolder() const;

    // The project's other diagrams that hold something matching the
    // query: {path, name, count, names}. `except` is the open diagram.
    Q_INVOKABLE QVariantList search(const QString &query, const QString &except) const;
    // Notes (Markdown and other plain writing) are kept in versions too,
    // each time one is seen to have changed. Newest first.
    Q_INVOKABLE QVariantList versions(const QString &relative) const;
    Q_INVOKABLE bool restoreVersion(const QString &relative, const QString &id);
    static bool isNote(const QString &path);

    Q_INVOKABLE static QString kindOf(const QString &path);

    // What the assistant is told about the project: the list of files, the
    // other diagrams, and the text of the notes, within a size limit.
    QString context(const QString &openFile, int budget) const;
    QJsonObject describe() const;

signals:
    void changed();
    void filesChanged();
    void recentChanged();
    void message(const QString &text);
    void renamed(const QString &from, const QString &to);

private:
    struct Entry {
        QString relative, kind;
        qint64 size = 0;
    };
    void scan(const QString &dir, int depth);
    void watch();
    QString diagramSummary(const Entry &entry) const;

    bool m_remember;
    QString m_path;
    QVariantList m_files;
    QVector<Entry> m_entries;
    QStringList m_dirs;
    int m_count = 0;
    bool m_cut = false;
    QFileSystemWatcher m_watcher;
    QTimer m_rescan;
    mutable QHash<QString, QPair<QDateTime, QString>> m_summaries;
    mutable QHash<QString, QPair<QDateTime, Diagram>> m_diagrams;
    QHash<QString, QDateTime> m_noteStamps;
    QStringList m_notes;
};
