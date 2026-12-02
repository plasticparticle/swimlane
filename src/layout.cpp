#include "layout.h"

#include <QHash>
#include <QLineF>
#include <QSet>
#include <algorithm>
#include <climits>
#include <cmath>
#include <functional>
#include <QMap>

#include "renderer.h"
#include "router.h"

namespace {

const double kGap = 60, kRealRow = 120, kThinRow = 40, kHeader = 30, kPad = 40, kPoolGap = 60;

void simplify(QVector<QPointF> &pts) {
    QVector<QPointF> out;
    for (const auto &p : pts) {
        if (!out.isEmpty() && std::abs(out.last().x() - p.x()) < 0.5 && std::abs(out.last().y() - p.y()) < 0.5)
            continue;
        while (out.size() >= 2) {
            const QPointF a = out[out.size() - 2], b = out.last();
            const bool sameX = std::abs(a.x() - b.x()) < 0.5 && std::abs(b.x() - p.x()) < 0.5;
            const bool sameY = std::abs(a.y() - b.y()) < 0.5 && std::abs(b.y() - p.y()) < 0.5;
            if (!sameX && !sameY)
                break;
            out.removeLast();
        }
        out << p;
    }
    pts = out;
}

struct Link {
    int u, v, edge;
    bool direct;
    bool rev = false;
    QVector<int> layers;
    int lane = 0, row = -1;
};

quint64 cell(int lane, int layer, int row) {
    return (quint64(lane) << 40) | (quint64(layer) << 20) | quint64(row);
}

// One pool: a layered left-to-right drawing with lanes as bands. Returns the
// rectangle the pool takes, starting at `origin`.
QRectF layoutPool(Diagram &d, int participant, const QVector<int> &members, const QVector<int> &memberLane,
                  const QVector<int> &leafLanes, const QVector<int> &leafDepth, const QVector<int> &innerLanes,
                  const QHash<QString, QString> &alias, const QPointF &origin, QSet<QString> &routed) {
    const int n = members.size();
    QHash<QString, int> local;
    for (int i = 0; i < n; ++i)
        local[d.nodes[members[i]].id] = i;
    auto resolve = [&](const QString &id) {
        if (local.contains(id)) return local.value(id);
        return local.value(alias.value(id), -1);
    };

    QVector<Link> links;
    for (int ei = 0; ei < d.edges.size(); ++ei) {
        const Edge &e = d.edges[ei];
        if (Types::isAuxEdge(e.type))
            continue;
        const int u = resolve(e.source), v = resolve(e.target);
        if (u < 0 || v < 0 || u == v)
            continue;
        links << Link{u, v, ei, local.contains(e.source) && local.contains(e.target), false, {}, 0, -1};
    }

    // Edges that close a loop are turned around for layering, and drawn
    // backwards through a channel of their own afterwards.
    QVector<QVector<int>> adj(n);
    QVector<int> indeg(n, 0);
    for (int li = 0; li < links.size(); ++li) {
        adj[links[li].u] << li;
        ++indeg[links[li].v];
    }
    QVector<int> state(n, 0), roots;
    for (int i = 0; i < n; ++i) if (indeg[i] == 0) roots << i;
    for (int i = 0; i < n; ++i) if (indeg[i] != 0) roots << i;
    for (int r : roots) {
        if (state[r]) continue;
        QVector<int> stackNode{r}, stackNext{0};
        state[r] = 1;
        while (!stackNode.isEmpty()) {
            const int v = stackNode.last();
            if (stackNext.last() < adj[v].size()) {
                Link &link = links[adj[v][stackNext.last()++]];
                if (state[link.v] == 1) link.rev = true;
                else if (state[link.v] == 0) {
                    state[link.v] = 1;
                    stackNode << link.v;
                    stackNext << 0;
                }
            } else {
                state[v] = 2;
                stackNode.removeLast();
                stackNext.removeLast();
            }
        }
    }

    QVector<QVector<int>> succ(n), pred(n);
    QVector<int> deg(n, 0), layer(n, 0);
    for (const auto &l : links) {
        const int a = l.rev ? l.v : l.u, b = l.rev ? l.u : l.v;
        succ[a] << b;
        pred[b] << a;
        ++deg[b];
    }
    QVector<int> queue;
    for (int i = 0; i < n; ++i) if (deg[i] == 0) queue << i;
    for (int qi = 0; qi < queue.size(); ++qi) {
        const int a = queue[qi];
        for (int b : succ[a]) {
            layer[b] = std::max(layer[b], layer[a] + 1);
            if (--deg[b] == 0) queue << b;
        }
    }
    // A source sits right before what it leads to, not at the far left.
    QHash<int, int> loose;
    for (int i = 0; i < n; ++i) {
        if (!pred[i].isEmpty())
            continue;
        if (succ[i].isEmpty()) {
            layer[i] = loose[memberLane[i]]++;
            continue;
        }
        int m = INT_MAX;
        for (int b : succ[i]) m = std::min(m, layer[b]);
        layer[i] = std::max(0, m - 1);
    }
    int layerCount = 1;
    for (int i = 0; i < n; ++i) layerCount = std::max(layerCount, layer[i] + 1);

    QSet<quint64> taken;
    QVector<int> row(n, -1);
    for (int L = 0; L < layerCount; ++L) {
        QVector<QPair<int, int>> wanted;
        for (int i = 0; i < n; ++i) {
            if (layer[i] != L) continue;
            int want = INT_MAX;
            for (int a : pred[i])
                if (memberLane[a] == memberLane[i] && row[a] >= 0)
                    want = std::min(want, row[a]);
            wanted << qMakePair(want == INT_MAX ? 0 : want, i);
        }
        std::sort(wanted.begin(), wanted.end());
        for (const auto &w : wanted) {
            int r = w.first;
            while (taken.contains(cell(memberLane[w.second], L, r))) ++r;
            taken.insert(cell(memberLane[w.second], L, r));
            row[w.second] = r;
        }
    }

    for (int pass = 0; pass < 2; ++pass) {
        for (auto &l : links) {
            if (l.rev != (pass == 1))
                continue;
            if (l.rev) {
                for (int L = layer[l.u]; L >= layer[l.v]; --L) l.layers << L;
                l.lane = memberLane[l.v];
            } else {
                for (int L = layer[l.u] + 1; L < layer[l.v]; ++L) l.layers << L;
                l.lane = memberLane[l.u];
            }
            if (l.layers.isEmpty())
                continue;
            int r = 0;
            auto blocked = [&](int candidate) {
                for (int L : l.layers)
                    if (taken.contains(cell(l.lane, L, candidate)))
                        return true;
                return false;
            };
            while (blocked(r)) ++r;
            for (int L : l.layers) taken.insert(cell(l.lane, L, r));
            l.row = r;
        }
    }

    const int laneCount = std::max<int>(1, leafLanes.size());
    QVector<QVector<double>> rowH(laneCount);
    auto need = [&](int lane, int r) {
        while (rowH[lane].size() <= r) rowH[lane] << kThinRow;
    };
    for (int lane = 0; lane < laneCount; ++lane) need(lane, 0);
    for (int i = 0; i < n; ++i) {
        need(memberLane[i], row[i]);
        rowH[memberLane[i]][row[i]] = std::max({rowH[memberLane[i]][row[i]], kRealRow, d.nodes[members[i]].rect.height() + 40});
    }
    for (const auto &l : links)
        if (l.row >= 0) need(l.lane, l.row);
    // An empty lane still gets a full-height band.
    for (int lane = 0; lane < laneCount; ++lane)
        if (rowH[lane].size() == 1) rowH[lane][0] = std::max(rowH[lane][0], kRealRow);

    QVector<double> colW(layerCount, 100), colLeft(layerCount, 0);
    for (int i = 0; i < n; ++i)
        colW[layer[i]] = std::max(colW[layer[i]], d.nodes[members[i]].rect.width());
    int maxDepth = 0;
    for (int depth : leafDepth) maxDepth = std::max(maxDepth, depth);
    const double poolHeader = participant >= 0 ? kHeader : 0;
    const double headerLeft = poolHeader + kHeader * maxDepth;
    double x = origin.x() + headerLeft + kPad;
    for (int L = 0; L < layerCount; ++L) {
        colLeft[L] = x;
        x += colW[L] + kGap;
    }
    const double totalW = x - kGap + kPad - origin.x();

    QVector<double> laneTop(laneCount);
    QVector<QVector<double>> rowMid(laneCount);
    double y = origin.y();
    for (int lane = 0; lane < laneCount; ++lane) {
        laneTop[lane] = y;
        for (double h : rowH[lane]) {
            rowMid[lane] << y + h / 2;
            y += h;
        }
    }
    const double totalH = y - origin.y();

    for (int i = 0; i < n; ++i) {
        Node &node = d.nodes[members[i]];
        const QPointF c(colLeft[layer[i]] + colW[layer[i]] / 2, rowMid[memberLane[i]][row[i]]);
        node.rect.moveCenter(c);
    }
    for (int k = 0; k < leafLanes.size(); ++k) {
        const double left = origin.x() + poolHeader + (leafDepth[k] - 1) * kHeader;
        const double bottom = k + 1 < leafLanes.size() ? laneTop[k + 1] : origin.y() + totalH;
        d.nodes[leafLanes[k]].rect = QRectF(left, laneTop[k], origin.x() + totalW - left, bottom - laneTop[k]);
    }
    // Lanes that hold lanes wrap their children; deepest first.
    for (int k = innerLanes.size() - 1; k >= 0; --k) {
        Node &lane = d.nodes[innerLanes[k]];
        QRectF r;
        for (const auto &child : d.nodes)
            if (child.type == "bpmn:lane" && child.parent == lane.id)
                r = r.isNull() ? child.rect : r.united(child.rect);
        if (!r.isNull())
            lane.rect = r.adjusted(-kHeader, 0, 0, 0);
    }
    const QRectF poolRect(origin.x(), origin.y(), totalW, totalH);
    if (participant >= 0)
        d.nodes[participant].rect = poolRect;

    auto gapAfter = [&](int L) { return colLeft[L] + colW[L] + kGap / 2; };
    auto colMid = [&](int L) { return colLeft[L] + colW[L] / 2; };
    QVector<int> exits(n, 0);
    for (const auto &l : links) {
        if (!l.direct)
            continue;
        Edge &e = d.edges[l.edge];
        const QRectF S = d.nodes[members[l.u]].rect, T = d.nodes[members[l.v]].rect;
        QVector<QPointF> pts;
        if (l.rev) {
            const double channel = rowMid[l.lane][l.row];
            const double gx1 = gapAfter(layer[l.u]);
            const double gx2 = colLeft[layer[l.v]] - kGap / 2;
            pts << QPointF(S.right(), S.center().y()) << QPointF(gx1, S.center().y()) << QPointF(gx1, channel)
                << QPointF(gx2, channel) << QPointF(gx2, T.center().y()) << QPointF(T.left(), T.center().y());
        } else {
            QVector<QPointF> way;
            for (int L : l.layers) way << QPointF(colMid(L), rowMid[l.lane][l.row]);
            way << QPointF(T.left(), T.center().y());
            QPointF cur(S.right(), S.center().y());
            int curLayer = layer[l.u];
            const double firstY = way.first().y();
            bool vertical = Types::isDecision(d.nodes[members[l.u]].type) && std::abs(firstY - cur.y()) > 1;
            if (vertical) {
                // A branch leaves a gateway through its tip, unless a
                // neighbour in the same column stands in the way.
                const double lo = std::min(firstY, cur.y()), hi = std::max(firstY, cur.y());
                for (int i = 0; i < n && vertical; ++i) {
                    const double cy = d.nodes[members[i]].rect.center().y();
                    if (i != l.u && layer[i] == layer[l.u] && cy > lo - 1 && cy < hi + 1)
                        vertical = false;
                }
            }
            if (vertical) {
                const bool down = firstY > cur.y();
                exits[l.u] |= down ? 2 : 1;
                pts << QPointF(S.center().x(), down ? S.bottom() : S.top());
                cur = QPointF(S.center().x(), firstY);
                pts << cur;
            } else {
                pts << cur;
            }
            for (int i = 0; i < way.size(); ++i) {
                if (std::abs(way[i].y() - cur.y()) > 0.5) {
                    const double gx = gapAfter(curLayer);
                    pts << QPointF(gx, cur.y()) << QPointF(gx, way[i].y());
                }
                pts << way[i];
                cur = way[i];
                if (i < l.layers.size()) curLayer = l.layers[i];
            }
        }
        simplify(pts);
        e.points = pts;
        routed.insert(e.id);
    }
    for (int i = 0; i < n; ++i) {
        Node &node = d.nodes[members[i]];
        if (exits[i] == 2) node.props["labelPos"] = "top";
        else node.props.remove("labelPos");
    }
    return poolRect;
}

}

namespace Layout {

double annotationHeight(const QString &text, double width) {
    return std::max(30.0, Render::measure(text, width - 16, 12).height() + 14);
}

void resizeInPlace(Diagram &d, const QString &id, const QSizeF &size) {
    Node *n = d.node(id);
    if (!n)
        return;
    const QRectF old = n->rect;
    n->rect = QRectF(old.topLeft(), QSizeF(std::ceil(size.width()), std::ceil(size.height())));
    QSet<QString> moved{id};
    const QRectF claim = n->rect.adjusted(0, 0, 30, 30);
    for (auto &other : d.nodes) {
        if (other.id == id || other.hidden() || other.parent != n->parent || Types::isContainer(other.type) || !claim.intersects(other.rect))
            continue;
        // What stood beside it goes further right, what stood below, down.
        const bool beside = other.rect.center().y() < old.bottom() && other.rect.left() >= old.center().x();
        const QPointF by = beside ? QPointF(claim.right() - other.rect.left(), 0) : QPointF(0, claim.bottom() - other.rect.top());
        const QPointF step(std::ceil(by.x() / 10) * 10, std::ceil(by.y() / 10) * 10);
        other.rect.translate(step);
        moved << other.id;
        for (const QString &below : d.descendants(other.id))
            if (Node *inner = d.node(below)) { inner->rect.translate(step); moved << below; }
    }
    for (auto &e : d.edges)
        if (moved.contains(e.source) || moved.contains(e.target))
            routeEdge(d, e);
}

void routeEdge(Diagram &d, Edge &e) {
    const qsizetype index = &e - d.edges.constData();
    if (index >= 0 && index < d.edges.size())
        Router::route(d, {int(index)});
}

void routeEdges(Diagram &d, const QVector<int> &edges) {
    Router::route(d, edges);
}

// Makes a pool or lane taller and moves everything beneath it down, so a
// new step never ends up outside the lane it belongs to.
void growDown(Diagram &d, const QString &containerId, double amount) {
    const double line = d.node(containerId)->rect.bottom();
    QSet<QString> above;
    for (const Node *up = d.node(containerId); up; up = d.node(up->parent))
        above.insert(up->id);
    QSet<QString> shifted;
    for (auto &n : d.nodes) {
        if (above.contains(n.id)) {
            n.rect.setBottom(n.rect.bottom() + amount);
        } else if (n.rect.top() >= line - 0.5) {
            n.rect.translate(0, amount);
            shifted.insert(n.id);
        }
    }
    for (auto &e : d.edges) {
        const bool s = shifted.contains(e.source), t = shifted.contains(e.target);
        if (s && t)
            for (auto &p : e.points) p.ry() += amount;
        else if (s || t)
            routeEdge(d, e);
    }
}

void placeNew(Diagram &d, const QStringList &ids) {
    QSet<QString> pending(ids.begin(), ids.end());
    QRectF all;
    for (const auto &n : d.nodes)
        if (!n.hidden() && !pending.contains(n.id))
            all = all.isNull() ? n.rect : all.united(n.rect);
    for (const QString &id : ids) {
        Node *n = d.node(id);
        if (!n) continue;
        if (const TypeInfo *info = Types::info(n->type); info && (n->rect.width() <= 0 || n->rect.height() <= 0))
            n->rect.setSize(QSizeF(info->w, info->h));
        const Node *before = nullptr, *after = nullptr;
        for (const auto &e : d.edges) {
            if (e.target == id && !pending.contains(e.source) && !before) before = d.node(e.source);
            if (e.source == id && !pending.contains(e.target) && !after) after = d.node(e.target);
        }
        const Node *parent = d.node(n->parent);
        QPointF c;
        if (before && !before->hidden()) c = QPointF(before->rect.right() + kGap + n->rect.width() / 2, before->rect.center().y());
        else if (after && !after->hidden()) c = QPointF(after->rect.left() - kGap - n->rect.width() / 2, after->rect.center().y());
        else if (parent) c = QPointF(parent->rect.left() + kHeader + kPad + n->rect.width() / 2, parent->rect.center().y());
        else c = all.isNull() ? QPointF(200, 200) : QPointF(all.left() + n->rect.width() / 2, all.bottom() + 80);
        // A named lane wins over the neighbour's row.
        if (parent && Types::isContainer(parent->type) && !parent->rect.contains(c))
            c.setY(parent->rect.center().y());
        n->rect.moveCenter(c);
        for (int guard = 0; guard < 60; ++guard) {
            bool clash = false;
            for (const auto &o : d.nodes) {
                if (o.id == id || o.hidden() || pending.contains(o.id) || Types::isContainer(o.type) || Types::isGroup(o.type)
                    || (Types::isSubProcess(o.type) && !o.props.value("collapsed").toBool() && o.id == n->parent))
                    continue;
                if (o.rect.adjusted(-15, -15, 15, 15).intersects(n->rect)) {
                    clash = true;
                    break;
                }
            }
            if (!clash) break;
            n->rect.translate(0, 100);
            if (parent && Types::isContainer(parent->type) && n->rect.bottom() + 20 > parent->rect.bottom())
                break;
        }
        if (parent && Types::isContainer(parent->type) && parent->rect.contains(n->rect.center().x(), parent->rect.center().y())
            && n->rect.bottom() + 20 > parent->rect.bottom()) {
            // The step itself keeps its place while what lies below moves.
            const QRectF spot = n->rect;
            growDown(d, parent->id, spot.bottom() + 20 - parent->rect.bottom());
            n->rect = spot;
        }
        pending.remove(id);
        all = all.isNull() ? n->rect : all.united(n->rect);
    }
    QVector<int> touched;
    for (int i = 0; i < d.edges.size(); ++i)
        if (ids.contains(d.edges[i].source) || ids.contains(d.edges[i].target))
            touched << i;
    Router::route(d, touched);
}

// Shapes stay where they are; every flow is drawn afresh. Short flows go
// first and get the direct ways, messages between pools come last.
void openSubProcess(Diagram &d, const QString &id) {
    Node *host = d.node(id);
    if (!host || !Types::isSubProcess(host->type))
        return;
    host->props.remove("collapsed");
    QVector<int> inside, attached;
    for (int i = 0; i < d.nodes.size(); ++i) {
        Node &n = d.nodes[i];
        if (n.parent != id)
            continue;
        n.props.remove("hidden");
        // What is nested deeper stays closed until it is opened itself.
        if (Types::isSubProcess(n.type)) n.props["collapsed"] = true;
        const TypeInfo *info = Types::info(n.type);
        const bool placed = n.rect.width() > 0;
        if (!placed || Types::isSubProcess(n.type)) n.rect.setSize(info ? QSizeF(info->w, info->h) : QSizeF(100, 80));
        (n.type == "bpmn:boundaryEvent" ? attached : inside) << i;
    }
    const QRectF old = d.node(id)->rect;
    // Left to right in the order of the flow: each step one column after
    // the latest step that leads to it.
    QHash<QString, int> column;
    for (int i : inside) column[d.nodes[i].id] = 0;
    for (int round = 0; round < inside.size(); ++round) {
        bool changed = false;
        for (const auto &e : d.edges) {
            if (Types::isAuxEdge(e.type) || !column.contains(e.source) || !column.contains(e.target) || e.source == e.target)
                continue;
            if (column[e.target] < column[e.source] + 1 && column[e.source] + 1 < inside.size()) {
                column[e.target] = column[e.source] + 1;
                changed = true;
            }
        }
        if (!changed) break;
    }
    int columns = 0;
    for (int c : column) columns = std::max(columns, c + 1);
    QVector<double> width(columns, 0), height(columns, 0);
    for (int i : inside) {
        const int c = column[d.nodes[i].id];
        width[c] = std::max(width[c], d.nodes[i].rect.width());
        height[c] += d.nodes[i].rect.height() + 30;
    }
    double tallest = 0;
    for (double h : height) tallest = std::max(tallest, h - 30);
    double x = old.left() + 40;
    for (int c = 0; c < columns; ++c) {
        double y = old.top() + 50 + (tallest - (height[c] - 30)) / 2;
        for (int i : inside) {
            Node &n = d.nodes[i];
            if (column[n.id] != c) continue;
            n.rect.moveTopLeft(QPointF(x + (width[c] - n.rect.width()) / 2, y));
            y += n.rect.height() + 30;
        }
        x += width[c] + 50;
    }
    QHash<QString, int> perHost;
    for (int i : attached) {
        Node &n = d.nodes[i];
        if (const Node *on = d.node(n.props.value("attachedTo").toString()))
            n.rect.moveCenter(QPointF(on->rect.left() + 30 + perHost[on->id]++ * 44, on->rect.bottom()));
    }
    const QSizeF size(std::max(220.0, x - 50 + 40 - old.left()), std::max(140.0, tallest + 50 + 40));
    const double dx = size.width() - old.width();
    d.node(id)->rect.setSize(size);

    // Make room: what stood to the right moves over, frames grow.
    QSet<QString> keep{id};
    for (const QString &in : d.descendants(id)) keep.insert(in);
    QSet<QString> frames;
    for (const Node *up = d.node(d.node(id)->parent); up; up = d.node(up->parent)) frames.insert(up->id);
    if (dx > 0) {
        for (auto &n : d.nodes) {
            if (keep.contains(n.id)) continue;
            if (Types::isContainer(n.type)) {
                if (n.rect.right() >= old.right()) n.rect.setRight(n.rect.right() + dx);
            } else if (n.rect.left() >= old.right() - 0.5) {
                n.rect.translate(dx, 0);
            }
        }
    }
    const Node *frame = d.node(d.node(id)->parent);
    if (frame && d.node(id)->rect.bottom() + 20 > frame->rect.bottom()) {
        // The frame grows around the sub-process; its inside, which may
        // already reach below the old frame, stays where it was put.
        QHash<QString, QRectF> put;
        for (const QString &in : keep) put[in] = d.node(in)->rect;
        growDown(d, frame->id, d.node(id)->rect.bottom() + 20 - frame->rect.bottom());
        for (auto it = put.begin(); it != put.end(); ++it) d.node(it.key())->rect = it.value();
    }
    else if (!frame) {
        const double dy = d.node(id)->rect.bottom() - old.bottom();
        for (auto &n : d.nodes)
            if (dy > 0 && !keep.contains(n.id) && n.rect.top() >= old.bottom() - 0.5)
                n.rect.translate(0, dy);
    }
    for (auto &e : d.edges) e.props.remove("route");
    rerouteAll(d);
}

void closeSubProcess(Diagram &d, const QString &id) {
    Node *host = d.node(id);
    if (!host || !Types::isSubProcess(host->type))
        return;
    host->props["collapsed"] = true;
    const TypeInfo *info = Types::info(host->type);
    host->rect.setSize(info ? QSizeF(info->w, info->h) : QSizeF(100, 80));
    for (const QString &in : d.descendants(id))
        if (Node *n = d.node(in)) n->props["hidden"] = true;
    QVector<int> touched;
    for (int i = 0; i < d.edges.size(); ++i)
        if (d.edges[i].source == id || d.edges[i].target == id) {
            d.edges[i].props.remove("route");
            touched << i;
        }
    if (!touched.isEmpty()) rerouteAll(d, touched);
}

void rerouteAll(Diagram &d, const QVector<int> &only) {
    QVector<int> list;
    for (int i = 0; i < d.edges.size(); ++i)
        if (only.isEmpty() || only.contains(i))
            list << i;
    auto span = [&](int i) {
        const Node *s = d.node(d.edges[i].source), *t = d.node(d.edges[i].target);
        const double length = s && t ? QLineF(s->rect.center(), t->rect.center()).length() : 0;
        return (d.edges[i].type == "bpmn:messageFlow" ? 1e7 : 0) + length;
    };
    std::stable_sort(list.begin(), list.end(), [&](int a, int b) { return span(a) < span(b); });
    for (int i : list)
        d.edges[i].points.clear();
    Router::route(d, list);
}

// Flows a file brought along that nobody could read: drawn at a slant, cut
// through a shape, or ending inside one instead of on its edge.
static QVector<int> unreadable(const Diagram &d) {
    QVector<int> bad;
    for (int i = 0; i < d.edges.size(); ++i) {
        const Edge &e = d.edges[i];
        const Node *s = d.node(e.source), *t = d.node(e.target);
        if (!s || !t || s->hidden() || t->hidden() || e.points.size() < 2 || e.type == "bpmn:association"
            || e.type.startsWith("bpmn:data"))
            continue;
        bool broken = s->rect.adjusted(5, 5, -5, -5).contains(e.points.first())
                   || t->rect.adjusted(5, 5, -5, -5).contains(e.points.last());
        for (int k = 0; k + 1 < e.points.size() && !broken; ++k) {
            const QPointF a = e.points[k], b = e.points[k + 1];
            if (std::abs(a.x() - b.x()) > 1.5 && std::abs(a.y() - b.y()) > 1.5) {
                broken = true;
                break;
            }
            const QRectF line = QRectF(a, b).normalized().adjusted(-0.5, -0.5, 0.5, 0.5);
            for (const auto &n : d.nodes) {
                if (n.hidden() || Types::isContainer(n.type) || Types::isGroup(n.type) || n.id == e.source || n.id == e.target)
                    continue;
                if (Types::isSubProcess(n.type) && !n.props.value("collapsed").toBool() && n.rect.width() > 180)
                    continue;
                if (n.rect.adjusted(3, 3, -3, -3).intersects(line)) {
                    broken = true;
                    break;
                }
            }
        }
        if (broken)
            bad << i;
    }
    return bad;
}

void finishImport(Diagram &d) {
    if (d.meta.value("needsLayout").toBool()) {
        autoLayout(d);
        return;
    }
    QVector<int> missing;
    for (int i = 0; i < d.edges.size(); ++i)
        if (d.edges[i].points.size() < 2)
            missing << i;
    Router::route(d, missing);
    // A drawing with a few bad flows gets those repaired; one that is bad
    // throughout is easier to read with all flows drawn the same way.
    const QVector<int> bad = unreadable(d);
    int drawn = 0;
    for (const auto &e : d.edges) drawn += e.points.size() >= 2;
    if (!bad.isEmpty()) {
        const bool most = bad.size() * 4 >= drawn;
        rerouteAll(d, most ? QVector<int>() : bad);
        d.meta["redrawn"] = most ? drawn : int(bad.size());
    }
}

// A case model is boxes in boxes: the case plan holds stages, a stage holds
// tasks and more stages. Each box is arranged on its own, innermost first:
// what a connector leads to stands to the right of where it comes from, and
// what is connected to nothing lines up underneath. Then the box is made to
// fit, and takes its place in the box around it.
static void layoutCase(Diagram &d) {
    auto criterion = [](const Node &n) { return n.type == "cmmn:entryCriterion" || n.type == "cmmn:exitCriterion"; };
    // A criterion goes wherever its item goes.
    QHash<QString, QString> rider;
    for (const auto &n : d.nodes)
        if (criterion(n) && d.node(n.props.value("on").toString()))
            rider[n.id] = n.props.value("on").toString();

    QHash<QString, QVector<int>> inside;
    for (int i = 0; i < d.nodes.size(); ++i) {
        const Node &n = d.nodes[i];
        if (n.hidden() || rider.contains(n.id))
            continue;
        const Node *parent = d.node(n.parent);
        inside[parent && Types::isFrame(parent->type) ? parent->id : QString()] << i;
    }
    bool named = false;
    for (const auto &e : d.edges) named |= !e.name.trimmed().isEmpty();
    // Room above and below the items for the box's name and for a
    // connector that has to go around one of them.
    const double across = named ? 120 : 70, down = 40, pad = 30, title = 74, foot = 52;

    // A listener or a file item carries its name underneath; that needs room.
    auto under = [](const Node &n) { return Types::labelOutside(n.type) ? 36.0 : 0.0; };
    auto shift = [&](const QString &id, const QPointF &by) {
        if (Node *n = d.node(id)) n->rect.translate(by);
        for (const QString &below : d.descendants(id))
            if (Node *n = d.node(below)) n->rect.translate(by);
    };

    std::function<void(const QString &)> arrange = [&](const QString &frame) {
        const QVector<int> items = inside.value(frame);
        for (int i : items)
            if (Types::isFrame(d.nodes[i].type))
                arrange(d.nodes[i].id);

        // Which of this box's items a shape belongs to, however deep it sits.
        QHash<QString, int> slot;
        for (int k = 0; k < items.size(); ++k) slot[d.nodes[items[k]].id] = k;
        auto slotOf = [&](QString id) {
            id = rider.value(id, id);
            for (int guard = 0; guard < 40 && !id.isEmpty(); ++guard) {
                if (slot.contains(id)) return slot.value(id);
                const Node *n = d.node(id);
                id = n ? n->parent : QString();
            }
            return -1;
        };
        QVector<QVector<int>> next(items.size());
        QVector<bool> linked(items.size(), false);
        for (const auto &e : d.edges) {
            const int a = slotOf(e.source), b = slotOf(e.target);
            if (a < 0 || b < 0 || a == b) continue;
            next[a] << b;
            linked[a] = linked[b] = true;
        }
        // Columns by the longest way there; a connector that closes a circle
        // is left out of the count.
        QVector<int> column(items.size(), 0), state(items.size(), 0);
        std::function<void(int)> visit = [&](int a) {
            state[a] = 1;
            for (int b : next[a]) {
                if (state[b] == 1) continue;
                if (column[b] < column[a] + 1) {
                    column[b] = column[a] + 1;
                    if (state[b] == 2) state[b] = 0;
                }
                if (state[b] == 0) visit(b);
            }
            state[a] = 2;
        };
        for (int a = 0; a < items.size(); ++a)
            if (linked[a] && state[a] == 0) visit(a);

        QMap<int, QVector<int>> columns;
        QVector<int> loose;
        for (int k = 0; k < items.size(); ++k)
            (linked[k] ? columns[column[k]] : loose) << k;
        double tallest = 0;
        QMap<int, double> heights, widths;
        for (auto it = columns.begin(); it != columns.end(); ++it) {
            double h = -down, w = 0;
            for (int k : it.value()) {
                h += d.nodes[items[k]].rect.height() + down + under(d.nodes[items[k]]);
                w = std::max(w, d.nodes[items[k]].rect.width());
            }
            heights[it.key()] = h;
            widths[it.key()] = w;
            tallest = std::max(tallest, h);
        }
        const QPointF origin(pad, frame.isEmpty() ? pad : title);
        double x = origin.x(), bottom = origin.y(), right = origin.x();
        for (auto it = columns.begin(); it != columns.end(); ++it) {
            double y = origin.y() + (tallest - heights[it.key()]) / 2;
            for (int k : it.value()) {
                Node &n = d.nodes[items[k]];
                shift(n.id, QPointF(x + (widths[it.key()] - n.rect.width()) / 2, y) - n.rect.topLeft());
                y += n.rect.height() + down + under(n);
            }
            x += widths[it.key()] + across;
            right = x - across;
            bottom = std::max(bottom, origin.y() + tallest);
        }
        // What nothing leads to or from: in a row below the rest.
        double lx = origin.x(), ly = columns.isEmpty() ? origin.y() : bottom + down + 10, rowHeight = 0;
        for (int k : loose) {
            Node &n = d.nodes[items[k]];
            // Listeners and file items carry their name underneath.
            const double room = Types::isFrame(n.type) || n.rect.width() > 90 ? 0 : 50;
            shift(n.id, QPointF(lx + room / 2, ly) - n.rect.topLeft());
            lx += n.rect.width() + room + 50;
            rowHeight = std::max(rowHeight, n.rect.height() + (room > 0 ? 30 : 0));
        }
        if (!loose.isEmpty()) {
            right = std::max(right, lx - 50);
            bottom = ly + rowHeight;
        }
        if (Node *box = d.node(frame)) {
            // The box is drawn around what it holds, never smaller than usual.
            const TypeInfo *usual = Types::info(box->type);
            const QSizeF size(std::max(right + pad, items.isEmpty() && usual ? usual->w : 200.0),
                              std::max(bottom + foot, items.isEmpty() && usual ? usual->h : 110.0));
            const QPointF by = box->rect.topLeft();
            box->rect.setSize(size);
            // Its items were placed as if it stood at the origin.
            for (int i : items) shift(d.nodes[i].id, by);
        }
    };
    arrange({});

    // The whole drawing away from the edge, and the riders onto their items.
    for (auto it = rider.begin(); it != rider.end(); ++it) {
        Node *n = d.node(it.key());
        const Node *on = d.node(it.value());
        if (!n || !on) continue;
        // Several on one edge are spread along it.
        int nth = 0, count = 0;
        for (auto other = rider.begin(); other != rider.end(); ++other) {
            const Node *o = d.node(other.key());
            if (other.value() != it.value() || !o || o->type != n->type) continue;
            if (other.key() == it.key()) nth = count;
            ++count;
        }
        const double y = on->rect.top() + on->rect.height() * (nth + 1) / (count + 1);
        n->rect.moveCenter(QPointF(n->type == "cmmn:exitCriterion" ? on->rect.right() : on->rect.left(), y));
    }
    for (auto &e : d.edges) e.points.clear();
    rerouteAll(d);
}

// How the shapes of a decision model belong together. Every decision has a
// column: what it requires stands in the columns to its left. Everything
// else (input data, knowledge sources, knowledge models) keeps to one
// decision, its host, and is drawn right beside it.
struct Requirements {
    QVector<int> shapes, decisions;   // decisions in reading order, top to bottom
    QHash<int, QVector<int>> needs, serves;
    QHash<int, int> column, host;
    QHash<int, QVector<int>> company; // a decision's inputs, knowledge sources and models
    QVector<int> loose;
    int columns = 0;
};

static Requirements requirementsOf(const Diagram &d) {
    Requirements q;
    QHash<QString, int> at;
    for (int i = 0; i < d.nodes.size(); ++i)
        if (!d.nodes[i].hidden() && !Types::isGroup(d.nodes[i].type)) {
            q.shapes << i;
            at[d.nodes[i].id] = i;
        }
    auto decision = [&](int i) { return d.nodes[i].type == "dmn:decision"; };
    for (const auto &e : d.edges) {
        if (!at.contains(e.source) || !at.contains(e.target) || e.source == e.target) continue;
        q.serves[at[e.source]] << at[e.target];
        q.needs[at[e.target]] << at[e.source];
    }
    // How far a decision is from the one everything leads to.
    QHash<int, int> far, state;
    std::function<int(int)> depth = [&](int i) {
        if (state.value(i) == 2) return far.value(i);
        if (state.value(i) == 1) return 0;
        state[i] = 1;
        int deepest = -1;
        for (int target : q.serves.value(i))
            if (decision(target)) deepest = std::max(deepest, depth(target));
        state[i] = 2;
        return far[i] = deepest + 1;
    };
    int deepest = 0;
    for (int i : q.shapes)
        if (decision(i)) deepest = std::max(deepest, depth(i));
    q.columns = deepest + 1;
    // Reading order: a decision's requirements in the order it names them,
    // so the lines between two columns cross as little as possible.
    QSet<int> seen;
    QHash<int, int> rank;
    std::function<void(int)> visit = [&](int i) {
        if (seen.contains(i)) return;
        seen.insert(i);
        rank[i] = q.decisions.size();
        q.decisions << i;
        q.column[i] = deepest - far.value(i);
        for (int source : q.needs.value(i))
            if (decision(source)) visit(source);
    };
    for (int i : q.shapes)
        if (decision(i) && far.value(i) == 0) visit(i);
    for (int i : q.shapes)
        if (decision(i)) visit(i);
    // The host: the decision a shape leads to. With several, the leftmost,
    // where the reader meets it first.
    std::function<int(int, int)> hostOf = [&](int i, int guard) {
        int best = -1;
        for (int target : q.serves.value(i))
            if (decision(target) && (best < 0 || q.column[target] < q.column[best]
                                     || (q.column[target] == q.column[best] && rank[target] < rank[best])))
                best = target;
        if (best >= 0 || guard > 20) return best;
        for (int target : q.serves.value(i))
            if (const int through = hostOf(target, guard + 1); through >= 0) return through;
        return -1;
    };
    for (int i : q.shapes) {
        if (decision(i)) continue;
        const int h = hostOf(i, 0);
        q.host[i] = h;
        if (h < 0) q.loose << i;
        else q.company[h] << i;
    }
    return q;
}

// A decision model reads from left to right. Each decision stands with its
// own input data in a column to its left and its knowledge sources above it,
// so the eye takes the lot as one. The decisions it requires come as such
// bundles in the column before, and the one everything leads to ends up on
// the right. A group goes on surrounding what it surrounded.
static void layoutDecisions(Diagram &d) {
    const Requirements q = requirementsOf(d);
    QHash<int, QVector<int>> members;
    for (int g = 0; g < d.nodes.size(); ++g)
        if (Types::isGroup(d.nodes[g].type) && !d.nodes[g].hidden())
            for (int i : q.shapes)
                if (d.nodes[g].rect.contains(d.nodes[i].rect.center())) members[g] << i;

    auto knowledge = [&](int i) { return d.nodes[i].type != "dmn:inputData"; };
    const double between = 22, toDecision = 90, above = 46, beside = 30;
    struct Bundle { int decision; QSizeF size; double decisionLeft, middle; QHash<int, QPointF> spot; };
    QHash<int, Bundle> bundles;
    for (int i : q.decisions) {
        Bundle b;
        b.decision = i;
        QVector<int> inputs, sources;
        for (int s : q.company.value(i)) (knowledge(s) ? sources : inputs) << s;
        double inWide = 0, inTall = -between, srcWide = -beside, srcTall = 0;
        for (int s : inputs) {
            inWide = std::max(inWide, d.nodes[s].rect.width());
            inTall += d.nodes[s].rect.height() + between;
        }
        for (int s : sources) {
            srcWide += d.nodes[s].rect.width() + beside;
            srcTall = std::max(srcTall, d.nodes[s].rect.height());
        }
        const QSizeF own = d.nodes[i].rect.size();
        b.decisionLeft = inputs.isEmpty() ? 0 : inWide + toDecision;
        const double head = sources.isEmpty() ? 0 : srcTall + above;
        b.middle = std::max(inputs.isEmpty() ? 0 : inTall / 2, head + own.height() / 2);
        double y = b.middle - inTall / 2;
        for (int s : inputs) {
            b.spot[s] = QPointF((inWide - d.nodes[s].rect.width()) / 2, y);
            y += d.nodes[s].rect.height() + between;
        }
        const double top = b.middle - own.height() / 2;
        b.spot[i] = QPointF(b.decisionLeft, top);
        double x = b.decisionLeft + std::max(0.0, (own.width() - srcWide) / 2);
        for (int s : sources) {
            b.spot[s] = QPointF(x, top - above - d.nodes[s].rect.height());
            x += d.nodes[s].rect.width() + beside;
        }
        b.size = QSizeF(b.decisionLeft + std::max(own.width(), sources.isEmpty() ? 0 : srcWide),
                        std::max(b.middle + (inputs.isEmpty() ? 0 : inTall / 2), top + own.height()));
        bundles[i] = b;
    }

    // Column by column from the left: a bundle level with the decisions it
    // requires, as far as the one above leaves room. The decisions of one
    // column stand in line.
    const double columnGap = 130, bundleGap = 76;
    QHash<int, double> middleOf;
    double x = 0, bottom = 0;
    for (int c = 0; c < q.columns; ++c) {
        double lead = 0, tail = 0;
        for (int i : q.decisions) {
            if (q.column.value(i) != c) continue;
            lead = std::max(lead, bundles[i].decisionLeft);
            tail = std::max(tail, bundles[i].size.width() - bundles[i].decisionLeft);
        }
        double y = 0;
        for (int i : q.decisions) {
            if (q.column.value(i) != c) continue;
            const Bundle &b = bundles[i];
            double sum = 0;
            int count = 0;
            for (int source : q.needs.value(i))
                if (middleOf.contains(source)) { sum += middleOf[source]; ++count; }
            const double top = std::max(y, count ? sum / count - b.middle : y);
            for (auto it = b.spot.begin(); it != b.spot.end(); ++it)
                d.nodes[it.key()].rect.moveTo(std::round(x + lead - b.decisionLeft + it.value().x()), std::round(top + it.value().y()));
            middleOf[i] = top + b.middle;
            y = top + b.size.height() + bundleGap;
            bottom = std::max(bottom, y - bundleGap);
        }
        x += lead + tail + columnGap;
    }
    // What leads to no decision: in a row underneath.
    double lx = 0;
    QVector<int> last = q.loose;
    for (auto it = members.begin(); it != members.end(); ++it) {
        if (it.value().isEmpty()) continue;
        QRectF around;
        for (int i : it.value()) around |= d.nodes[i].rect;
        const double pad = 14;
        d.nodes[it.key()].rect = around.adjusted(-pad, d.nodes[it.key()].name.trimmed().isEmpty() ? -pad : -pad - 18, pad, pad);
    }
    for (int g = 0; g < d.nodes.size(); ++g)
        if (Types::isGroup(d.nodes[g].type) && !d.nodes[g].hidden() && members.value(g).isEmpty()) last << g;
    for (int i : last) {
        d.nodes[i].rect.moveTo(lx, bottom + (q.decisions.isEmpty() ? 0 : bundleGap));
        lx += d.nodes[i].rect.width() + 40;
    }
    // Away from the edge, and no stale way back for unfolded tables: their
    // old neighbours stand elsewhere now.
    QRectF all;
    for (const auto &n : d.nodes)
        if (!n.hidden()) all |= n.rect;
    for (auto &n : d.nodes) {
        if (n.hidden()) continue;
        n.rect.translate(40 - all.left(), 40 - all.top());
        n.props.remove("_folded");
    }
    for (auto &e : d.edges) e.points.clear();
    rerouteAll(d);
}

static bool decisionsOnly(const Diagram &d) {
    bool decisions = false, others = false;
    for (const auto &n : d.nodes) {
        if (n.hidden()) continue;
        (n.type.startsWith("dmn:") ? decisions : others) = true;
    }
    return decisions && !others;
}

void groupDecisions(Diagram &d) {
    if (!decisionsOnly(d)) return;
    autoLayout(d);
    const Requirements q = requirementsOf(d);
    for (int i : q.decisions) {
        if (q.company.value(i).isEmpty()) continue;
        bool framed = false;
        for (const auto &n : d.nodes)
            framed |= Types::isGroup(n.type) && !n.hidden() && n.rect.contains(d.nodes[i].rect.center());
        if (framed) continue;
        QRectF around = d.nodes[i].rect;
        for (int s : q.company.value(i)) around |= d.nodes[s].rect;
        Node group;
        group.id = d.freshId("Group");
        group.type = "dmn:group";
        group.rect = around.adjusted(-14, -14, 14, 14);
        d.nodes << group;
    }
}

void autoLayout(Diagram &d) {
    d.meta.remove("needsLayout");
    // Without a drawing there is no telling how a sub-process was meant to
    // be opened up, so it is shown collapsed and its inside stays in the file.
    QSet<QString> closed;
    for (auto &n : d.nodes)
        if (Types::isSubProcess(n.type) && (n.rect.width() <= 0 || n.props.value("collapsed").toBool())) {
            n.props["collapsed"] = true;
            closed.insert(n.id);
        }
    for (auto &n : d.nodes) {
        for (QString up = n.parent; !up.isEmpty();) {
            if (closed.contains(up)) {
                n.props["hidden"] = true;
                break;
            }
            const Node *parent = d.node(up);
            up = parent ? parent->parent : QString();
        }
    }
    for (auto &n : d.nodes) {
        const TypeInfo *info = Types::info(n.type);
        if (n.hidden() || !info || Types::isContainer(n.type))
            continue;
        if (n.type == "bpmn:textAnnotation" && !n.props.contains("sticker")) {
            const double w = std::max(n.rect.width(), 220.0);
            n.rect.setSize(QSizeF(w, annotationHeight(n.name, w)));
        } else if (n.rect.width() <= 0 || n.rect.height() <= 0 || closed.contains(n.id)) {
            n.rect.setSize(QSizeF(info->w, info->h));
        }
    }

    // Case models are nested boxes, not lanes, and get their own arrangement.
    bool boxes = false, pooled = false;
    for (const auto &n : d.nodes) {
        boxes |= Types::isFrame(n.type) && !n.hidden();
        pooled |= n.type == "bpmn:participant";
    }
    if (boxes && !pooled) {
        layoutCase(d);
        return;
    }
    if (decisionsOnly(d)) {
        layoutDecisions(d);
        return;
    }

    QHash<QString, QPointF> before;
    for (const auto &n : d.nodes)
        if (Types::isSubProcess(n.type) && !n.props.value("collapsed").toBool())
            before[n.id] = n.rect.topLeft();

    // Pools in file order; whatever lives outside a pool forms one more.
    QVector<int> pools;
    for (int i = 0; i < d.nodes.size(); ++i)
        if (d.nodes[i].type == "bpmn:participant" && !d.nodes[i].hidden())
            pools << i;
    auto poolOf = [&](const Node &n) {
        const int root = d.nodeIndex(d.rootOf(n.id));
        return root >= 0 && d.nodes[root].type == "bpmn:participant" ? root : -1;
    };
    QHash<QString, QString> alias;
    for (const auto &n : d.nodes)
        if (n.type == "bpmn:boundaryEvent" && d.node(n.props.value("attachedTo").toString()))
            alias[n.id] = n.props.value("attachedTo").toString();

    struct Pool {
        int participant;
        QVector<int> members, memberLane, leaves, depth, inner;
        QVector<int> above, below;
        QRectF rect;
    };
    QVector<Pool> list;
    bool loose = pools.isEmpty();
    for (const auto &n : d.nodes)
        if (!n.hidden() && n.type != "bpmn:participant" && !Types::isArtifact(n.type) && poolOf(n) < 0)
            loose = true;
    for (int p : pools) list << Pool{p, {}, {}, {}, {}, {}, {}, {}, {}};
    if (loose) list << Pool{-1, {}, {}, {}, {}, {}, {}, {}, {}};

    for (auto &pool : list) {
        // Leaf lanes top to bottom, with how deep each one is nested.
        std::function<void(const QString &, int)> collect = [&](const QString &parentId, int depth) {
            for (int i = 0; i < d.nodes.size(); ++i) {
                const Node &lane = d.nodes[i];
                if (lane.type != "bpmn:lane" || lane.hidden() || poolOf(lane) != pool.participant)
                    continue;
                const Node *parent = d.node(lane.parent);
                const bool nested = parent && parent->type == "bpmn:lane";
                if (parentId.isEmpty() ? nested : lane.parent != parentId)
                    continue;
                bool hasChildren = false;
                for (const auto &c : d.nodes)
                    hasChildren |= c.type == "bpmn:lane" && c.parent == lane.id && !c.hidden();
                if (hasChildren) {
                    pool.inner << i;
                    collect(lane.id, depth + 1);
                } else {
                    pool.leaves << i;
                    pool.depth << depth;
                }
            }
        };
        collect({}, 1);
        for (int i = 0; i < d.nodes.size(); ++i) {
            Node &n = d.nodes[i];
            if (n.hidden() || Types::isContainer(n.type) || Types::isArtifact(n.type) || poolOf(n) != pool.participant
                || alias.contains(n.id))
                continue;
            const Node *parent = d.node(n.parent);
            if (parent && Types::isSubProcess(parent->type))
                continue;
            int lane = -1;
            for (const Node *up = parent; up && lane < 0; up = d.node(up->parent))
                lane = pool.leaves.indexOf(d.nodeIndex(up->id));
            if (lane < 0 && !pool.leaves.isEmpty()) {
                lane = 0;
                n.parent = d.nodes[pool.leaves[0]].id;
            }
            pool.members << i;
            pool.memberLane << std::max(0, lane);
        }
    }

    // Annotations and data hang above or below the pool of what they
    // describe, whichever side is nearer.
    QHash<int, int> anchorOf;
    QVector<int> orphans;
    for (int i = 0; i < d.nodes.size(); ++i) {
        const Node &n = d.nodes[i];
        if (n.hidden() || !Types::isArtifact(n.type))
            continue;
        const Node *parent = d.node(n.parent);
        if (parent && Types::isSubProcess(parent->type))
            continue;
        int anchor = -1;
        for (const auto &e : d.edges) {
            const QString other = e.source == n.id ? e.target : e.target == n.id ? e.source : QString();
            const int k = d.nodeIndex(alias.value(other, other));
            if (k >= 0 && !d.nodes[k].hidden() && !Types::isArtifact(d.nodes[k].type)) {
                anchor = k;
                break;
            }
        }
        bool found = false;
        for (auto &pool : list) {
            const int m = anchor < 0 ? -1 : pool.members.indexOf(anchor);
            if (m < 0) continue;
            const bool top = pool.leaves.isEmpty() || pool.memberLane[m] < (pool.leaves.size() + 1) / 2;
            (top ? pool.above : pool.below) << i;
            anchorOf[i] = anchor;
            found = true;
            break;
        }
        if (!found) orphans << i;
    }

    QSet<QString> routed;
    double y = 0, right = 0;
    auto band = [&](const QVector<int> &items) {
        double h = 0;
        for (int i : items) h = std::max(h, d.nodes[i].rect.height());
        return items.isEmpty() ? 0.0 : h + 40;
    };
    auto placeBand = [&](QVector<int> items, double edgeY, bool above) {
        std::sort(items.begin(), items.end(), [&](int a, int b) {
            return d.nodes[anchorOf[a]].rect.center().x() < d.nodes[anchorOf[b]].rect.center().x();
        });
        double minX = -1e9;
        for (int i : items) {
            Node &n = d.nodes[i];
            const double x = std::max(minX, d.nodes[anchorOf[i]].rect.center().x() + 20);
            n.rect.moveTo(x, above ? edgeY - 20 - n.rect.height() : edgeY + 20);
            minX = n.rect.right() + 20;
            right = std::max(right, n.rect.right());
        }
    };
    for (auto &pool : list) {
        y += band(pool.above);
        pool.rect = layoutPool(d, pool.participant, pool.members, pool.memberLane, pool.leaves, pool.depth, pool.inner,
                               alias, QPointF(0, y), routed);
        if (pool.members.isEmpty() && pool.leaves.isEmpty() && pool.participant >= 0) {
            // A black-box pool: a slim band.
            pool.rect.setHeight(60);
            d.nodes[pool.participant].rect = pool.rect;
        }
        placeBand(pool.above, pool.rect.top(), true);
        placeBand(pool.below, pool.rect.bottom(), false);
        right = std::max(right, pool.rect.right());
        y = pool.rect.bottom() + band(pool.below) + kPoolGap;
    }
    double ox = 0;
    for (int i : orphans) {
        d.nodes[i].rect.moveTo(ox, y);
        ox += d.nodes[i].rect.width() + 30;
    }

    // Every pool and lane ends at the same right edge.
    double poolRight = 0;
    for (const auto &pool : list)
        if (pool.participant >= 0 || !pool.leaves.isEmpty())
            poolRight = std::max(poolRight, pool.rect.right());
    for (const auto &pool : list) {
        if (pool.participant >= 0) d.nodes[pool.participant].rect.setRight(poolRight);
        for (int i : pool.leaves) d.nodes[i].rect.setRight(poolRight);
        for (int i : pool.inner) d.nodes[i].rect.setRight(poolRight);
    }

    QHash<QString, int> attached;
    for (auto &n : d.nodes) {
        if (!alias.contains(n.id) || n.hidden())
            continue;
        const Node *host = d.node(alias.value(n.id));
        const int k = attached[host->id]++;
        n.rect.moveCenter(QPointF(host->rect.left() + 30 + k * 44, host->rect.bottom()));
    }
    for (auto it = before.begin(); it != before.end(); ++it) {
        const Node *host = d.node(it.key());
        const QPointF delta = host->rect.topLeft() - it.value();
        for (const QString &id : d.descendants(it.key()))
            if (Node *child = d.node(id); child && !alias.contains(id))
                child->rect.translate(delta);
    }
    // The layered flows are drawn; everything else finds its way around
    // the shapes, and then all of them are moved apart.
    QVector<int> layered, rest;
    for (int i = 0; i < d.edges.size(); ++i)
        (routed.contains(d.edges[i].id) ? layered : rest) << i;
    Router::route(d, rest, false);
    Router::separate(d, layered + rest);
}

}
