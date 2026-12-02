#include "canvas.h"

#include <QCursor>
#include <QPainter>
#include <algorithm>
#include <cmath>

#include "renderer.h"

#include <QQuickWindow>
#include "router.h"

namespace {

bool wideOpen(const Node &n) {
    return Types::isGroup(n.type) || Types::isFrame(n.type)
        || (Types::isSubProcess(n.type) && !n.props.value("collapsed").toBool() && n.rect.width() > 180);
}

double distanceToSegment(const QPointF &p, const QPointF &a, const QPointF &b) {
    const double dx = b.x() - a.x(), dy = b.y() - a.y();
    const double len2 = dx * dx + dy * dy;
    double t = len2 < 1e-9 ? 0 : ((p.x() - a.x()) * dx + (p.y() - a.y()) * dy) / len2;
    t = std::clamp(t, 0.0, 1.0);
    return std::hypot(p.x() - (a.x() + t * dx), p.y() - (a.y() + t * dy));
}

}

Canvas::Canvas(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAcceptedMouseButtons(Qt::LeftButton | Qt::MiddleButton | Qt::RightButton);
    setAcceptHoverEvents(true);
    setAntialiasing(true);
    setFlag(ItemHasContents, true);
}

void Canvas::setDocument(Document *document) {
    if (m_doc == document)
        return;
    if (m_doc)
        m_doc->disconnect(this);
    m_doc = document;
    if (m_doc) {
        connect(m_doc, &Document::changed, this, &Canvas::refresh);
        connect(m_doc, &Document::changed, this, [this] { if (!m_search.isEmpty()) emit hitsChanged(); });
        connect(m_doc, &Document::selectionChanged, this, &Canvas::refresh);
        connect(m_doc, &Document::loaded, this, [this] { m_openAtStart = true; fit(); });
        // Each open diagram keeps its own view.
        connect(m_doc, &Document::aboutToSwitch, this, [this](int tab) { m_views[tab] = {m_zoom, m_offset}; });
        connect(m_doc, &Document::tabClosed, this, [this](int tab) { m_views.remove(tab); });
        connect(m_doc, &Document::switched, this, [this](int tab) {
            m_hover.clear();
            m_labelRevision = m_hitRevision = -1;
            if (m_views.contains(tab)) {
                m_zoom = m_views[tab].first;
                m_offset = m_views[tab].second;
                m_fitMode = 0;
                emit viewChanged();
                refresh();
            } else {
                fit();
            }
        });
    }
    emit documentChanged();
    fit();
}

void Canvas::setDark(bool dark) {
    if (m_dark == dark) return;
    m_dark = dark;
    emit darkChanged();
    update();
}

void Canvas::setAccent(const QColor &accent) {
    if (m_accent == accent) return;
    m_accent = accent;
    emit accentChanged();
    update();
}

void Canvas::refresh() {
    update();
    emit overlayChanged();
}

// Label places depend on the whole drawing, so they are worked out once
// per change rather than on every pointer move.
const QHash<QString, QRectF> &Canvas::labels() const {
    if (m_labelRevision != m_doc->revision()) {
        m_labels = Render::edgeLabels(m_doc->diagram());
        m_labelRevision = m_doc->revision();
    }
    return m_labels;
}

QRectF Canvas::selectionRect() const {
    if (!m_doc || m_doc->selection().size() != 1 || m_mode != Mode::Idle)
        return {};
    return itemRect(m_doc->selection().first());
}

QRectF Canvas::itemRect(const QString &id) const {
    if (!m_doc)
        return {};
    QRectF r;
    if (const Node *n = m_doc->diagram().node(id)) {
        if (n->hidden()) return {};
        r = n->rect;
    } else if (const Edge *e = m_doc->diagram().edge(id)) {
        if (e->points.size() < 2) return {};
        r = labels().value(e->id);
        if (r.isNull()) {
            const QPointF mid = (e->points[(e->points.size() - 1) / 2] + e->points[e->points.size() / 2]) / 2;
            r = QRectF(mid.x() - 60, mid.y() - 14, 120, 28);
        }
    } else {
        return {};
    }
    return QRectF(r.topLeft() * m_zoom + m_offset, r.size() * m_zoom);
}

QPointF Canvas::toScene(double x, double y) const { return scene(QPointF(x, y)); }

QPointF Canvas::insertPoint() const {
    return scene(m_hovered ? m_cursor : QPointF(width() / 2, height() / 2));
}

void Canvas::fit() {
    if (!m_doc)
        return;
    if (width() < 10 || height() < 10) {
        m_fitPending = true;
        return;
    }
    m_fitPending = false;
    // Remembered so that a resize repeats the same fit, until the user
    // moves the view themselves.
    m_fitMode = m_openAtStart ? 2 : 1;
    const QRectF bounds = Render::contentBounds(m_doc->diagram());
    if (bounds.isNull() || bounds.width() < 1) {
        m_zoom = 1;
        m_offset = QPointF(0, 0);
    } else {
        m_zoom = std::clamp(std::min(width() / bounds.width(), height() / bounds.height()) * 0.94, 0.05, 1.25);
        m_offset = QPointF(width() / 2, height() / 2) - bounds.center() * m_zoom;
        // A long process squeezed into the window is unreadable. On opening,
        // show its beginning at a size one can read; Space still shows all.
        if (m_openAtStart && m_zoom < 0.5) {
            m_zoom = std::clamp(height() / bounds.height() * 0.94, 0.5, 1.0);
            m_offset = QPointF(24 - bounds.left() * m_zoom,
                               std::max(24 - bounds.top() * m_zoom, height() / 2 - bounds.center().y() * m_zoom));
        }
    }
    m_openAtStart = false;
    emit viewChanged();
    refresh();
}

void Canvas::zoomAt(double factor, double x, double y) {
    m_fitMode = 0;
    const double next = std::clamp(m_zoom * factor, 0.05, 8.0);
    const QPointF anchor = scene(QPointF(x, y));
    m_zoom = next;
    m_offset = QPointF(x, y) - anchor * m_zoom;
    emit viewChanged();
    refresh();
}

void Canvas::zoomBy(double factor) { zoomAt(factor, width() / 2, height() / 2); }

void Canvas::resetZoom() { zoomAt(1 / m_zoom, width() / 2, height() / 2); }

void Canvas::reveal(const QString &id) {
    if (!m_doc) return;
    const Node *n = m_doc->diagram().node(id);
    const Edge *e = n ? nullptr : m_doc->diagram().edge(id);
    if ((!n || n->hidden()) && (!e || e->points.size() < 2)) return;
    const QPointF middle = n ? n->rect.center() : Render::detailsMark(*e);
    m_fitMode = 0;
    if (m_zoom < 0.6) m_zoom = 0.9;
    m_offset = QPointF(width() / 2, height() / 2) - middle * m_zoom;
    emit viewChanged();
    refresh();
}

bool Canvas::cropped() const {
    if (!m_doc || m_doc->empty())
        return false;
    return !visibleScene().adjusted(-1, -1, 1, 1).contains(m_doc->diagram().bounds());
}

void Canvas::centerOn(double x, double y) {
    m_fitMode = 0;
    m_offset = QPointF(width() / 2, height() / 2) - QPointF(x, y) * m_zoom;
    emit viewChanged();
    refresh();
}

MiniMap::MiniMap(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAcceptedMouseButtons(Qt::LeftButton);
    setAntialiasing(true);
}

void MiniMap::setDocument(Document *document) {
    if (m_doc) m_doc->disconnect(this);
    m_doc = document;
    if (m_doc) connect(m_doc, &Document::changed, this, [this] { update(); });
    emit changed();
    update();
}

void MiniMap::paint(QPainter *p) {
    if (!m_doc || width() < 4 || height() < 4)
        return;
    const Style style = m_dark ? Style::darkStyle(m_accent) : Style::lightStyle(m_accent);
    const QRectF all = Render::contentBounds(m_doc->diagram()).united(m_view).adjusted(-20, -20, 20, 20);
    // The picture is drawn once per change, not once per move of the view.
    const qreal ratio = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    const QSize pixels = (size() * ratio).toSize();
    if (m_revision != m_doc->revision() || m_shown != all || m_picture.size() != pixels) {
        m_revision = m_doc->revision();
        m_shown = all;
        m_scale = std::min(width() / all.width(), height() / all.height());
        m_origin = QPointF((width() - all.width() * m_scale) / 2, (height() - all.height() * m_scale) / 2);
        m_picture = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
        m_picture.setDevicePixelRatio(ratio);
        m_picture.fill(style.background);
        QPainter q(&m_picture);
        q.translate(m_origin);
        q.scale(m_scale, m_scale);
        q.translate(-all.topLeft());
        Render::paint(q, m_doc->diagram(), style);
    }
    p->drawImage(QPointF(0, 0), m_picture);
    const QRectF frame((m_view.topLeft() - all.topLeft()) * m_scale + m_origin, m_view.size() * m_scale);
    QColor fill = m_accent;
    fill.setAlphaF(0.14);
    p->setPen(QPen(m_dark ? m_accent : m_accent.darker(130), 1.5));
    p->setBrush(fill);
    p->drawRect(frame.intersected(QRectF(0.75, 0.75, width() - 1.5, height() - 1.5)));
}

void MiniMap::go(const QPointF &at) {
    if (m_scale <= 0) return;
    const QPointF scene = (at - m_origin) / m_scale + m_shown.topLeft();
    emit moved(scene.x(), scene.y());
}

void MiniMap::mousePressEvent(QMouseEvent *event) { go(event->position()); }
void MiniMap::mouseMoveEvent(QMouseEvent *event) { go(event->position()); }

void Canvas::startConnect() {
    if (!m_doc || m_doc->selection().size() != 1 || !m_doc->diagram().node(m_doc->selection().first()))
        return;
    m_connectFrom = m_doc->selection().first();
    emit connectingChanged();
    refresh();
}

void Canvas::cancel() {
    if (!m_connectFrom.isEmpty()) {
        m_connectFrom.clear();
        emit connectingChanged();
    } else if (m_doc) {
        m_doc->clearSelection();
    }
    m_mode = Mode::Idle;
    refresh();
}

void Canvas::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) {
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if ((m_fitPending || m_fitMode) && newGeometry.width() >= 10 && newGeometry.height() >= 10) {
        m_openAtStart = m_openAtStart || m_fitMode == 2;
        fit();
    } else if (oldGeometry.width() >= 10) {
        // Keep the middle of the view in the middle while panels open and close.
        m_offset += QPointF(newGeometry.width() - oldGeometry.width(), newGeometry.height() - oldGeometry.height()) / 2;
        emit overlayChanged();
    }
}

QString Canvas::nodeAt(const QPointF &p, bool wholePools) const {
    const auto &nodes = m_doc->diagram().nodes;
    const double slack = 5 / m_zoom;
    // Topmost first: boundary events, then ordinary shapes, then what frames them.
    for (int pass = 0; pass < 2; ++pass)
        for (int i = nodes.size() - 1; i >= 0; --i) {
            const Node &n = nodes[i];
            if (n.hidden() || Types::isContainer(n.type) || wideOpen(n) || (n.type == "bpmn:boundaryEvent") != (pass == 0))
                continue;
            if (n.rect.adjusted(-slack, -slack, slack, slack).contains(p))
                return n.id;
        }
    for (int i = nodes.size() - 1; i >= 0; --i) {
        const Node &n = nodes[i];
        if (n.hidden() || !wideOpen(n) || !n.rect.adjusted(-slack, -slack, slack, slack).contains(p))
            continue;
        // A frame is grabbed by its edge or title, so the inside stays free.
        if (!n.rect.adjusted(8, 26, -8, -8).contains(p))
            return n.id;
    }
    for (const QString &type : {QString("bpmn:lane"), QString("bpmn:participant")})
        for (int i = nodes.size() - 1; i >= 0; --i) {
            const Node &n = nodes[i];
            if (n.hidden() || n.type != type || !n.rect.contains(p))
                continue;
            const bool horizontal = n.props.value("horizontal", true).toBool();
            const QRectF head = horizontal ? QRectF(n.rect.left(), n.rect.top(), 30, n.rect.height())
                                           : QRectF(n.rect.left(), n.rect.top(), n.rect.width(), 30);
            if (head.contains(p) || (wholePools && type == "bpmn:participant"))
                return n.id;
        }
    return {};
}

QString Canvas::edgeAt(const QPointF &p) const {
    const double slack = 6 / m_zoom;
    for (const auto &e : m_doc->diagram().edges) {
        if (e.points.size() < 2)
            continue;
        const Node *s = m_doc->diagram().node(e.source), *t = m_doc->diagram().node(e.target);
        if (!s || !t || s->hidden() || t->hidden())
            continue;
        for (int i = 0; i + 1 < e.points.size(); ++i)
            if (distanceToSegment(p, e.points[i], e.points[i + 1]) <= slack)
                return e.id;
        if (labels().value(e.id).contains(p))
            return e.id;
    }
    return {};
}

QString Canvas::hit(const QPointF &p) const {
    const QString node = nodeAt(p, false);
    const Node *n = m_doc->diagram().node(node);
    if (n && !Types::isContainer(n->type) && !wideOpen(*n))
        return node;
    const QString edge = edgeAt(p);
    return edge.isEmpty() ? node : edge;
}

const Node *Canvas::resizable() const {
    if (!m_doc || m_doc->selection().size() != 1)
        return nullptr;
    const Node *n = m_doc->diagram().node(m_doc->selection().first());
    if (!n || n->hidden() || n->type == "bpmn:lane" || Types::isEvent(n->type) || Types::isGateway(n->type))
        return nullptr;
    return n;
}

int Canvas::handleAt(const QPointF &p) const {
    const Node *n = resizable();
    if (!n)
        return -1;
    const double reach = 7 / m_zoom;
    const QPointF corners[] = {n->rect.topLeft(), n->rect.topRight(), n->rect.bottomRight(), n->rect.bottomLeft()};
    for (int i = 0; i < 4; ++i)
        if (std::abs(p.x() - corners[i].x()) <= reach && std::abs(p.y() - corners[i].y()) <= reach)
            return i;
    return -1;
}

const Edge *Canvas::selectedEdge() const {
    if (!m_doc || m_doc->selection().size() != 1)
        return nullptr;
    const Edge *e = m_doc->diagram().edge(m_doc->selection().first());
    return e && e->points.size() >= 2 ? e : nullptr;
}

// 0 for the start of the selected flow, 1 for its end, -1 for neither.
int Canvas::edgeEndAt(const QPointF &p) const {
    const Edge *e = selectedEdge();
    if (!e)
        return -1;
    const double reach = 9 / m_zoom;
    if (std::hypot(p.x() - e->points.last().x(), p.y() - e->points.last().y()) <= reach) return 1;
    if (std::hypot(p.x() - e->points.first().x(), p.y() - e->points.first().y()) <= reach) return 0;
    return -1;
}

// The stretch of the selected flow under the pointer, or -1.
int Canvas::segmentAt(const QPointF &p) const {
    const Edge *e = selectedEdge();
    if (!e || e->type == "bpmn:association" || e->type.startsWith("bpmn:data"))
        return -1;
    const double slack = 6 / m_zoom;
    for (int i = 0; i + 1 < e->points.size(); ++i)
        if (distanceToSegment(p, e->points[i], e->points[i + 1]) <= slack)
            return i;
    return -1;
}

const Node *Canvas::selectedLane() const {
    if (!m_doc || m_doc->selection().size() != 1)
        return nullptr;
    const Node *n = m_doc->diagram().node(m_doc->selection().first());
    return n && n->type == "bpmn:lane" && !n->hidden() ? n : nullptr;
}

bool Canvas::laneHandleAt(const QPointF &p) const {
    const Node *lane = selectedLane();
    if (!lane)
        return false;
    if (!lane->props.value("horizontal", true).toBool())
        return std::abs(p.x() - lane->rect.right()) <= 7 / m_zoom && p.y() >= lane->rect.top() && p.y() <= lane->rect.bottom();
    return std::abs(p.y() - lane->rect.bottom()) <= 7 / m_zoom && p.x() >= lane->rect.left() && p.x() <= lane->rect.right();
}

void Canvas::mousePressEvent(QMouseEvent *event) {
    forceActiveFocus();
    if (!m_doc) return;
    m_pressItem = event->position();
    m_pressScene = scene(m_pressItem);
    m_pressOffset = m_offset;
    m_dragged = false;
    m_toggle = false;
    m_pressHit.clear();

    if (event->button() == Qt::MiddleButton) {
        m_mode = Mode::Pan;
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (!m_connectFrom.isEmpty()) {
        const QString target = event->button() == Qt::LeftButton ? nodeAt(m_pressScene, true) : QString();
        const QString from = m_connectFrom;
        m_connectFrom.clear();
        emit connectingChanged();
        if (!target.isEmpty() && target != from)
            m_doc->connectNodes(from, target);
        refresh();
        return;
    }
    if (event->button() != Qt::LeftButton)
        return;

    // The rule count on a decision folds its table open and shut.
    if (const QString decision = tableMarkAt(m_pressScene); !decision.isEmpty()) {
        m_peek.clear();
        m_doc->setSelection({decision});
        m_doc->showTable(decision, !m_doc->diagram().node(decision)->props.value("expanded").toBool());
        refresh();
        return;
    }

    if (const int end = edgeEndAt(m_pressScene); end >= 0) {
        m_mode = Mode::EdgeEnd;
        m_doc->beginEdgeEnd(m_doc->selection().first(), end == 0);
        return;
    }
    if (const int segment = segmentAt(m_pressScene); segment >= 0) {
        m_mode = Mode::Segment;
        m_doc->beginSegment(m_doc->selection().first(), segment);
        return;
    }
    if (laneHandleAt(m_pressScene)) {
        m_mode = Mode::Lane;
        m_resizeStart = selectedLane()->rect;
        m_doc->beginResize(selectedLane()->id);
        return;
    }
    m_handle = handleAt(m_pressScene);
    if (m_handle >= 0) {
        m_mode = Mode::Resize;
        m_resizeStart = resizable()->rect;
        m_doc->beginResize(resizable()->id);
        emit overlayChanged();
        return;
    }
    const QString target = hit(m_pressScene);
    const bool shift = event->modifiers() & Qt::ShiftModifier;
    if (target.isEmpty()) {
        m_mode = shift ? Mode::Lasso : Mode::Pan;
        if (!shift) setCursor(Qt::ClosedHandCursor);
        return;
    }
    QStringList selection = m_doc->selection();
    if (shift) {
        if (selection.contains(target)) m_toggle = true;
        else selection << target;
    } else if (!selection.contains(target)) {
        selection = {target};
    }
    m_pressHit = target;
    m_doc->setSelection(selection);
    if (m_doc->diagram().node(target)) {
        m_mode = Mode::Move;
        m_doc->beginMove();
    }
    emit overlayChanged();
}

void Canvas::mouseMoveEvent(QMouseEvent *event) {
    if (!m_doc) return;
    m_cursor = event->position();
    const QPointF delta = event->position() - m_pressItem;
    if (!m_dragged && std::hypot(delta.x(), delta.y()) < 4)
        return;
    m_dragged = true;
    const bool free = event->modifiers() & Qt::AltModifier;
    auto snap = [&](double v) { return free ? v : std::round(v / 10) * 10; };
    if (m_mode == Mode::Pan) {
        m_fitMode = 0;
        m_offset = m_pressOffset + delta;
        emit viewChanged();
        refresh();
    } else if (m_mode == Mode::Move) {
        m_doc->moveBy(QPointF(snap(delta.x() / m_zoom), snap(delta.y() / m_zoom)));
    } else if (m_mode == Mode::Resize) {
        const QPointF d(snap(delta.x() / m_zoom), snap(delta.y() / m_zoom));
        QRectF r = m_resizeStart;
        if (m_handle == 0 || m_handle == 3) r.setLeft(std::min(r.left() + d.x(), r.right() - 40));
        else r.setRight(std::max(r.right() + d.x(), r.left() + 40));
        if (m_handle == 0 || m_handle == 1) r.setTop(std::min(r.top() + d.y(), r.bottom() - 30));
        else r.setBottom(std::max(r.bottom() + d.y(), r.top() + 30));
        m_doc->resizeTo(r);
    } else if (m_mode == Mode::Segment) {
        m_doc->dragSegment(scene(event->position()), !free);
    } else if (m_mode == Mode::Lane) {
        const Node *lane = selectedLane();
        const bool rows = !lane || lane->props.value("horizontal", true).toBool();
        m_doc->resizeLane(m_doc->selection().value(0), rows ? m_resizeStart.height() + snap(delta.y() / m_zoom)
                                                            : m_resizeStart.width() + snap(delta.x() / m_zoom));
    } else if (m_mode == Mode::EdgeEnd) {
        const QPointF p = scene(event->position());
        m_doc->dragEdgeEnd(p, nodeAt(p, true), 12 / m_zoom);
    } else if (m_mode == Mode::Lasso) {
        update();
    }
}

void Canvas::mouseReleaseEvent(QMouseEvent *event) {
    if (!m_doc) return;
    const Mode mode = m_mode;
    m_mode = Mode::Idle;
    unsetCursor();
    if (mode == Mode::Move) {
        m_doc->endMove();
        if (!m_dragged && m_toggle) {
            QStringList selection = m_doc->selection();
            selection.removeAll(m_pressHit);
            m_doc->setSelection(selection);
        }
    } else if (mode == Mode::EdgeEnd) {
        m_doc->endEdgeEnd();
    } else if (mode == Mode::Segment) {
        m_doc->endSegment();
    } else if (mode == Mode::Lane) {
        m_doc->beginResize(QString());
    } else if (mode == Mode::Pan && !m_dragged && event->button() == Qt::LeftButton) {
        m_doc->clearSelection();
    } else if (mode == Mode::Lasso && m_dragged) {
        const QRectF box = QRectF(m_pressScene, scene(event->position())).normalized();
        QStringList ids = m_doc->selection();
        for (const auto &n : m_doc->diagram().nodes)
            if (!n.hidden() && !Types::isContainer(n.type) && box.contains(n.rect) && !ids.contains(n.id))
                ids << n.id;
        m_doc->setSelection(ids);
    } else if (m_toggle && !m_dragged) {
        QStringList selection = m_doc->selection();
        selection.removeAll(m_pressHit);
        m_doc->setSelection(selection);
    }
    refresh();
}

void Canvas::mouseDoubleClickEvent(QMouseEvent *event) {
    // A double click on a shape that leads to a file goes there: the tab
    // on its corner promises as much. Its name is changed with F2.
    if (m_doc && event->button() == Qt::LeftButton) {
        const Node *n = m_doc->diagram().node(nodeAt(scene(event->position()), true));
        if (n && !n->props.value("link").toString().isEmpty()) {
            m_mode = Mode::Idle;
            m_doc->endMove();
            m_doc->setSelection({n->id});
            emit linkRequested(n->props.value("link").toString());
            return;
        }
    }
    if (!m_doc || event->button() != Qt::LeftButton) return;
    const QString target = hit(scene(event->position()));
    if (target.isEmpty()) return;
    m_mode = Mode::Idle;
    m_doc->endMove();
    m_doc->setSelection({target});
    emit editRequested(target);
}

void Canvas::hoverMoveEvent(QHoverEvent *event) {
    m_cursor = event->position();
    m_hovered = true;
    if (!m_doc) return;
    const QPointF p = scene(m_cursor);
    const QString peek = m_connectFrom.isEmpty() ? tableMarkAt(p) : QString();
    if (peek != m_peek) {
        m_peek = peek;
        update();
    }
    if (!peek.isEmpty()) {
        setCursor(Qt::PointingHandCursor);
        return;
    }
    const QString now = m_connectFrom.isEmpty() ? hit(p) : nodeAt(p, true);
    const int handle = handleAt(p);
    const int segment = edgeEndAt(p) >= 0 ? -1 : segmentAt(p);
    if (edgeEndAt(p) >= 0) setCursor(Qt::SizeAllCursor);
    else if (segment >= 0) {
        const Edge *e = selectedEdge();
        setCursor(std::abs(e->points[segment].y() - e->points[segment + 1].y()) < 0.5 ? Qt::SizeVerCursor : Qt::SizeHorCursor);
    } else if (laneHandleAt(p)) setCursor(selectedLane()->props.value("horizontal", true).toBool() ? Qt::SizeVerCursor : Qt::SizeHorCursor);
    else if (handle >= 0) setCursor(handle % 2 == 0 ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor);
    else if (!m_connectFrom.isEmpty()) setCursor(Qt::CrossCursor);
    else if (!now.isEmpty()) setCursor(Qt::PointingHandCursor);
    else unsetCursor();
    if (now != m_hover || !m_connectFrom.isEmpty()) {
        m_hover = now;
        update();
        emit hoverChanged();
    }
}

void Canvas::setSearch(const QString &search) {
    if (search == m_search)
        return;
    m_search = search;
    m_hitRevision = -1;
    emit searchChanged();
    emit hitsChanged();
    update();
}

QStringList Canvas::hits() const {
    if (!m_doc || m_search.trimmed().isEmpty())
        return {};
    if (m_hitRevision != m_doc->revision()) {
        m_hits = m_doc->diagram().find(m_search);
        m_hitRevision = m_doc->revision();
    }
    return m_hits;
}

QVariantMap Canvas::hoverDetails() const {
    if (!m_doc || m_hover.isEmpty() || m_mode != Mode::Idle || !m_connectFrom.isEmpty())
        return {};
    const Node *n = m_doc->diagram().node(m_hover);
    const Edge *e = n ? nullptr : m_doc->diagram().edge(m_hover);
    const QVariantMap props = n ? n->props : e ? e->props : QVariantMap();
    const QString link = props.value("link").toString();
    if (!Types::hasDetails(props) && link.isEmpty())
        return {};
    return {{"link", link}, {"notes", props.value("notes").toString().trimmed()}, {"data", props.value("data").toString().trimmed()},
            {"labels", Types::labelsOf(props)}, {"x", m_cursor.x()}, {"y", m_cursor.y()}};
}

void Canvas::hoverLeaveEvent(QHoverEvent *) {
    m_hovered = false;
    m_peek.clear();
    m_hover.clear();
    emit hoverChanged();
    update();
}

void Canvas::wheelEvent(QWheelEvent *event) {
    // Two fingers on a touchpad pan; a wheel, or Ctrl with either, zooms.
    const bool touchpad = event->phase() != Qt::NoScrollPhase;
    if (touchpad && !(event->modifiers() & Qt::ControlModifier)) {
        m_fitMode = 0;
        m_offset += event->pixelDelta().isNull() ? QPointF(event->angleDelta()) / 4 : QPointF(event->pixelDelta());
        emit viewChanged();
        refresh();
    } else {
        const double steps = event->angleDelta().y() / 120.0;
        zoomAt(std::pow(1.18, steps), event->position().x(), event->position().y());
    }
    event->accept();
}

void Canvas::paint(QPainter *p) {
    const Style style = m_dark ? Style::darkStyle(m_accent) : Style::lightStyle(m_accent);
    p->fillRect(boundingRect(), style.background);
    if (!m_doc)
        return;
    p->setRenderHint(QPainter::Antialiasing, true);

    // A dot grid, only while it is coarse enough to be calm.
    const double step = 20 * m_zoom;
    if (step >= 12) {
        QColor dot = style.muted;
        dot.setAlphaF(m_dark ? 0.22 : 0.3);
        p->setPen(QPen(dot, 1.4));
        QVector<QPointF> dots;
        for (double x = std::fmod(m_offset.x(), step); x < width(); x += step)
            for (double y = std::fmod(m_offset.y(), step); y < height(); y += step)
                dots << QPointF(x, y);
        p->drawPoints(dots.constData(), dots.size());
    }

    p->save();
    p->translate(m_offset);
    p->scale(m_zoom, m_zoom);
    const Diagram &d = m_doc->diagram();
    if (m_search.trimmed().isEmpty()) {
        Render::paint(*p, d, style);
    } else {
        const QStringList found = hits();
        const QSet<QString> set(found.begin(), found.end());
        Render::paint(*p, d, style, &set);
    }

    const QColor accent = m_dark ? m_accent : m_accent.darker(130);
    auto outline = [&](const QString &id, double width, double alpha) {
        QColor c = accent;
        c.setAlphaF(alpha);
        QPen pen(c, width);
        pen.setCosmetic(true);
        pen.setJoinStyle(Qt::RoundJoin);
        p->setPen(pen);
        p->setBrush(Qt::NoBrush);
        if (const Node *n = d.node(id)) {
            const double m = 5 / std::max(m_zoom, 0.4);
            p->drawRoundedRect(n->rect.adjusted(-m, -m, m, m), 6, 6);
        } else if (const Edge *e = d.edge(id)) {
            pen.setWidthF(width + 1.5);
            p->setPen(pen);
            p->drawPath(Render::edgePath(*e));
        }
    };
    if (!m_hover.isEmpty() && !m_doc->selection().contains(m_hover))
        outline(m_hover, 1.2, 0.55);
    for (const QString &id : m_doc->selection())
        outline(id, 1.8, 1);

    if (const Node *n = resizable(); n && m_mode != Mode::Move) {
        const double h = 4 / m_zoom;
        QPen pen(accent, 1.5);
        pen.setCosmetic(true);
        p->setPen(pen);
        p->setBrush(style.background);
        for (const QPointF &c : {n->rect.topLeft(), n->rect.topRight(), n->rect.bottomRight(), n->rect.bottomLeft()})
            p->drawRect(QRectF(c.x() - h, c.y() - h, 2 * h, 2 * h));
    }
    // The four connection points of a shape, shown where a flow can dock:
    // on both ends of the selected flow, and on the target while connecting.
    auto drawPorts = [&](const Node *n) {
        if (!n || n->hidden() || Types::isContainer(n->type)) return;
        QPen pen(accent, 1.4);
        pen.setCosmetic(true);
        p->setPen(pen);
        p->setBrush(style.background);
        const double r = 3.6 / m_zoom;
        for (const QPointF &port : Router::ports(*n))
            p->drawEllipse(port, r, r);
    };
    if (const Edge *e = selectedEdge()) {
        drawPorts(d.node(e->source));
        drawPorts(d.node(e->target));
        QPen pen(style.background, 1.5);
        pen.setCosmetic(true);
        p->setPen(pen);
        p->setBrush(accent);
        const double r = 5.5 / m_zoom;
        p->drawEllipse(e->points.first(), r, r);
        p->drawEllipse(e->points.last(), r, r);
        // A small bar on every stretch that can be dragged sideways.
        if (e->type != "bpmn:association" && !e->type.startsWith("bpmn:data")) {
            p->setBrush(style.background);
            QPen bar(accent, 1.4);
            bar.setCosmetic(true);
            p->setPen(bar);
            for (int i = 0; i + 1 < e->points.size(); ++i) {
                const QLineF part(e->points[i], e->points[i + 1]);
                if (part.length() < 28 / m_zoom) continue;
                const bool flat = std::abs(part.dy()) < 0.5;
                const double w = (flat ? 7 : 2.5) / m_zoom, hgt = (flat ? 2.5 : 7) / m_zoom;
                p->drawRoundedRect(QRectF(part.center().x() - w, part.center().y() - hgt, 2 * w, 2 * hgt), 2 / m_zoom, 2 / m_zoom);
            }
        }
    }
    if (const Node *lane = selectedLane(); lane && m_mode != Mode::Move) {
        QPen pen(accent, 1.5);
        pen.setCosmetic(true);
        p->setPen(pen);
        p->setBrush(style.background);
        const double w = 14 / m_zoom, hgt = 3.5 / m_zoom;
        if (lane->props.value("horizontal", true).toBool())
            p->drawRoundedRect(QRectF(lane->rect.center().x() - w, lane->rect.bottom() - hgt, 2 * w, 2 * hgt), 2 / m_zoom, 2 / m_zoom);
        else
            p->drawRoundedRect(QRectF(lane->rect.right() - hgt, lane->rect.center().y() - w, 2 * hgt, 2 * w), 2 / m_zoom, 2 / m_zoom);
    }
    if (!m_connectFrom.isEmpty()) {
        drawPorts(d.node(m_connectFrom));
        if (m_hover != m_connectFrom) drawPorts(d.node(m_hover));
    }
    if (const Node *from = d.node(m_connectFrom)) {
        QPen pen(accent, 1.8, Qt::DashLine);
        pen.setCosmetic(true);
        p->setPen(pen);
        p->drawLine(from->rect.center(), scene(m_cursor));
    }
    if (m_mode == Mode::Lasso && m_dragged) {
        QColor fill = accent;
        fill.setAlphaF(0.12);
        QPen pen(accent, 1);
        pen.setCosmetic(true);
        p->setPen(pen);
        p->setBrush(fill);
        p->drawRect(QRectF(m_pressScene, scene(m_cursor)).normalized());
    }
    p->restore();

    // The rules of the decision under the pointer, at reading size whatever
    // the zoom, and kept inside the view.
    const Node *peeked = m_peek.isEmpty() ? nullptr : d.node(m_peek);
    if (peeked && !peeked->props.value("expanded").toBool()) {
        const QVariantMap table = peeked->props.value("table").toMap();
        const QSizeF size = Render::tableSize(table);
        const QRectF mark = Render::tableMark(*peeked);
        // Under the shape, so its name stays readable above the rules.
        const QPointF below(m_offset.x() + mark.center().x() * m_zoom, m_offset.y() + peeked->rect.bottom() * m_zoom + 14);
        QPointF at(below.x() - size.width() / 2, below.y());
        at.setX(std::max(8.0, std::min(at.x(), width() - size.width() - 8)));
        if (at.y() + size.height() > height() - 8)
            at.setY(std::max(8.0, m_offset.y() + mark.top() * m_zoom - 10 - size.height()));
        p->setPen(QPen(style.accent, 1));
        p->setBrush(style.surface);
        p->drawRoundedRect(QRectF(at, size).adjusted(-6, -6, 6, 6), 4, 4);
        Render::paintTable(*p, at, table, style);
    }
}

QString Canvas::tableMarkAt(const QPointF &point) const {
    if (!m_doc)
        return {};
    // A little slack around the tab; it is small at low zoom.
    const double slack = std::max(3.0, 5 / m_zoom);
    for (const auto &n : m_doc->diagram().nodes) {
        const QRectF mark = n.hidden() ? QRectF() : Render::tableMark(n);
        if (!mark.isEmpty() && mark.adjusted(-slack, -slack, slack, slack).contains(point))
            return n.id;
    }
    return {};
}

void ShapeIcon::paint(QPainter *p) {
    const TypeInfo *info = Types::info(m_type);
    if (!info || info->edge)
        return;
    Diagram d;
    Node n;
    n.type = m_type;
    // Pools and lanes are far wider than a button; a short piece stands in.
    QSizeF size(info->w, info->h);
    if (Types::isContainer(m_type)) size = QSizeF(150, m_type == "bpmn:lane" ? 70 : 96);
    if (Types::isGroup(m_type)) size = QSizeF(140, 96);
    if (m_type == "bpmn:textAnnotation") { size = QSizeF(70, 40); n.name = "Abc"; }
    if (m_type == "bpmn:sticker") { size = QSizeF(62, 50); Types::normalize(n.type, n.props); }
    // Smaller than life, so the markers that tell activities apart show.
    if (Types::isActivity(m_type)) size = QSizeF(58, 42);
    if (m_type == "bpmn:choreographyTask") size = QSizeF(70, 62);
    n.rect = QRectF(QPointF(0, 0), size);
    if (m_type == "bpmn:subProcess" || m_type == "bpmn:transaction" || m_type == "bpmn:adHocSubProcess")
        n.props["collapsed"] = true;
    const double scale = std::min((width() - 4) / size.width(), (height() - 4) / size.height());
    p->setRenderHint(QPainter::Antialiasing, true);
    p->translate((width() - size.width() * scale) / 2, (height() - size.height() * scale) / 2);
    p->scale(scale, scale);
    const Style style = m_dark ? Style::darkStyle(m_accent) : Style::lightStyle(m_accent);
    Render::paintNode(*p, d, n, style);
}
