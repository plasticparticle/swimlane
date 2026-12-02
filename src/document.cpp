#include "document.h"

#include "docs.h"
#include "history.h"
#include "otherio.h"

#include <QLineF>
#include <QTimer>
#include <QFile>
#include <QLocale>
#include <QDateTime>
#include <QJsonObject>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <cmath>

#include "layout.h"
#include "ops.h"
#include "renderer.h"
#include "router.h"

namespace {

bool openContainer(const Node &n) {
    if (n.hidden())
        return false;
    if (n.type == "bpmn:participant" || n.type == "bpmn:lane" || Types::isFrame(n.type))
        return true;
    return Types::isSubProcess(n.type) && !n.props.value("collapsed").toBool() && n.rect.width() > 180;
}

QString idPrefix(const QString &type) {
    if (Types::isEdge(type)) return "Flow";
    if (Types::isEvent(type)) return "Event";
    if (Types::isGateway(type)) return "Gateway";
    if (Types::isActivity(type)) return "Activity";
    QString name = type.section(':', 1);
    name[0] = name[0].toUpper();
    return name;
}

}

Document::Document(QObject *parent) : QObject(parent) {
    connect(this, &Document::changed, this, &Document::selectedChanged);
    connect(this, &Document::selectionChanged, this, &Document::selectedChanged);
    connect(this, &Document::changed, this, &Document::tabsChanged);
    m_tabs << Tab{m_nextTab++};
    // Another window may change the project's palette; this one follows.
    auto *watch = new QTimer(this);
    watch->setInterval(2000);
    connect(watch, &QTimer::timeout, this, &Document::followPalette);
    watch->start();
    auto *recovery = new QTimer(this);
    recovery->setInterval(10000);
    connect(recovery, &QTimer::timeout, this, &Document::keepRecovery);
    recovery->start();
}

namespace {
QString recoveryFolder() { return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/recovery"; }
QString recoveryFile(int tabId) {
    return recoveryFolder() + QString("/%1-%2.swim").arg(QCoreApplication::applicationPid()).arg(tabId);
}
}

Document::~Document() {
    // Leaving in an orderly way: whatever was unsaved was let go on purpose.
    for (const Tab &tab : m_tabs)
        QFile::remove(recoveryFile(tab.id));
}

void Document::keepRecovery() {
    for (int i = 0; i < m_tabs.size(); ++i) {
        const bool front = i == m_current;
        const Diagram &diagram = front ? m_diagram : m_tabs[i].diagram;
        const QString file = recoveryFile(m_tabs[i].id);
        if (!(front ? m_dirty : m_tabs[i].dirty)) {
            QFile::remove(file);
            continue;
        }
        // The diagram in front changes; the parked ones were written when
        // they were parked and are the same still.
        if (!front && QFile::exists(file))
            continue;
        QJsonObject json = diagram.toJson();
        const QString path = front ? m_path : m_tabs[i].path;
        json["recovery"] = QJsonObject{{"path", path}, {"title", titleOf(diagram, path)},
                                       {"when", QDateTime::currentDateTime().toString(Qt::ISODate)}};
        QDir().mkpath(recoveryFolder());
        QSaveFile out(file);
        if (out.open(QIODevice::WriteOnly)) {
            out.write(QJsonDocument(json).toJson(QJsonDocument::Compact));
            out.commit();
        }
    }
}

QVariantList Document::recoverable() const {
    QVariantList found;
    const QDir folder(recoveryFolder());
    for (const QFileInfo &info : folder.entryInfoList({"*.swim"}, QDir::Files, QDir::Time)) {
        // A file of a Swimlane that is still running is not ours to offer.
        const QString pid = info.baseName().section('-', 0, 0);
        if (pid == QString::number(QCoreApplication::applicationPid()) || QFileInfo::exists("/proc/" + pid))
            continue;
        QFile file(info.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject meta = QJsonDocument::fromJson(file.readAll()).object().value("recovery").toObject();
        found << QVariantMap{{"id", info.absoluteFilePath()}, {"title", meta.value("title").toString()},
                             {"path", meta.value("path").toString()},
                             {"when", QLocale().toString(info.lastModified(), QLocale::ShortFormat)}};
    }
    return found;
}

bool Document::recover(const QString &id) {
    QFile file(id);
    if (!id.startsWith(recoveryFolder() + "/") || !file.open(QIODevice::ReadOnly))
        return false;
    const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
    if (json.value("format") != "swimlane")
        return false;
    if (!(m_diagram.nodes.isEmpty() && m_path.isEmpty() && !m_dirty)) {
        emit aboutToSwitch(m_tabs[m_current].id);
        park();
        m_tabs.insert(m_current + 1, Tab{m_nextTab++});
        m_current += 1;
    }
    m_diagram = Diagram::fromJson(json);
    m_path = json.value("recovery").toObject().value("path").toString();
    m_undo.clear();
    m_redo.clear();
    m_selection.clear();
    // Still unsaved: the file on disk, if any, is older than this.
    m_dirty = true;
    ++m_revision;
    file.close();
    QFile::remove(id);
    emit changed();
    emit selectionChanged();
    emit loaded();
    emit versionsChanged();
    return true;
}

void Document::discardRecovery(const QString &id) {
    if (id.startsWith(recoveryFolder() + "/"))
        QFile::remove(id);
}

void Document::followPalette() {
    QVariantList shared;
    if (!Palette::read(Palette::home(m_path), &shared) || shared == m_diagram.meta.value("colors").toList())
        return;
    m_diagram.setColors(shared);
    // Stepping back must not bring the old palette with it.
    for (auto &earlier : m_undo) earlier.setColors(shared);
    for (auto &later : m_redo) later.setColors(shared);
    ++m_revision;
    emit changed();
}

QString Document::titleOf(const Diagram &diagram, const QString &path) {
    // A saved diagram goes by its file's name, which is what the project
    // lists and what renaming the file changes.
    if (!path.isEmpty())
        return QFileInfo(path).completeBaseName();
    return diagram.name.isEmpty() ? tr("Untitled") : diagram.name;
}

void Document::fileRenamed(const QString &from, const QString &to) {
    // The name inside the diagram follows too when it was the file's.
    auto follow = [&](QString &path, Diagram &diagram) {
        if (path != from) return false;
        if (diagram.name == QFileInfo(from).completeBaseName())
            diagram.name = QFileInfo(to).completeBaseName();
        path = to;
        return true;
    };
    bool any = follow(m_path, m_diagram);
    for (auto &tab : m_tabs) any = follow(tab.path, tab.diagram) || any;
    if (!any) return;
    emit changed();
    emit tabsChanged();
    emit versionsChanged();
}

QString Document::title() const { return titleOf(m_diagram, m_path); }

// The diagram in front lives in the members; the others wait in m_tabs.
void Document::park() {
    Tab &tab = m_tabs[m_current];
    tab.diagram = m_diagram;
    tab.path = m_path;
    tab.dirty = m_dirty;
    tab.undo = m_undo;
    tab.redo = m_redo;
    tab.selection = m_selection;
}

void Document::unpark(int index) {
    m_current = index;
    const Tab &tab = m_tabs[index];
    m_diagram = tab.diagram;
    m_path = tab.path;
    m_dirty = tab.dirty;
    m_undo = tab.undo;
    m_redo = tab.redo;
    m_selection = tab.selection;
    ++m_revision;
}

QVariantList Document::tabs() const {
    QVariantList list;
    for (int i = 0; i < m_tabs.size(); ++i) {
        const bool front = i == m_current;
        const Tab &tab = m_tabs[i];
        list << QVariantMap{{"id", tab.id}, {"title", front ? title() : titleOf(tab.diagram, tab.path)},
                            {"path", front ? m_path : tab.path}, {"dirty", front ? m_dirty : tab.dirty}, {"current", front}};
    }
    return list;
}

bool Document::anyDirty() const { return firstDirtyTab() >= 0; }

int Document::firstDirtyTab() const {
    if (m_dirty)
        return m_current;
    for (int i = 0; i < m_tabs.size(); ++i)
        if (i != m_current && m_tabs[i].dirty)
            return i;
    return -1;
}

void Document::forgetChanges() {
    if (!m_dirty)
        return;
    m_dirty = false;
    emit changed();
}

void Document::switchTab(int index) {
    if (index < 0 || index >= m_tabs.size() || index == m_current)
        return;
    emit aboutToSwitch(m_tabs[m_current].id);
    park();
    unpark(index);
    followPalette();
    emit changed();
    emit selectionChanged();
    emit versionsChanged();
    emit switched(m_tabs[m_current].id);
}

void Document::newTab() {
    // An untouched empty diagram is as good as a new one.
    if (m_diagram.nodes.isEmpty() && m_path.isEmpty() && !m_dirty)
        return;
    emit aboutToSwitch(m_tabs[m_current].id);
    park();
    m_tabs.insert(m_current + 1, Tab{m_nextTab++});
    m_current += 1;
    newDiagram();
}

bool Document::openInTab(const QString &path) {
    const QString absolute = QFileInfo(path).absoluteFilePath();
    for (int i = 0; i < m_tabs.size(); ++i)
        if ((i == m_current ? m_path : m_tabs[i].path) == absolute) {
            switchTab(i);
            return true;
        }
    if (m_diagram.nodes.isEmpty() && m_path.isEmpty() && !m_dirty)
        return open(path);
    Diagram probe;
    QString error;
    if (!Files::load(path, probe, &error)) {
        say(error);
        return false;
    }
    emit aboutToSwitch(m_tabs[m_current].id);
    park();
    m_tabs.insert(m_current + 1, Tab{m_nextTab++});
    m_current += 1;
    return open(path);
}

void Document::closeTab(int index) {
    if (index < 0 || index >= m_tabs.size())
        return;
    const int closedId = m_tabs[index].id;
    QFile::remove(recoveryFile(closedId));
    if (m_tabs.size() == 1) {
        newDiagram();
        return;
    }
    if (index == m_current) {
        m_tabs.removeAt(index);
        unpark(std::min(index, int(m_tabs.size()) - 1));
        emit tabClosed(closedId);
        emit changed();
        emit selectionChanged();
        emit versionsChanged();
        emit switched(m_tabs[m_current].id);
    } else {
        m_tabs.removeAt(index);
        if (index < m_current) --m_current;
        emit tabClosed(closedId);
        emit tabsChanged();
    }
}

void Document::say(const QString &message) {
    m_message = message;
    emit messageChanged();
}

void Document::push() {
    m_undo << m_diagram;
    // The snapshot takes its own copy right away. Callers often hold a
    // pointer to an element from before this call and write through it
    // afterwards; with the lists still shared, that would change the
    // snapshot too and undo would restore nothing.
    m_undo.last().nodes.detach();
    m_undo.last().edges.detach();
    if (m_undo.size() > 200)
        m_undo.removeFirst();
    m_redo.clear();
}

void Document::touch() {
    m_dirty = true;
    ++m_revision;
    sharePalette();
    emit changed();
}

// A change to the palette goes to the project right away, so the project's
// other diagrams have it the next time they are opened.
void Document::sharePalette() {
    const QString home = Palette::home(m_path);
    if (home.isEmpty() || !m_diagram.meta.contains("colors"))
        return;
    QVariantList shared;
    if (!Palette::read(home, &shared) || shared != m_diagram.colors())
        Palette::write(home, m_diagram.colors());
}

void Document::projectChanged() {
    // A project was opened around the diagram: its palette takes over, or,
    // if it has none yet, this diagram's becomes the project's.
    QVariantList shared;
    if (Palette::read(Palette::home(m_path), &shared)) {
        if (shared != m_diagram.meta.value("colors").toList() || !m_diagram.meta.contains("colors")) {
            m_diagram.setColors(shared);
            ++m_revision;
            emit changed();
        }
    } else {
        sharePalette();
    }
    emit versionsChanged();
}

void Document::restore(const Diagram &diagram) {
    m_diagram = diagram;
    QStringList kept;
    for (const QString &id : m_selection)
        if (m_diagram.contains(id))
            kept << id;
    m_selection = kept;
    touch();
    emit selectionChanged();
}

void Document::undo() {
    if (m_undo.isEmpty())
        return;
    m_redo << m_diagram;
    restore(m_undo.takeLast());
}

void Document::redo() {
    if (m_redo.isEmpty())
        return;
    m_undo << m_diagram;
    restore(m_redo.takeLast());
}

bool Document::open(const QString &path) {
    Diagram loaded_;
    QString error;
    if (!Files::load(path, loaded_, &error)) {
        say(error);
        return false;
    }
    const int redrawn = loaded_.meta.take("redrawn").toInt();
    m_diagram = loaded_;
    m_path = QFileInfo(path).absoluteFilePath();
    m_undo.clear();
    m_redo.clear();
    m_selection.clear();
    m_dirty = false;
    ++m_revision;
    sharePalette();
    emit changed();
    emit selectionChanged();
    emit loaded();
    emit versionsChanged();
    if (redrawn > 0)
        say(tr("%n flow(s) ran at a slant or under shapes and were drawn afresh. The file changes only when you save.", "", redrawn));
    return true;
}

bool Document::openUrl(const QUrl &url) {
    return openInTab(url.isLocalFile() ? url.toLocalFile() : url.toString());
}

void Document::newDiagram() {
    m_diagram = Diagram();
    m_path.clear();
    QVariantList shared;
    if (Palette::read(Palette::home(QString()), &shared))
        m_diagram.setColors(shared);
    m_undo.clear();
    m_redo.clear();
    m_selection.clear();
    m_dirty = false;
    ++m_revision;
    emit changed();
    emit selectionChanged();
    emit loaded();
    emit versionsChanged();
}

bool Document::save() {
    return !m_path.isEmpty() && saveAs(m_path);
}

bool Document::saveAs(const QString &path) {
    QString target = path;
    if (QFileInfo(target).suffix().isEmpty())
        target += "." + saveSuffix();
    QString error;
    // What is on disk before the first save here is a version too, so the
    // file as it arrived can always be brought back.
    if (QFileInfo::exists(target))
        History::keep(target);
    if (!Files::save(target, m_diagram, &error)) {
        say(error);
        return false;
    }
    History::keep(target);
    m_path = QFileInfo(target).absoluteFilePath();
    m_dirty = false;
    emit changed();
    emit versionsChanged();
    say(tr("Saved %1").arg(QFileInfo(target).fileName()));
    return true;
}

QVariantList Document::versions() const {
    return m_path.isEmpty() ? QVariantList() : History::versions(m_path);
}

bool Document::restoreVersion(const QString &id) {
    Diagram earlier;
    QString error;
    if (!Files::load(id, earlier, &error)) {
        say(error);
        return false;
    }
    earlier.meta.remove("redrawn");
    // An old version brings back the diagram, not an old palette.
    if (m_diagram.meta.contains("colors")) earlier.setColors(m_diagram.colors());
    push();
    m_diagram = earlier;
    m_selection.clear();
    touch();
    emit selectionChanged();
    emit loaded();
    say(tr("Earlier version restored. Ctrl+Z brings back what you had; the file changes when you save."));
    return true;
}

bool Document::exportTo(const QString &path, bool dark) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == "html" || suffix == "htm" || suffix == "md") {
        QString problem;
        if (!Docs::write(m_diagram, path, &problem)) {
            say(problem);
            return false;
        }
        say(tr("Exported %1").arg(QFileInfo(path).fileName()));
        return true;
    }
    return exportPicture(path, dark);
}

bool Document::exportPicture(const QString &path, bool dark) {
    QString error;
    if (!Render::exportFile(m_diagram, path, dark, QColor("#FFD60A"), &error)) {
        say(error);
        return false;
    }
    say(tr("Exported %1").arg(QFileInfo(path).fileName()));
    return true;
}

QString Document::saveSuffix() const {
    if (!m_diagram.hasNonBpmn())
        return "bpmn";
    // A diagram drawn in one notation only goes into that notation's file.
    for (const QString &family : {QString("dmn"), QString("cmmn")}) {
        bool pure = !m_diagram.nodes.isEmpty();
        for (const auto &n : m_diagram.nodes) pure &= n.type.startsWith(family + ":");
        for (const auto &e : m_diagram.edges) pure &= e.type.startsWith(family + ":");
        if (family == "cmmn") {
            bool hasCase = false;
            for (const auto &n : m_diagram.nodes) hasCase |= n.type == "cmmn:casePlan";
            pure &= hasCase;
        }
        if (pure) return family;
    }
    return "swim";
}

bool Document::canSaveInPlace() const {
    const QString have = QFileInfo(m_path).suffix().toLower(), want = saveSuffix();
    if (m_path.isEmpty())
        return false;
    return have == "swim" || have == want || (want == "bpmn" && (have == "bpmn2" || have == "xml"));
}

QString Document::notation() const {
    QHash<QString, int> count;
    for (const auto &n : m_diagram.nodes) ++count[n.type.section(':', 0, 0)];
    QString best = "bpmn";
    for (auto it = count.begin(); it != count.end(); ++it)
        if (it.value() > count.value(best)) best = it.key();
    return best;
}

QString Document::suggestedName(const QString &suffix) const {
    QString base = m_path.isEmpty() ? title() : QFileInfo(m_path).completeBaseName();
    base.replace('/', '-');
    return base + "." + suffix;
}

QString Document::folder() const {
    return m_path.isEmpty() ? QDir::homePath() : QFileInfo(m_path).absolutePath();
}

void Document::setSelection(const QStringList &ids) {
    if (ids == m_selection)
        return;
    m_selection = ids;
    emit selectionChanged();
}

void Document::selectAll() {
    QStringList ids;
    for (const auto &n : m_diagram.nodes)
        if (!n.hidden())
            ids << n.id;
    setSelection(ids);
}

QString Document::nameOf(const QString &id) const {
    if (const Node *n = m_diagram.node(id)) return n->name;
    if (const Edge *e = m_diagram.edge(id)) return e->name;
    return {};
}

QVariantMap Document::selected() const {
    QVariantMap info{{"count", m_selection.size()}, {"kind", ""}};
    if (m_selection.size() != 1)
        return info;
    const QString id = m_selection.first();
    if (const Node *n = m_diagram.node(id)) {
        info["kind"] = "node";
        info["id"] = n->id;
        const bool sticker = Types::isSticker(n->type, n->props);
        info["type"] = sticker ? QString("bpmn:sticker") : n->type;
        info["typeLabel"] = Types::label(sticker ? QString("bpmn:sticker") : n->type);
        info["name"] = n->name;
        info["sticker"] = n->props.value("sticker").toString();
        info["color"] = m_diagram.colorOf(n->props).isValid() ? n->props.value("color").toString() : QString();
        info["labels"] = Types::labelsOf(n->props);
        info["link"] = n->props.value("link").toString();
        info["notes"] = n->props.value("notes").toString();
        info["data"] = n->props.value("data").toString();
        info["isEvent"] = Types::isEvent(n->type);
        info["isActivity"] = Types::isActivity(n->type);
        info["canInterrupt"] = n->type == "bpmn:boundaryEvent" || n->type == "bpmn:startEvent";
        info["eventDefinition"] = n->props.value("eventDefinition").toString();
        info["interrupting"] = n->props.value("interrupting", true).toBool();
        info["marker"] = n->props.value("marker").toString();
        info["container"] = Types::isContainer(n->type) || Types::isFrame(n->type);
        info["isDecisionShape"] = n->type == "dmn:decision";
        info["tableShown"] = n->props.value("expanded").toBool();
        if (n->props.contains("table")) info["table"] = n->props.value("table");
        info["ruleCount"] = int(n->props.value("table").toMap().value("rules").toList().size());
        info["isLane"] = n->type == "bpmn:lane";
        info["laneRows"] = n->props.value("horizontal", true).toBool();
        info["isSubProcess"] = Types::isSubProcess(n->type);
        info["collapsed"] = n->props.value("collapsed").toBool();
        info["insideCount"] = Types::isSubProcess(n->type) ? m_diagram.stepsInside(n->id) : 0;
        info["x"] = std::round(n->rect.x());
        info["y"] = std::round(n->rect.y());
        info["w"] = std::round(n->rect.width());
        info["h"] = std::round(n->rect.height());
    } else if (const Edge *e = m_diagram.edge(id)) {
        info["kind"] = "edge";
        info["id"] = e->id;
        info["type"] = e->type;
        info["typeLabel"] = Types::label(e->type);
        info["name"] = e->name;
        info["color"] = m_diagram.colorOf(e->props).isValid() ? e->props.value("color").toString() : QString();
        info["labels"] = Types::labelsOf(e->props);
        info["notes"] = e->props.value("notes").toString();
        info["data"] = e->props.value("data").toString();
        info["isSequenceFlow"] = e->type == "bpmn:sequenceFlow";
        info["default"] = e->props.value("default").toBool();
        info["conditional"] = e->props.value("conditional").toBool();
        info["pinned"] = e->props.contains("sourceSide") || e->props.contains("targetSide") || e->props.contains("route");
        info["from"] = nameOf(e->source).isEmpty() ? e->source : nameOf(e->source);
        info["to"] = nameOf(e->target).isEmpty() ? e->target : nameOf(e->target);
    }
    return info;
}

QVariantMap Document::stats() const {
    int steps = 0, pools = 0, lanes = 0;
    for (const auto &n : m_diagram.nodes) {
        pools += n.type == "bpmn:participant";
        lanes += n.type == "bpmn:lane";
        steps += !Types::isContainer(n.type) && !Types::isArtifact(n.type);
    }
    return {{"steps", steps}, {"flows", m_diagram.edges.size()}, {"pools", pools}, {"lanes", lanes},
            {"issues", Ops::check(m_diagram).size()}};
}

QVariantList Document::issues() const {
    return Ops::check(m_diagram).toVariantList();
}

QVariantList Document::palette(const QString &notation) const {
    QVariantList groups;
    QString category;
    QVariantList items;
    auto flush = [&] {
        if (!items.isEmpty())
            groups << QVariantMap{{"title", QCoreApplication::translate("Types", category.toUtf8().constData())}, {"items", items}};
        items.clear();
    };
    for (const auto &t : Types::all()) {
        if (t.edge || !t.type.startsWith(notation + ":"))
            continue;
        if (category != t.category) {
            flush();
            category = t.category;
        }
        items << QVariantMap{{"type", t.type}, {"label", Types::label(t.type)}};
    }
    flush();
    return groups;
}

QVariantList Document::typeChoices(const QString &type) const {
    QVariantList list;
    const TypeInfo *own = Types::info(type);
    if (!own)
        return list;
    for (const auto &t : Types::all()) {
        const bool sameFamily = own->edge ? t.edge && Types::isBpmn(t.type) == Types::isBpmn(type)
                                          : !t.edge && QString(t.category) == own->category;
        if (sameFamily && !Types::isContainer(t.type))
            list << QVariantMap{{"type", t.type}, {"label", Types::label(t.type)}};
    }
    return list;
}

// Puts each node into the innermost pool, lane, or open sub-process it lies
// in, and attaches boundary events to the activity they sit on.
void Document::reparent(const QStringList &ids) {
    for (const QString &id : ids) {
        Node *n = m_diagram.node(id);
        if (!n || Types::isContainer(n->type))
            continue;
        const QPointF c = n->rect.center();
        const QStringList below = m_diagram.descendants(id);
        if (n->type == "bpmn:boundaryEvent") {
            n->props.remove("attachedTo");
            for (const auto &host : m_diagram.nodes) {
                if (!Types::isActivity(host.type) || host.hidden() || !host.rect.adjusted(-14, -14, 14, 14).contains(c))
                    continue;
                // Snap onto the nearest edge of the activity.
                const QRectF r = host.rect;
                const double dl = std::abs(c.x() - r.left()), dr = std::abs(c.x() - r.right());
                const double dt = std::abs(c.y() - r.top()), db = std::abs(c.y() - r.bottom());
                const double m = std::min({dl, dr, dt, db});
                QPointF snapped = c;
                if (m == db) snapped.setY(r.bottom());
                else if (m == dt) snapped.setY(r.top());
                else if (m == dl) snapped.setX(r.left());
                else snapped.setX(r.right());
                n->rect.moveCenter(snapped);
                n->props["attachedTo"] = host.id;
                n->parent = host.parent;
                break;
            }
            if (n->props.contains("attachedTo"))
                continue;
        }
        QString best;
        double bestArea = 1e18;
        for (const auto &c2 : m_diagram.nodes) {
            if (c2.id == id || below.contains(c2.id) || !openContainer(c2) || !c2.rect.contains(c))
                continue;
            const double area = c2.rect.width() * c2.rect.height();
            if (area < bestArea) {
                bestArea = area;
                best = c2.id;
            }
        }
        n->parent = best;
    }
}

QString Document::addLane(const QPointF &at) {
    Node *pool = nullptr;
    for (auto &n : m_diagram.nodes)
        if (n.type == "bpmn:participant" && !n.hidden() && n.rect.contains(at))
            pool = &n;
    if (!pool)
        for (const QString &id : m_selection)
            if (Node *n = m_diagram.node(m_diagram.rootOf(id)); n && n->type == "bpmn:participant")
                pool = n;
    if (!pool) {
        say(tr("A lane belongs to a pool. Add a pool first, then drop the lane onto it."));
        return {};
    }
    push();
    const QString poolId = pool->id;
    const QRectF rect = pool->rect;
    double bottom = -1e18;
    bool any = false;
    for (const auto &n : m_diagram.nodes)
        if (n.type == "bpmn:lane" && n.parent == poolId) {
            any = true;
            bottom = std::max(bottom, n.rect.bottom());
        }
    Node lane;
    lane.id = m_diagram.freshId("Lane");
    lane.type = "bpmn:lane";
    lane.parent = poolId;
    if (!any) {
        // The first lane takes over the whole pool and what is in it.
        lane.rect = rect.adjusted(30, 0, 0, 0);
        for (auto &n : m_diagram.nodes)
            if (n.parent == poolId)
                n.parent = lane.id;
    } else {
        lane.rect = QRectF(rect.left() + 30, bottom, rect.width() - 30, 125);
        m_diagram.node(poolId)->rect.setBottom(std::max(rect.bottom(), lane.rect.bottom()));
    }
    m_diagram.nodes << lane;
    touch();
    setSelection({lane.id});
    return lane.id;
}

QString Document::addNode(const QString &type, double x, double y) {
    const TypeInfo *info = Types::info(type);
    if (!info || info->edge)
        return {};
    if (type == "bpmn:lane")
        return addLane(QPointF(x, y));
    push();
    Node n;
    n.id = m_diagram.freshId(idPrefix(type));
    n.type = type;
    Types::normalize(n.type, n.props);
    n.rect = QRectF(0, 0, info->w, info->h);
    // Whole pixels on a 10 px grid, so new shapes line up with each other.
    n.rect.moveCenter(QPointF(std::round(x / 10) * 10, std::round(y / 10) * 10));
    m_diagram.nodes << n;
    reparent({n.id});
    touch();
    setSelection({n.id});
    return n.id;
}

QString Document::appendNode(const QString &sourceId, const QString &type) {
    const Node *source = m_diagram.node(sourceId);
    const TypeInfo *info = Types::info(type);
    if (!source || !info || info->edge || Types::isContainer(source->type))
        return {};
    push();
    Node n;
    n.id = m_diagram.freshId(idPrefix(type));
    n.type = type;
    n.parent = source->props.contains("attachedTo") ? m_diagram.node(source->props.value("attachedTo").toString())->parent
                                                    : source->parent;
    n.rect = QRectF(0, 0, info->w, info->h);
    Edge e;
    e.id = m_diagram.freshId("Flow");
    e.type = Types::edgeTypeFor(source->type, type, true);
    e.source = sourceId;
    e.target = n.id;
    m_diagram.nodes << n;
    m_diagram.edges << e;
    Layout::placeNew(m_diagram, {n.id});
    reparent({n.id});
    touch();
    setSelection({n.id});
    return n.id;
}

QString Document::connectNodes(const QString &sourceId, const QString &targetId) {
    const Node *s = m_diagram.node(sourceId), *t = m_diagram.node(targetId);
    if (!s || !t || s == t)
        return {};
    const Node *rs = m_diagram.node(m_diagram.rootOf(sourceId)), *rt = m_diagram.node(m_diagram.rootOf(targetId));
    const bool samePool = rs == rt || (rs->type != "bpmn:participant" && rt->type != "bpmn:participant");
    const QString type = Types::edgeTypeFor(s->type, t->type, samePool);
    for (const auto &e : m_diagram.edges)
        if (e.source == sourceId && e.target == targetId && e.type == type) {
            say(tr("These two are already connected."));
            return {};
        }
    push();
    Edge e;
    e.id = m_diagram.freshId("Flow");
    e.type = type;
    e.source = sourceId;
    e.target = targetId;
    m_diagram.edges << e;
    Layout::routeEdge(m_diagram, m_diagram.edges.last());
    touch();
    setSelection({e.id});
    return e.id;
}

void Document::rename(const QString &id, const QString &name) {
    if (nameOf(id) == name || !m_diagram.contains(id))
        return;
    push();
    if (Node *n = m_diagram.node(id)) {
        n->name = name;
        if (n->type == "bpmn:textAnnotation")
            n->rect.setHeight(std::max(n->rect.height(), Layout::annotationHeight(name, n->rect.width())));
    } else if (Edge *e = m_diagram.edge(id)) {
        e->name = name;
    }
    touch();
}

void Document::setType(const QString &id, const QString &type) {
    const TypeInfo *info = Types::info(type);
    if (!info)
        return;
    if (Node *n = m_diagram.node(id); n && !info->edge && (n->type != type || n->props.contains("sticker"))) {
        push();
        n->props.remove("sticker");
        const TypeInfo *old = Types::info(n->type);
        if (old && (old->w != info->w || old->h != info->h) && n->rect.size() == QSizeF(old->w, old->h)) {
            const QPointF c = n->rect.center();
            n->rect.setSize(QSizeF(info->w, info->h));
            n->rect.moveCenter(c);
        }
        n->type = type;
        Types::normalize(n->type, n->props);
        for (auto &e : m_diagram.edges)
            if (e.source == id || e.target == id)
                Layout::routeEdge(m_diagram, e);
        touch();
    } else if (Edge *e = m_diagram.edge(id); e && info->edge && e->type != type) {
        push();
        e->type = type;
        Layout::routeEdge(m_diagram, *e);
        touch();
    }
}

void Document::setProp(const QString &id, const QString &key, const QVariant &given) {
    QVariantMap *props = nullptr;
    if (Node *n = m_diagram.node(id)) props = &n->props;
    else if (Edge *e = m_diagram.edge(id)) props = &e->props;
    if (!props || key.startsWith('_'))
        return;
    QVariant value = given;
    if (key == "labels") {
        const QStringList labels = Types::labels(given);
        value = labels.isEmpty() ? QVariant() : QVariant(labels);
    }
    if (props->value(key) == value)
        return;
    const bool unset = !value.isValid() || (value.typeId() == QMetaType::QString && value.toString().isEmpty());
    if (unset && !props->contains(key))
        return;
    push();
    if (unset) props->remove(key);
    else props->insert(key, value);
    // A sequence flow has one default branch per source.
    if (key == "default" && value.toBool())
        if (const Edge *own = m_diagram.edge(id))
            for (auto &e : m_diagram.edges)
                if (e.source == own->source && e.id != id)
                    e.props.remove("default");
    touch();
}

void Document::setTable(const QString &id, const QVariantMap &table) {
    const Node *n = m_diagram.node(id);
    if (!n || n->type != "dmn:decision")
        return;
    setProp(id, "table", table.isEmpty() ? QVariant() : QVariant(table));
    // An unfolded decision grows and shrinks with its rules.
    Node *now = m_diagram.node(id);
    if (now && now->props.value("expanded").toBool()) {
        if (table.isEmpty()) now->props.remove("expanded");
        fitDecision(*now);
        touch();
    }
}

void Document::fitDecision(Node &n) {
    const bool open = n.props.value("expanded").toBool() && n.props.contains("table");
    const TypeInfo *usual = Types::info(n.type);
    const QSizeF size = open ? Render::expandedSize(n) : QSizeF(usual ? usual->w : 160, usual ? usual->h : 70);
    Layout::resizeInPlace(m_diagram, n.id, size);
}

void Document::showTable(const QString &id, bool shown) {
    Node *n = m_diagram.node(id);
    if (!n || n->type != "dmn:decision" || !n->props.contains("table") || n->props.value("expanded").toBool() == shown)
        return;
    push();
    n = m_diagram.node(id);
    if (shown) {
        // Unfolding pushes neighbours aside and redraws their connections.
        // What it changes is written down, so folding puts every shape and
        // every line back exactly where it was.
        QHash<QString, QPointF> places;
        QHash<QString, QVector<QPointF>> lines;
        for (const auto &o : m_diagram.nodes) places[o.id] = o.rect.topLeft();
        for (const auto &e : m_diagram.edges) lines[e.id] = e.points;
        n->props["expanded"] = true;
        fitDecision(*n);
        QVariantMap moved, redrawn;
        for (const auto &o : m_diagram.nodes) {
            const QPointF by = o.rect.topLeft() - places.value(o.id);
            if (o.id != id && !by.isNull()) moved[o.id] = QVariantList{by.x(), by.y()};
        }
        for (const auto &e : m_diagram.edges) {
            if (e.points == lines.value(e.id)) continue;
            QVariantList flat;
            for (const QPointF &point : lines.value(e.id)) flat << point.x() << point.y();
            redrawn[e.id] = flat;
        }
        n->props["_folded"] = QVariantMap{{"moved", moved}, {"edges", redrawn}};
    } else {
        const QVariantMap before = n->props.take("_folded").toMap();
        n->props.remove("expanded");
        if (before.isEmpty()) {
            fitDecision(*n);
        } else {
            const TypeInfo *usual = Types::info(n->type);
            n->rect.setSize(QSizeF(usual ? usual->w : 160, usual ? usual->h : 70));
            const QVariantMap moved = before.value("moved").toMap();
            for (auto it = moved.begin(); it != moved.end(); ++it)
                if (Node *o = m_diagram.node(it.key()))
                    o->rect.translate(-it.value().toList().value(0).toDouble(), -it.value().toList().value(1).toDouble());
            // A line goes back to its old course when both its ends are
            // where that course expects them; a shape moved in between gets
            // a fresh one.
            const QVariantMap redrawn = before.value("edges").toMap();
            auto meets = [](const Node *shape, const QPointF &point) {
                return shape && shape->rect.adjusted(-4, -4, 4, 4).contains(point);
            };
            for (auto &e : m_diagram.edges) {
                const bool touched = e.source == id || e.target == id || moved.contains(e.source) || moved.contains(e.target);
                if (!redrawn.contains(e.id)) {
                    if (touched) Layout::routeEdge(m_diagram, e);
                    continue;
                }
                const QVariantList flat = redrawn.value(e.id).toList();
                QVector<QPointF> points;
                for (int i = 0; i + 1 < flat.size(); i += 2) points << QPointF(flat[i].toDouble(), flat[i + 1].toDouble());
                if (points.size() >= 2 && meets(m_diagram.node(e.source), points.first()) && meets(m_diagram.node(e.target), points.last()))
                    e.points = points;
                else
                    Layout::routeEdge(m_diagram, e);
            }
        }
    }
    touch();
}

QString Document::addColor(const QString &name, const QString &color) {
    if (!QColor::isValidColorName(color))
        return {};
    QVariantList list = m_diagram.colors();
    QString id;
    for (int i = 1; id.isEmpty() || !m_diagram.colorId(id).isEmpty(); ++i)
        id = QString("c%1").arg(i);
    push();
    list << QVariantMap{{"id", id}, {"name", name.simplified().isEmpty() ? QColor(color).name() : name.simplified()},
                        {"color", QColor(color).name()}};
    m_diagram.setColors(list);
    touch();
    return id;
}

void Document::changeColor(const QString &id, const QString &name, const QString &color) {
    QVariantList list = m_diagram.colors();
    for (auto &v : list) {
        QVariantMap entry = v.toMap();
        if (entry.value("id").toString() != id)
            continue;
        const QString newName = name.simplified().isEmpty() ? entry.value("name").toString() : name.simplified();
        const QString newColor = QColor::isValidColorName(color) ? QColor(color).name() : entry.value("color").toString();
        if (newName == entry.value("name").toString() && newColor == entry.value("color").toString())
            return;
        push();
        entry["name"] = newName;
        entry["color"] = newColor;
        v = entry;
        m_diagram.setColors(list);
        touch();
        return;
    }
}

int Document::colorUse(const QString &id) const {
    int used = 0;
    for (const auto &n : m_diagram.nodes) used += n.props.value("color").toString() == id;
    for (const auto &e : m_diagram.edges) used += e.props.value("color").toString() == id;
    return used;
}

void Document::removeColor(const QString &id) {
    QVariantList list = m_diagram.colors();
    for (int i = 0; i < list.size(); ++i) {
        if (list[i].toMap().value("id").toString() != id)
            continue;
        push();
        list.removeAt(i);
        m_diagram.setColors(list);
        for (auto &n : m_diagram.nodes) if (n.props.value("color").toString() == id) n.props.remove("color");
        for (auto &e : m_diagram.edges) if (e.props.value("color").toString() == id) e.props.remove("color");
        touch();
        return;
    }
}

void Document::colorSelection(const QString &colorId) {
    if (!colorId.isEmpty() && m_diagram.colorId(colorId) != colorId)
        return;
    bool pushed = false;
    auto apply = [&](QVariantMap &props) {
        if (props.value("color").toString() == colorId)
            return;
        if (colorId.isEmpty()) props.remove("color");
        else props["color"] = colorId;
    };
    for (const QString &id : m_selection) {
        const Node *n = m_diagram.node(id);
        const Edge *e = n ? nullptr : m_diagram.edge(id);
        const QVariantMap *props = n ? &n->props : e ? &e->props : nullptr;
        if (!props || props->value("color").toString() == colorId)
            continue;
        // The snapshot is taken before any pointer into the diagram is
        // written through.
        if (!pushed) { push(); pushed = true; }
        if (Node *node = m_diagram.node(id)) apply(node->props);
        else if (Edge *edge = m_diagram.edge(id)) apply(edge->props);
    }
    if (!pushed)
        return;
    // From the first use on, the palette is part of the file.
    m_diagram.setColors(m_diagram.colors());
    touch();
}

void Document::addLabel(const QString &id, const QString &label) {
    const Node *n = m_diagram.node(id);
    const Edge *e = n ? nullptr : m_diagram.edge(id);
    if (!n && !e)
        return;
    QStringList labels = Types::labelsOf(n ? n->props : e->props);
    labels << Types::labels(label);
    setProp(id, "labels", labels);
}

void Document::removeLabel(const QString &id, const QString &label) {
    const Node *n = m_diagram.node(id);
    const Edge *e = n ? nullptr : m_diagram.edge(id);
    if (!n && !e)
        return;
    QStringList labels = Types::labelsOf(n ? n->props : e->props);
    labels.removeAll(label);
    setProp(id, "labels", labels);
}

QStringList Document::knownLabels() const {
    QStringList all;
    for (const auto &n : m_diagram.nodes) all << Types::labelsOf(n.props);
    for (const auto &e : m_diagram.edges) all << Types::labelsOf(e.props);
    all = Types::labels(all);
    all.sort(Qt::CaseInsensitive);
    return all;
}

void Document::setDiagramName(const QString &name) {
    if (name == m_diagram.name)
        return;
    push();
    m_diagram.name = name;
    touch();
}

void Document::deleteSelection() {
    if (m_selection.isEmpty())
        return;
    push();
    for (const QString &id : m_selection) {
        const Node *n = m_diagram.node(id);
        if (n && n->type == "bpmn:lane") {
            // What stood in the lane stays, one level up.
            const QString up = n->parent;
            for (auto &child : m_diagram.nodes)
                if (child.parent == id)
                    child.parent = up;
        }
        if (n) m_diagram.removeNode(id);
        else m_diagram.removeEdge(id);
    }
    m_selection.clear();
    touch();
    emit selectionChanged();
}

void Document::copy() {
    m_clipNodes.clear();
    m_clipEdges.clear();
    QSet<QString> ids;
    for (const QString &id : m_selection) {
        if (!m_diagram.node(id)) continue;
        ids.insert(id);
        for (const QString &below : m_diagram.descendants(id))
            ids.insert(below);
    }
    for (const auto &n : m_diagram.nodes)
        if (ids.contains(n.id))
            m_clipNodes << n;
    for (const auto &e : m_diagram.edges)
        if (ids.contains(e.source) && ids.contains(e.target))
            m_clipEdges << e;
}

void Document::paste(double x, double y) {
    if (m_clipNodes.isEmpty())
        return;
    push();
    QRectF box;
    for (const auto &n : m_clipNodes)
        box = box.isNull() ? n.rect : box.united(n.rect);
    const QPointF delta(std::round((x - box.center().x()) / 10) * 10, std::round((y - box.center().y()) / 10) * 10);
    QHash<QString, QString> renamed;
    QStringList top;
    for (const auto &n : m_clipNodes) {
        Node copy = n;
        copy.id = m_diagram.freshId(idPrefix(n.type));
        renamed[n.id] = copy.id;
        copy.rect.translate(delta);
        m_diagram.nodes << copy;
    }
    for (const auto &n : m_clipNodes) {
        Node *copy = m_diagram.node(renamed.value(n.id));
        if (renamed.contains(n.parent)) copy->parent = renamed.value(n.parent);
        else top << copy->id;
        const QString host = n.props.value("attachedTo").toString();
        if (renamed.contains(host)) copy->props["attachedTo"] = renamed.value(host);
    }
    for (const auto &e : m_clipEdges) {
        Edge copy = e;
        copy.id = m_diagram.freshId("Flow");
        copy.source = renamed.value(e.source);
        copy.target = renamed.value(e.target);
        for (auto &p : copy.points) p += delta;
        m_diagram.edges << copy;
    }
    reparent(top);
    touch();
    setSelection(top);
}

void Document::autoLayout() {
    if (m_diagram.nodes.isEmpty())
        return;
    push();
    Layout::autoLayout(m_diagram);
    touch();
    emit loaded();
}

void Document::groupDecisions() {
    if (!decisionModel())
        return;
    push();
    Layout::groupDecisions(m_diagram);
    touch();
    emit loaded();
}

bool Document::decisionModel() const {
    for (const auto &n : m_diagram.nodes)
        if (!n.type.startsWith("dmn:")) return false;
    return !m_diagram.nodes.isEmpty();
}

void Document::rerouteFlows() {
    if (m_diagram.edges.isEmpty())
        return;
    push();
    Layout::rerouteAll(m_diagram);
    touch();
}

int Document::applyOps(const QJsonArray &ops, QStringList *errors) {
    Diagram before = m_diagram;
    const Ops::Result result = Ops::apply(m_diagram, ops);
    if (errors) *errors = result.errors;
    if (result.applied == 0) {
        m_diagram = before;
        return 0;
    }
    m_undo << before;
    m_redo.clear();
    QStringList kept;
    for (const QString &id : m_selection)
        if (m_diagram.contains(id))
            kept << id;
    m_selection = kept;
    touch();
    emit selectionChanged();
    return result.applied;
}

void Document::beginMove() {
    m_startRects.clear();
    m_startPoints.clear();
    m_moveRoots.clear();
    m_moved = false;
    QSet<QString> ids;
    for (QString id : m_selection) {
        const Node *n = m_diagram.node(id);
        if (!n) continue;
        // A lane is part of its pool; dragging it moves the pool.
        if (n->type == "bpmn:lane") id = m_diagram.rootOf(id);
        if (ids.contains(id)) continue;
        m_moveRoots << id;
        ids.insert(id);
        for (const QString &below : m_diagram.descendants(id))
            ids.insert(below);
    }
    for (const auto &n : m_diagram.nodes)
        if (ids.contains(n.id))
            m_startRects[n.id] = n.rect;
    for (const auto &e : m_diagram.edges)
        if (ids.contains(e.source) && ids.contains(e.target))
            m_startPoints[e.id] = e.points;
}

void Document::moveBy(const QPointF &delta) {
    if (m_startRects.isEmpty())
        return;
    if (!m_moved) {
        if (delta.isNull())
            return;
        push();
        m_moved = true;
    }
    for (auto &n : m_diagram.nodes)
        if (m_startRects.contains(n.id))
            n.rect = m_startRects.value(n.id).translated(delta);
    for (auto &e : m_diagram.edges) {
        if (m_startPoints.contains(e.id)) {
            e.points = m_startPoints.value(e.id);
            for (auto &p : e.points) p += delta;
        } else if (m_startRects.contains(e.source) || m_startRects.contains(e.target)) {
            Layout::routeEdge(m_diagram, e);
        }
    }
    touch();
}

void Document::endMove() {
    if (m_moved) {
        reparent(m_moveRoots);
        for (auto &e : m_diagram.edges)
            if (!m_startPoints.contains(e.id) && (m_startRects.contains(e.source) || m_startRects.contains(e.target)))
                Layout::routeEdge(m_diagram, e);
        touch();
    }
    m_startRects.clear();
    m_startPoints.clear();
    m_moved = false;
}

void Document::beginResize(const QString &id) {
    const Node *n = m_diagram.node(id);
    m_resizeId = n ? id : QString();
    m_resizeStart = n ? n->rect : QRectF();
    m_moved = false;
}

void Document::resizeTo(const QRectF &rect) {
    Node *n = m_diagram.node(m_resizeId);
    if (!n || rect == n->rect)
        return;
    if (!m_moved) {
        push();
        m_moved = true;
    }
    const QRectF old = n->rect;
    n->rect = rect;
    if (n->type == "bpmn:participant") {
        // Lanes keep filling their pool.
        for (const QString &id : m_diagram.descendants(n->id)) {
            Node *lane = m_diagram.node(id);
            if (!lane || lane->type != "bpmn:lane") continue;
            lane->rect.setLeft(lane->rect.left() + rect.left() - old.left());
            lane->rect.setRight(rect.right());
            if (std::abs(lane->rect.top() - old.top()) < 1) lane->rect.setTop(rect.top());
            if (std::abs(lane->rect.bottom() - old.bottom()) < 1) lane->rect.setBottom(rect.bottom());
        }
    }
    for (auto &e : m_diagram.edges)
        if (e.source == n->id || e.target == n->id)
            Layout::routeEdge(m_diagram, e);
    touch();
}

void Document::beginSegment(const QString &edgeId, int index) {
    const Edge *e = m_diagram.edge(edgeId);
    const bool ok = e && index >= 0 && index + 1 < e->points.size() && e->type != "bpmn:association" && !e->type.startsWith("bpmn:data");
    m_segEdge = ok ? edgeId : QString();
    m_segIndex = index;
    m_segStart = ok ? e->points : QVector<QPointF>();
    m_moved = false;
}

void Document::dragSegment(const QPointF &point, bool snap) {
    const Edge *edge = m_diagram.edge(m_segEdge);
    const Node *s = edge ? m_diagram.node(edge->source) : nullptr, *t = edge ? m_diagram.node(edge->target) : nullptr;
    if (!edge || !s || !t)
        return;
    QVector<QPointF> pts = m_segStart;
    const int i = m_segIndex, last = pts.size() - 1;
    const QPointF a = pts[i], b = pts[i + 1];
    const bool horizontal = std::abs(a.y() - b.y()) < 0.5 && std::abs(a.x() - b.x()) >= 0.5;
    const bool vertical = std::abs(a.x() - b.x()) < 0.5 && std::abs(a.y() - b.y()) >= 0.5;
    if (horizontal == vertical)
        return;
    double c = horizontal ? point.y() : point.x();
    if (snap) c = std::round(c / 5) * 5;
    // Where the stretch ends on a shape, it slides along that side; on a
    // round or pointed shape it cannot, so a short stub stays and the bend
    // begins after it.
    auto span = [&](const Node &n, double &value) {
        const double lo = (horizontal ? n.rect.top() : n.rect.left()) + 6, hi = (horizontal ? n.rect.bottom() : n.rect.right()) - 6;
        value = std::clamp(value, std::min(lo, hi), std::max(lo, hi));
    };
    const bool atSource = i == 0, atTarget = i + 1 == last;
    const bool stubSource = atSource && !Router::boxy(*s), stubTarget = atTarget && !Router::boxy(*t);
    if (atSource && !stubSource) span(*s, c);
    if (atTarget && !stubTarget) span(*t, c);
    const double length = horizontal ? std::abs(b.x() - a.x()) : std::abs(b.y() - a.y());
    if ((stubSource || stubTarget) && length < (stubSource && stubTarget ? 60 : 40))
        return;
    auto moved = [&](QPointF p) { if (horizontal) p.setY(c); else p.setX(c); return p; };
    const double dir = horizontal ? (b.x() > a.x() ? 1 : -1) : (b.y() > a.y() ? 1 : -1);
    auto along = [&](const QPointF &p, double by) { return horizontal ? QPointF(p.x() + by, p.y()) : QPointF(p.x(), p.y() + by); };
    QVector<QPointF> out;
    for (int k = 0; k < i; ++k) out << pts[k];
    if (stubSource) out << a << along(a, dir * 20) << moved(along(a, dir * 20));
    else out << moved(a);
    if (stubTarget) out << moved(along(b, -dir * 20)) << along(b, -dir * 20) << b;
    else out << moved(b);
    for (int k = i + 2; k <= last; ++k) out << pts[k];
    if (out == edge->points)
        return;
    if (!m_moved) {
        push();
        m_moved = true;
    }
    Edge *e = m_diagram.edge(m_segEdge);
    e->points = out;
    e->props["route"] = "manual";
    touch();
}

void Document::endSegment() {
    Edge *e = m_moved ? m_diagram.edge(m_segEdge) : nullptr;
    if (e) {
        // Bends that ended up on top of each other or in one line go.
        QVector<QPointF> tidy;
        for (const QPointF &p : e->points) {
            if (!tidy.isEmpty() && QLineF(tidy.last(), p).length() < 0.5)
                continue;
            if (tidy.size() >= 2) {
                const QPointF &u = tidy[tidy.size() - 2], &v = tidy.last();
                const bool line = (std::abs(u.x() - v.x()) < 0.5 && std::abs(v.x() - p.x()) < 0.5)
                               || (std::abs(u.y() - v.y()) < 0.5 && std::abs(v.y() - p.y()) < 0.5);
                if (line) tidy.removeLast();
            }
            tidy << p;
        }
        if (tidy.size() >= 2 && tidy != e->points) {
            e->points = tidy;
            touch();
        }
    }
    m_segEdge.clear();
    m_segStart.clear();
    m_moved = false;
}

void Document::resizeLane(const QString &id, double height) {
    const Node *lane = m_diagram.node(id);
    if (!lane || lane->type != "bpmn:lane")
        return;
    if (!lane->props.value("horizontal", true).toBool()) {
        // A lane that runs downwards gets wider; what is to its right in
        // the pool moves over, and the pool grows.
        double least = lane->rect.left() + 80;
        for (const QString &inside : m_diagram.descendants(id))
            if (const Node *n = m_diagram.node(inside); n && !n->hidden())
                least = std::max(least, n->rect.right() + 10);
        const double amount = std::max(lane->rect.left() + height, least) - lane->rect.right();
        if (std::abs(amount) < 0.5)
            return;
        if (!m_moved) {
            push();
            m_moved = true;
        }
        const double line = m_diagram.node(id)->rect.right();
        const QString pool = m_diagram.rootOf(id);
        QSet<QString> above{id}, inPool{pool}, shifted;
        for (const Node *up = m_diagram.node(m_diagram.node(id)->parent); up; up = m_diagram.node(up->parent)) above.insert(up->id);
        for (const QString &in : m_diagram.descendants(pool)) inPool.insert(in);
        for (auto &n : m_diagram.nodes) {
            if (!inPool.contains(n.id)) continue;
            if (above.contains(n.id)) n.rect.setRight(n.rect.right() + amount);
            else if (n.rect.left() >= line - 0.5) { n.rect.translate(amount, 0); shifted.insert(n.id); }
        }
        for (auto &e : m_diagram.edges) {
            const bool s = shifted.contains(e.source), t = shifted.contains(e.target);
            if (s && t) for (auto &p : e.points) p.rx() += amount;
            else if (s || t) Layout::routeEdge(m_diagram, e);
        }
        touch();
        return;
    }
    // Not lower than what stands in it.
    double least = lane->rect.top() + 60;
    for (const QString &inside : m_diagram.descendants(id))
        if (const Node *n = m_diagram.node(inside); n && !n->hidden())
            least = std::max(least, n->rect.bottom() + 10);
    const double amount = std::max(lane->rect.top() + height, least) - lane->rect.bottom();
    if (std::abs(amount) < 0.5)
        return;
    if (!m_moved) {
        push();
        m_moved = true;
    }
    Layout::growDown(m_diagram, id, amount);
    touch();
}

void Document::beginEdgeEnd(const QString &edgeId, bool sourceEnd) {
    m_endEdge = m_diagram.edge(edgeId) ? edgeId : QString();
    m_endSource = sourceEnd;
    m_moved = false;
}

// The end follows the pointer: onto another shape when it is over one,
// otherwise along the outline of the shape it already belongs to.
void Document::dragEdgeEnd(const QPointF &point, const QString &over, double snap) {
    Edge *e = m_diagram.edge(m_endEdge);
    if (!e)
        return;
    const QString other = m_endSource ? e->target : e->source;
    QString host = m_endSource ? e->source : e->target;
    const Node *candidate = m_diagram.node(over);
    if (candidate && over != other && candidate->type != "bpmn:lane" && !candidate->hidden())
        host = over;
    const Node *node = m_diagram.node(host);
    if (!node)
        return;
    int side = 0;
    double at = 0.5;
    Router::nearestAnchor(*node, point, snap, &side, &at);
    const QString sideKey = m_endSource ? "sourceSide" : "targetSide", atKey = m_endSource ? "sourceAt" : "targetAt";
    if ((m_endSource ? e->source : e->target) == host && e->props.value(sideKey).toString() == Router::sideName(side)
        && qFuzzyCompare(e->props.value(atKey, -1.0).toDouble() + 2, at + 2))
        return;
    if (!m_moved) {
        push();
        m_moved = true;
        e = m_diagram.edge(m_endEdge);
    }
    (m_endSource ? e->source : e->target) = host;
    e->props[sideKey] = Router::sideName(side);
    e->props[atKey] = at;
    Layout::routeEdge(m_diagram, *e);
    touch();
}

void Document::endEdgeEnd() {
    m_endEdge.clear();
    m_moved = false;
}

void Document::setCollapsed(const QString &id, bool collapsed) {
    const Node *n = m_diagram.node(id);
    if (!n || !Types::isSubProcess(n->type) || n->props.value("collapsed").toBool() == collapsed)
        return;
    push();
    if (collapsed) Layout::closeSubProcess(m_diagram, id);
    else Layout::openSubProcess(m_diagram, id);
    touch();
}

void Document::align(const QString &how) {
    QVector<int> picked;
    for (int i = 0; i < m_diagram.nodes.size(); ++i) {
        const Node &n = m_diagram.nodes[i];
        if (m_selection.contains(n.id) && !n.hidden() && !Types::isContainer(n.type) && n.type != "bpmn:boundaryEvent")
            picked << i;
    }
    const bool spread = how.startsWith("spread");
    if (picked.size() < (spread ? 3 : 2))
        return;
    QRectF all;
    for (int i : picked) all = all.isNull() ? m_diagram.nodes[i].rect : all.united(m_diagram.nodes[i].rect);
    QHash<QString, QPointF> moves;
    if (spread) {
        const bool across = how == "spreadH";
        std::sort(picked.begin(), picked.end(), [&](int a, int b) {
            const QPointF ca = m_diagram.nodes[a].rect.center(), cb = m_diagram.nodes[b].rect.center();
            return across ? ca.x() < cb.x() : ca.y() < cb.y();
        });
        // Equal gaps between the shapes, the outer two stay.
        double used = 0;
        for (int i : picked) used += across ? m_diagram.nodes[i].rect.width() : m_diagram.nodes[i].rect.height();
        const double gap = ((across ? all.width() : all.height()) - used) / (picked.size() - 1);
        double at = across ? all.left() : all.top();
        for (int i : picked) {
            const QRectF r = m_diagram.nodes[i].rect;
            moves[m_diagram.nodes[i].id] = across ? QPointF(at - r.left(), 0) : QPointF(0, at - r.top());
            at += (across ? r.width() : r.height()) + gap;
        }
    } else {
        for (int i : picked) {
            const QRectF r = m_diagram.nodes[i].rect;
            QPointF by;
            if (how == "left") by.setX(all.left() - r.left());
            else if (how == "right") by.setX(all.right() - r.right());
            else if (how == "center") by.setX(all.center().x() - r.center().x());
            else if (how == "top") by.setY(all.top() - r.top());
            else if (how == "bottom") by.setY(all.bottom() - r.bottom());
            else if (how == "middle") by.setY(all.center().y() - r.center().y());
            else return;
            moves[m_diagram.nodes[i].id] = by;
        }
    }
    bool any = false;
    for (const QPointF &by : moves) any |= std::abs(by.x()) > 0.5 || std::abs(by.y()) > 0.5;
    if (!any)
        return;
    push();
    QSet<QString> moved;
    for (auto it = moves.begin(); it != moves.end(); ++it) {
        // What stands in or on a shape goes with it.
        QStringList ids = m_diagram.descendants(it.key());
        ids.prepend(it.key());
        for (const QString &id : ids)
            if (Node *n = m_diagram.node(id); n && !moved.contains(id)) {
                n->rect.translate(it.value());
                moved.insert(id);
            }
    }
    QVector<int> touched;
    for (int i = 0; i < m_diagram.edges.size(); ++i)
        if (moved.contains(m_diagram.edges[i].source) || moved.contains(m_diagram.edges[i].target))
            touched << i;
    Layout::routeEdges(m_diagram, touched);
    touch();
}

void Document::moveLane(const QString &id, int step) {
    const Node *lane = m_diagram.node(id);
    if (!lane || lane->type != "bpmn:lane" || step == 0)
        return;
    const bool rows = lane->props.value("horizontal", true).toBool();
    auto start = [&](const Node &n) { return rows ? n.rect.top() : n.rect.left(); };
    // The neighbour on that side, among the lanes of the same parent.
    const Node *other = nullptr;
    for (const auto &n : m_diagram.nodes) {
        if (n.type != "bpmn:lane" || n.parent != lane->parent || n.id == id || n.hidden())
            continue;
        const double gap = (start(n) - start(*lane)) * (step > 0 ? 1 : -1);
        if (gap > 0 && (!other || gap < (start(*other) - start(*lane)) * (step > 0 ? 1 : -1)))
            other = &n;
    }
    if (!other)
        return;
    const QString otherId = other->id;
    const Node *first = step > 0 ? lane : other, *second = step > 0 ? other : lane;
    const double firstSize = rows ? first->rect.height() : first->rect.width();
    const double secondSize = rows ? second->rect.height() : second->rect.width();
    const QString firstId = first->id, secondId = second->id;
    push();
    QSet<QString> moved;
    auto shift = [&](const QString &root, double by) {
        QStringList ids = m_diagram.descendants(root);
        ids.prepend(root);
        for (const QString &one : ids)
            if (Node *n = m_diagram.node(one)) {
                n->rect.translate(rows ? QPointF(0, by) : QPointF(by, 0));
                moved.insert(one);
            }
    };
    shift(firstId, secondSize);
    shift(secondId, -firstSize);
    Q_UNUSED(otherId)
    QVector<int> touched;
    for (int i = 0; i < m_diagram.edges.size(); ++i) {
        Edge &e = m_diagram.edges[i];
        const bool s = moved.contains(e.source), t = moved.contains(e.target);
        if (s || t) { e.props.remove("route"); e.points.clear(); touched << i; }
    }
    Layout::routeEdges(m_diagram, touched);
    touch();
}

QVariantMap Document::tryTable(const QVariantMap &table, const QStringList &inputs) const {
    return DmnIO::evaluate(table, inputs);
}

void Document::resetRoute(const QString &edgeId) {
    Edge *e = m_diagram.edge(edgeId);
    if (!e || (!e->props.contains("sourceSide") && !e->props.contains("targetSide") && !e->props.contains("route")))
        return;
    push();
    e = m_diagram.edge(edgeId);
    for (const char *key : {"sourceSide", "sourceAt", "targetSide", "targetAt", "route"})
        e->props.remove(key);
    Layout::routeEdge(m_diagram, *e);
    touch();
}
