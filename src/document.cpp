#include "document.h"

#include "history.h"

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
    if (n.type == "bpmn:participant" || n.type == "bpmn:lane")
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
}

QString Document::title() const {
    if (!m_diagram.name.isEmpty())
        return m_diagram.name;
    return m_path.isEmpty() ? tr("Untitled") : QFileInfo(m_path).completeBaseName();
}

void Document::say(const QString &message) {
    m_message = message;
    emit messageChanged();
}

void Document::push() {
    m_undo << m_diagram;
    if (m_undo.size() > 200)
        m_undo.removeFirst();
    m_redo.clear();
}

void Document::touch() {
    m_dirty = true;
    ++m_revision;
    emit changed();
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
    emit changed();
    emit selectionChanged();
    emit loaded();
    emit versionsChanged();
    if (redrawn > 0)
        say(tr("%n flow(s) ran at a slant or under shapes and were drawn afresh. The file changes only when you save.", "", redrawn));
    return true;
}

bool Document::openUrl(const QUrl &url) {
    return open(url.isLocalFile() ? url.toLocalFile() : url.toString());
}

void Document::newDiagram() {
    m_diagram = Diagram();
    m_path.clear();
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
        target += m_diagram.hasNonBpmn() ? ".swim" : ".bpmn";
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
    QString error;
    if (!Render::exportFile(m_diagram, path, dark, QColor("#FFD60A"), &error)) {
        say(error);
        return false;
    }
    say(tr("Exported %1").arg(QFileInfo(path).fileName()));
    return true;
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
        info["type"] = n->type;
        info["typeLabel"] = Types::label(n->type);
        info["name"] = n->name;
        info["isEvent"] = Types::isEvent(n->type);
        info["isActivity"] = Types::isActivity(n->type);
        info["canInterrupt"] = n->type == "bpmn:boundaryEvent" || n->type == "bpmn:startEvent";
        info["eventDefinition"] = n->props.value("eventDefinition").toString();
        info["interrupting"] = n->props.value("interrupting", true).toBool();
        info["marker"] = n->props.value("marker").toString();
        info["container"] = Types::isContainer(n->type);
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
        info["isSequenceFlow"] = e->type == "bpmn:sequenceFlow";
        info["default"] = e->props.value("default").toBool();
        info["conditional"] = e->props.value("conditional").toBool();
        info["pinned"] = e->props.contains("sourceSide") || e->props.contains("targetSide");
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
    if (Node *n = m_diagram.node(id); n && !info->edge && n->type != type) {
        push();
        const TypeInfo *old = Types::info(n->type);
        if (old && (old->w != info->w || old->h != info->h) && n->rect.size() == QSizeF(old->w, old->h)) {
            const QPointF c = n->rect.center();
            n->rect.setSize(QSizeF(info->w, info->h));
            n->rect.moveCenter(c);
        }
        n->type = type;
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

void Document::setProp(const QString &id, const QString &key, const QVariant &value) {
    QVariantMap *props = nullptr;
    if (Node *n = m_diagram.node(id)) props = &n->props;
    else if (Edge *e = m_diagram.edge(id)) props = &e->props;
    if (!props || key.startsWith('_') || props->value(key) == value)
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

void Document::resetRoute(const QString &edgeId) {
    Edge *e = m_diagram.edge(edgeId);
    if (!e || (!e->props.contains("sourceSide") && !e->props.contains("targetSide")))
        return;
    push();
    e = m_diagram.edge(edgeId);
    for (const char *key : {"sourceSide", "sourceAt", "targetSide", "targetAt"})
        e->props.remove(key);
    Layout::routeEdge(m_diagram, *e);
    touch();
}
