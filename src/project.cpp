#include "project.h"
#include "ops.h"

#include <QSaveFile>

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QStringDecoder>

#include "bpmnio.h"
#include "history.h"
#include "model.h"

namespace {

const int kMaxFiles = 2000;
const int kMaxDepth = 8;
// A single note may take this much of the assistant's context; longer ones
// are cut and the assistant is told to read the rest itself.
const int kMaxNote = 24000;

// Folders that hold tooling rather than the project's own material.
bool skipped(const QString &name) {
    static const QStringList tooling{"node_modules", "__pycache__", "target", "dist", "build"};
    return name.startsWith('.') || tooling.contains(name);
}

QString sizeText(qint64 bytes) {
    if (bytes < 1024) return QString::number(bytes) + " B";
    if (bytes < 1024 * 1024) return QString::number(qRound(bytes / 1024.0)) + " kB";
    return QString::number(bytes / 1024.0 / 1024.0, 'f', 1) + " MB";
}

// Reads a file as text; empty when it is not text after all.
QString readText(const QString &path, int limit, bool *cut) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray data = file.read(limit * 4 + 4);
    if (data.contains('\0'))
        return {};
    QStringDecoder decoder(QStringDecoder::Utf8);
    QString text = decoder(data);
    if (cut) *cut = text.size() > limit || !file.atEnd();
    return text.left(limit);
}

}

Project::Project(bool remember, QObject *parent) : QObject(parent), m_remember(remember) {
    // Saving a file fires several notifications; wait until they settle.
    m_rescan.setSingleShot(true);
    m_rescan.setInterval(250);
    connect(&m_rescan, &QTimer::timeout, this, &Project::refresh);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_rescan.start(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_rescan.start(); });
}

QString Project::name() const { return m_path.isEmpty() ? QString() : QFileInfo(m_path).fileName(); }

QVariantList Project::recent() const {
    QVariantList out;
    if (!m_remember)
        return out;
    for (const QString &path : QSettings().value("project/recent").toStringList())
        if (QFileInfo(path).isDir())
            out << QVariantMap{{"path", path}, {"name", QFileInfo(path).fileName()},
                               {"folder", QFileInfo(path).absolutePath().replace(QDir::homePath(), "~")}};
    return out;
}

QString Project::lastProject() const {
    const QString last = m_remember ? QSettings().value("project/last").toString() : QString();
    return QFileInfo(last).isDir() ? last : QString();
}

bool Project::openFolder(const QString &path) {
    const QFileInfo info(path);
    if (!info.isDir()) {
        emit message(tr("%1 is not a folder.").arg(path));
        return false;
    }
    m_path = info.absoluteFilePath();
    History::setProject(m_path);
    m_summaries.clear();
    m_diagrams.clear();
    m_noteStamps.clear();
    if (m_remember) {
        QSettings settings;
        QStringList recent = settings.value("project/recent").toStringList();
        recent.removeAll(m_path);
        recent.prepend(m_path);
        settings.setValue("project/recent", recent.mid(0, 8));
        settings.setValue("project/last", m_path);
        emit recentChanged();
    }
    emit changed();
    refresh();
    return true;
}

bool Project::create(const QString &path) {
    if (QFileInfo::exists(path) && !QFileInfo(path).isDir()) {
        emit message(tr("%1 is not a folder.").arg(path));
        return false;
    }
    if (!QDir().mkpath(path)) {
        emit message(tr("Could not create the folder %1.").arg(path));
        return false;
    }
    return openFolder(path);
}

QString Project::defaultParent() const {
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return documents.isEmpty() ? QDir::homePath() : documents;
}

bool Project::openUrl(const QUrl &url) { return openFolder(url.isLocalFile() ? url.toLocalFile() : url.toString()); }

bool Project::isFolder(const QUrl &url) const { return url.isLocalFile() && QFileInfo(url.toLocalFile()).isDir(); }

void Project::close() {
    if (m_path.isEmpty())
        return;
    m_path.clear();
    History::setProject({});
    if (m_remember)
        QSettings().remove("project/last");
    emit changed();
    refresh();
}

void Project::forget(const QString &path) {
    if (!m_remember)
        return;
    QSettings settings;
    QStringList recent = settings.value("project/recent").toStringList();
    recent.removeAll(path);
    settings.setValue("project/recent", recent);
    emit recentChanged();
}

QString Project::kindOf(const QString &path) {
    static const QStringList diagrams{"bpmn", "bpmn2", "swim", "dmn", "cmmn"};
    static const QStringList images{"png", "jpg", "jpeg", "gif", "webp", "svg", "bmp", "tif", "tiff"};
    static const QStringList texts{"md", "markdown", "txt", "text", "csv", "tsv", "json", "yaml", "yml", "html", "htm",
                                   "rst", "org", "adoc", "log", "ini", "toml", "tex"};
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (diagrams.contains(suffix)) return "diagram";
    if (images.contains(suffix)) return "image";
    if (texts.contains(suffix)) return "text";
    if (suffix == "xml") {
        // BPMN is often saved as plain .xml; the root element tells.
        QFile file(path);
        if (file.open(QIODevice::ReadOnly) && file.read(4000).contains("definitions"))
            return "diagram";
        return "text";
    }
    return "other";
}

void Project::scan(const QString &dir, int depth) {
    m_dirs << dir;
    const QDir folder(dir);
    const QDir root(m_path);
    const auto entries = folder.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
    // Files first, so a folder's own files stand directly under its name.
    for (const QFileInfo &info : entries) {
        if (info.isDir() || skipped(info.fileName()))
            continue;
        if (m_count >= kMaxFiles) {
            m_cut = true;
            return;
        }
        const QString relative = root.relativeFilePath(info.absoluteFilePath());
        const QString kind = kindOf(info.absoluteFilePath());
        m_entries.append({relative, kind, info.size()});
        // A note that changed since it was last seen gets a version copy.
        // Other files too, with fewer copies, as they tend to be larger.
        const bool note = isNote(info.absoluteFilePath());
        if (kind != "diagram" && info.size() > 0 && info.size() <= (note ? 512 * 1024 : 8 * 1024 * 1024)) {
            m_notes << info.absoluteFilePath();
            if (m_noteStamps.value(relative) != info.lastModified()) {
                m_noteStamps[relative] = info.lastModified();
                History::keep(info.absoluteFilePath(), note ? 60 : 10);
            }
        }
        m_files << QVariantMap{{"path", relative}, {"name", info.fileName()}, {"kind", kind}, {"depth", depth},
                               {"size", sizeText(info.size())}, {"folder", false}};
        ++m_count;
    }
    for (const QFileInfo &info : entries) {
        if (!info.isDir() || info.isSymLink() || skipped(info.fileName()) || depth >= kMaxDepth)
            continue;
        m_files << QVariantMap{{"path", root.relativeFilePath(info.absoluteFilePath())}, {"name", info.fileName()},
                               {"kind", "folder"}, {"depth", depth}, {"size", ""}, {"folder", true}};
        scan(info.absoluteFilePath(), depth + 1);
    }
}

void Project::refresh() {
    m_files.clear();
    m_entries.clear();
    m_dirs.clear();
    m_notes.clear();
    m_count = 0;
    m_cut = false;
    if (!m_path.isEmpty())
        scan(m_path, 0);
    watch();
    emit filesChanged();
}

void Project::watch() {
    if (!m_watcher.directories().isEmpty())
        m_watcher.removePaths(m_watcher.directories());
    if (!m_watcher.files().isEmpty())
        m_watcher.removePaths(m_watcher.files());
    if (!m_dirs.isEmpty())
        m_watcher.addPaths(m_dirs.mid(0, 400));
    // An editor that writes into the file leaves the folder untouched, so
    // the notes are watched one by one as well.
    if (!m_notes.isEmpty())
        m_watcher.addPaths(m_notes.mid(0, 300));
}

QString Project::absolute(const QString &relative) const {
    return m_path.isEmpty() ? QString() : QDir(m_path).absoluteFilePath(relative);
}

bool Project::contains(const QString &absolutePath) const {
    return !m_path.isEmpty() && !absolutePath.isEmpty() && QFileInfo(absolutePath).absoluteFilePath().startsWith(m_path + "/");
}

QString Project::relative(const QString &absolutePath) const {
    return contains(absolutePath) ? QDir(m_path).relativeFilePath(QFileInfo(absolutePath).absoluteFilePath()) : QString();
}

int Project::addFiles(const QStringList &paths) {
    if (m_path.isEmpty())
        return 0;
    int added = 0;
    for (const QString &path : paths) {
        const QFileInfo source(path);
        if (!source.isFile() || source.absolutePath() == m_path)
            continue;
        QString target = m_path + "/" + source.fileName();
        for (int i = 2; QFileInfo::exists(target); ++i)
            target = m_path + "/" + source.completeBaseName() + " " + QString::number(i)
                     + (source.suffix().isEmpty() ? "" : "." + source.suffix());
        if (QFile::copy(source.absoluteFilePath(), target))
            ++added;
        else
            emit message(tr("Could not copy %1 into the project.").arg(source.fileName()));
    }
    if (added > 0) {
        refresh();
        emit message(tr("%n file(s) added to the project", "", added));
    }
    return added;
}

int Project::addUrls(const QList<QUrl> &urls) {
    QStringList paths;
    for (const QUrl &url : urls)
        if (url.isLocalFile())
            paths << url.toLocalFile();
    return addFiles(paths);
}

QString Project::newNote(const QString &title) {
    QString base = title.trimmed();
    base.replace('/', '-');
    if (m_path.isEmpty() || base.isEmpty())
        return {};
    if (base.endsWith(".md", Qt::CaseInsensitive))
        base.chop(3);
    QString name = base + ".md";
    for (int i = 2; QFileInfo::exists(m_path + "/" + name); ++i)
        name = base + " " + QString::number(i) + ".md";
    QFile file(m_path + "/" + name);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        emit message(tr("Could not create %1: %2").arg(name, file.errorString()));
        return {};
    }
    file.write(("# " + base + "\n\n").toUtf8());
    file.close();
    refresh();
    return name;
}

QString Project::newDiagram(const QString &title, const QString &kind) {
    QString base = title.trimmed();
    base.replace('/', '-');
    const QString suffix = kind == "dmn" || kind == "cmmn" ? kind : QString("bpmn");
    if (base.endsWith("." + suffix, Qt::CaseInsensitive))
        base.chop(suffix.size() + 1);
    if (m_path.isEmpty() || base.isEmpty() || base.startsWith('.'))
        return {};
    QString name = base + "." + suffix;
    for (int i = 2; QFileInfo::exists(m_path + "/" + name); ++i)
        name = base + " " + QString::number(i) + "." + suffix;
    // A decision or case file needs its first shape to be one: an empty
    // file says nothing about which notation it is.
    Diagram diagram;
    diagram.name = QFileInfo(name).completeBaseName();
    QJsonArray first;
    if (suffix == "dmn")
        first << QJsonObject{{"op", "add"}, {"id", "Decision_1"}, {"type", "dmn:decision"}, {"name", base}};
    else if (suffix == "cmmn")
        first << QJsonObject{{"op", "add"}, {"id", "Case_1"}, {"type", "cmmn:casePlan"}, {"name", base}};
    if (!first.isEmpty())
        Ops::apply(diagram, first);
    QVariantList shared;
    if (Palette::read(m_path, &shared))
        diagram.setColors(shared);
    QString error;
    const QString path = m_path + "/" + name;
    if (!Files::save(path, diagram, &error)) {
        emit message(tr("Could not create %1: %2").arg(name, error));
        return {};
    }
    refresh();
    return path;
}

bool Project::trash(const QString &relative) {
    const QString path = absolute(relative);
    if (!contains(path) || !QFile::moveToTrash(path)) {
        emit message(tr("Could not move %1 to the trash.").arg(relative));
        return false;
    }
    refresh();
    emit message(tr("Moved %1 to the trash").arg(relative));
    return true;
}

QString Project::rename(const QString &relative, const QString &name) {
    const QString from = absolute(relative);
    const QFileInfo old(from);
    QString wanted = name.trimmed();
    if (!contains(from) || !old.isFile() || wanted.isEmpty())
        return {};
    if (wanted.contains('/') || wanted.startsWith('.')) {
        emit message(tr("A file name cannot contain a slash or start with a dot."));
        return {};
    }
    // "claims" for claim.bpmn means claims.bpmn: a diagram that loses its
    // ending would no longer be read as one.
    if (QFileInfo(wanted).suffix().isEmpty() && !old.suffix().isEmpty())
        wanted += "." + old.suffix();
    const QString to = old.absolutePath() + "/" + wanted;
    if (to == from)
        return relative;
    // Another spelling of the same name is the same file on some disks.
    if (QFileInfo::exists(to) && QFileInfo(to) != old) {
        emit message(tr("There is already a file called %1.").arg(wanted));
        return {};
    }
    const QString versionsFrom = History::folderFor(from);
    if (!QFile::rename(from, to)) {
        emit message(tr("Could not rename %1.").arg(old.fileName()));
        return {};
    }
    const QString versionsTo = History::folderFor(to);
    if (QFileInfo::exists(versionsFrom) && !QFileInfo::exists(versionsTo)) {
        QDir().mkpath(QFileInfo(versionsTo).absolutePath());
        QDir().rename(versionsFrom, versionsTo);
    }
    emit renamed(from, to);
    refresh();
    emit message(tr("%1 is now called %2").arg(old.fileName(), wanted));
    return this->relative(to);
}

bool Project::openExternally(const QString &relative) const {
    const QString path = absolute(relative);
    return contains(path) && QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

bool Project::showFolder() const { return isOpen() && QDesktopServices::openUrl(QUrl::fromLocalFile(m_path)); }

bool Project::isNote(const QString &path) {
    static const QStringList suffixes{"md", "markdown", "txt", "rst", "org", "adoc", "csv"};
    return suffixes.contains(QFileInfo(path).suffix().toLower());
}

QVariantList Project::versions(const QString &relative) const {
    return m_path.isEmpty() ? QVariantList() : History::versions(absolute(relative));
}

bool Project::restoreVersion(const QString &relative, const QString &id) {
    const QString target = absolute(relative);
    QFile copy(id);
    if (m_path.isEmpty() || kindOf(target) == "diagram" || !copy.open(QIODevice::ReadOnly))
        return false;
    const QByteArray earlier = copy.readAll();
    // What is there now stays available as a version of its own.
    History::keep(target, isNote(target) ? 60 : 10);
    QSaveFile out(target);
    if (!out.open(QIODevice::WriteOnly) || out.write(earlier) != earlier.size() || !out.commit()) {
        emit message(tr("Could not write %1.").arg(relative));
        return false;
    }
    emit message(tr("%1 is back as it was then. What it held just now is kept as a version too.").arg(QFileInfo(target).fileName()));
    refresh();
    return true;
}

QVariantList Project::search(const QString &query, const QString &except) const {
    QVariantList found;
    if (m_path.isEmpty() || query.trimmed().isEmpty())
        return found;
    for (const Entry &entry : m_entries) {
        if (entry.kind != "diagram" || entry.size > 8 * 1024 * 1024)
            continue;
        const QString path = absolute(entry.relative);
        if (path == except)
            continue;
        const QDateTime stamp = QFileInfo(path).lastModified();
        auto cached = m_diagrams.find(entry.relative);
        if (cached == m_diagrams.end() || cached->first != stamp) {
            Diagram d;
            QFile file(path);
            if (file.open(QIODevice::ReadOnly)) {
                // Only names and notes are wanted, so nothing is arranged.
                const QByteArray data = file.readAll();
                Files::read(data, d, nullptr);
            }
            QVariantList shared;
            if (Palette::read(m_path, &shared)) d.setColors(shared);
            cached = m_diagrams.insert(entry.relative, {stamp, d});
        }
        const Diagram &d = cached->second;
        const QStringList hits = d.find(query);
        if (hits.isEmpty())
            continue;
        QStringList names;
        for (const QString &id : hits) {
            const Node *n = d.node(id);
            const Edge *e = n ? nullptr : d.edge(id);
            const QString name = (n ? n->name : e ? e->name : QString()).simplified();
            if (!name.isEmpty() && names.size() < 3) names << name;
        }
        found << QVariantMap{{"path", path}, {"name", entry.relative}, {"count", hits.size()}, {"names", names.join(" · ")}};
    }
    return found;
}

QString Project::diagramSummary(const Entry &entry) const {
    const QString path = absolute(entry.relative);
    const QDateTime stamp = QFileInfo(path).lastModified();
    const auto cached = m_summaries.constFind(entry.relative);
    if (cached != m_summaries.constEnd() && cached->first == stamp)
        return cached->second;
    QString summary;
    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) {
        const QByteArray data = file.readAll();
        Diagram d;
        bool ok = false;
        // Only the structure is wanted here, so the diagram is read without
        // arranging or routing it.
        ok = Files::read(data, d, nullptr);
        if (ok)
            summary = QString::fromUtf8(QJsonDocument(d.describe()).toJson(QJsonDocument::Compact));
    }
    m_summaries.insert(entry.relative, {stamp, summary});
    return summary;
}

QString Project::context(const QString &openFile, int budget) const {
    if (m_path.isEmpty())
        return {};
    const QString current = relative(openFile);
    QString out = "The diagram belongs to the project \"" + name() + "\", a folder of material the user collected. "
                  "Its files (paths relative to the project folder):\n";
    for (const Entry &e : m_entries)
        out += "- " + e.relative + " (" + e.kind + ", " + sizeText(e.size) + (e.relative == current ? ", the open diagram" : "") + ")\n";
    if (m_cut)
        out += "- … and more files, not listed\n";
    if (m_entries.isEmpty())
        out += "(no files yet)\n";

    // Notes come first: they are what the user wrote down for this purpose.
    QStringList leftOut;
    for (const Entry &e : m_entries) {
        if (e.kind != "text")
            continue;
        bool cut = false;
        const QString text = readText(absolute(e.relative), kMaxNote, &cut);
        if (text.trimmed().isEmpty())
            continue;
        const QString block = "\n=== " + e.relative + " ===\n" + text.trimmed() + (cut ? "\n[… cut here; the file continues]" : "") + "\n";
        if (out.toUtf8().size() + block.toUtf8().size() > budget) {
            leftOut << e.relative;
            continue;
        }
        out += block;
    }
    for (const Entry &e : m_entries) {
        if (e.kind != "diagram" || e.relative == current)
            continue;
        const QString summary = diagramSummary(e);
        if (summary.isEmpty())
            continue;
        const QString block = "\n=== " + e.relative + " (diagram, as JSON) ===\n" + summary + "\n";
        if (out.toUtf8().size() + block.toUtf8().size() > budget) {
            leftOut << e.relative;
            continue;
        }
        out += block;
    }
    if (!leftOut.isEmpty())
        out += "\nNot included here for size: " + leftOut.join(", ") + ".\n";
    return out;
}

QJsonObject Project::describe() const {
    QJsonArray files;
    for (const Entry &e : m_entries)
        files.append(QJsonObject{{"path", e.relative}, {"kind", e.kind}, {"size", e.size}});
    return QJsonObject{{"ok", true}, {"name", name()}, {"path", m_path}, {"files", files}};
}
