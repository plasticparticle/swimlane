#include "router.h"

#include <QSet>
#include <algorithm>
#include <cmath>
#include <queue>

namespace {

const double kClear = 20;   // how far a flow keeps from a shape
const double kBend = 40;    // what a corner costs, in pixels of detour
const int DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};
const char *kSides[4] = {"top", "right", "bottom", "left"};

bool roundish(const Node &n) {
    return Types::isEvent(n.type) || n.type == "flow:connector" || n.type == "epc:xor" || n.type == "epc:and"
        || n.type == "epc:or" || n.type == "epc:orgUnit";
}
bool diamondish(const Node &n) { return Types::isGateway(n.type) || n.type == "flow:decision"; }

const double kBorderRoom = 14;   // how far a flow keeps from a pool or lane border it runs along

// The lines of pools and lanes that a flow should not run along: their four
// sides, and the line that closes the name strip.
struct Border {
    bool horizontal;
    double c, lo, hi;
};

QVector<Border> borders(const Diagram &d) {
    QVector<Border> list;
    for (const auto &n : d.nodes) {
        if (n.hidden() || !Types::isContainer(n.type))
            continue;
        const QRectF r = n.rect;
        list.append({true, r.top(), r.left(), r.right()});
        list.append({true, r.bottom(), r.left(), r.right()});
        list.append({false, r.left(), r.top(), r.bottom()});
        list.append({false, r.right(), r.top(), r.bottom()});
        if (n.props.value("horizontal", true).toBool()) list.append({false, r.left() + 30, r.top(), r.bottom()});
        else list.append({true, r.top() + 30, r.left(), r.right()});
    }
    return list;
}

bool hugsBorder(const QVector<Border> &list, bool horizontal, double c, double lo, double hi, double room) {
    for (const Border &b : list)
        if (b.horizontal == horizontal && std::abs(b.c - c) < room && std::min(hi, b.hi) - std::max(lo, b.lo) > 4)
            return true;
    return false;
}

bool isObstacle(const Node &n) {
    // A case plan or a stage is a box around its items: connectors run
    // inside it and through its outline, never around it.
    if (n.hidden() || Types::isContainer(n.type) || Types::isFrame(n.type) || Types::isGroup(n.type))
        return false;
    return !(Types::isSubProcess(n.type) && !n.props.value("collapsed").toBool() && n.rect.width() > 180);
}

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

QPointF borderPoint(const Node &n, const QPointF &toward) {
    const QPointF c = n.rect.center();
    const double dx = toward.x() - c.x(), dy = toward.y() - c.y();
    const double hw = n.rect.width() / 2, hh = n.rect.height() / 2;
    if ((std::abs(dx) < 0.01 && std::abs(dy) < 0.01) || hw <= 0 || hh <= 0)
        return c;
    double scale;
    if (roundish(n)) scale = 1 / std::sqrt(dx * dx / (hw * hw) + dy * dy / (hh * hh));
    else if (diamondish(n)) scale = 1 / (std::abs(dx) / hw + std::abs(dy) / hh);
    else scale = std::min(std::abs(dx) < 0.01 ? 1e9 : hw / std::abs(dx), std::abs(dy) < 0.01 ? 1e9 : hh / std::abs(dy));
    return {c.x() + dx * scale, c.y() + dy * scale};
}

struct End {
    int side = -1;        // -1: any of the four
    double at = 0.5;
};

End pinned(const Edge &e, bool source) {
    End end;
    end.side = Router::sideFromName(e.props.value(source ? "sourceSide" : "targetSide").toString());
    end.at = e.props.value(source ? "sourceAt" : "targetAt", 0.5).toDouble();
    return end;
}

// What it costs a flow to use a side, so the usual reading direction wins
// when nothing is in the way: out on the right, in on the left; messages
// leave and arrive at top and bottom.
double sideCost(const Diagram &d, const Edge &e, const Node &n, int side, bool source) {
    if (e.type == "bpmn:messageFlow")
        return side == Router::Top || side == Router::Bottom ? 0 : 30;
    if (source && n.type == "bpmn:boundaryEvent") {
        if (const Node *host = d.node(n.props.value("attachedTo").toString())) {
            const QPointF c = n.rect.center();
            const double dist[4] = {std::abs(c.y() - host->rect.top()), std::abs(c.x() - host->rect.right()),
                                    std::abs(c.y() - host->rect.bottom()), std::abs(c.x() - host->rect.left())};
            return side == int(std::min_element(dist, dist + 4) - dist) ? 0 : 200;
        }
    }
    if (source) {
        if (side == Router::Right) return 0;
        if (side == Router::Left) return 50;
        return Types::isDecision(n.type) ? 4 : 12;
    }
    if (side == Router::Left) return 0;
    return side == Router::Right ? 50 : 12;
}

struct Grid {
    QVector<double> xs, ys;
    int nx = 0, ny = 0;
    QVector<uchar> hBlocked, vBlocked;   // the stretch to the right of / below a point
    QVector<int> hUser, vUser;           // first flow drawn along that stretch, plus one
    QVector<uchar> hEdge, vEdge;         // the stretch hugs the border of a pool or lane

    int ix(double x) const {
        const int i = int(std::lower_bound(xs.begin(), xs.end(), x - 0.25) - xs.begin());
        return i < nx && std::abs(xs[i] - x) < 0.5 ? i : -1;
    }
    int iy(double y) const {
        const int i = int(std::lower_bound(ys.begin(), ys.end(), y - 0.25) - ys.begin());
        return i < ny && std::abs(ys[i] - y) < 0.5 ? i : -1;
    }
};

void dedupe(QVector<double> &v) {
    std::sort(v.begin(), v.end());
    QVector<double> out;
    for (double x : v)
        if (out.isEmpty() || x - out.last() >= 0.5)
            out << x;
    v = out;
}

struct Candidate {
    int side;
    QPointF port, stub;
    double cost;
};

QVector<Candidate> candidates(const Diagram &d, const Edge &e, const Node &n, bool source, double clear) {
    QVector<Candidate> list;
    const End fixed = pinned(e, source);
    for (int side = 0; side < 4; ++side) {
        if (fixed.side >= 0 && fixed.side != side)
            continue;
        const QPointF port = Router::portPoint(n, side, fixed.side >= 0 ? fixed.at : 0.5);
        // The stub leaves the bounding box squarely, also for round shapes.
        QPointF stub = port;
        if (side == Router::Top) stub.setY(n.rect.top() - clear);
        else if (side == Router::Bottom) stub.setY(n.rect.bottom() + clear);
        else if (side == Router::Left) stub.setX(n.rect.left() - clear);
        else stub.setX(n.rect.right() + clear);
        list.append({side, port, stub, fixed.side >= 0 ? 0 : sideCost(d, e, n, side, source)});
    }
    return list;
}

bool search(Grid &g, const Diagram &d, int edgeIndex, const QVector<Candidate> &from, const QVector<Candidate> &to,
            QVector<QPointF> *path) {
    const Edge &e = d.edges[edgeIndex];
    const int count = g.nx * g.ny * 4;
    QVector<float> best(count, 1e30f);
    QVector<int> prev(count, -1);
    struct Item {
        float f;
        int state;
        bool operator<(const Item &o) const { return f > o.f; }
    };
    std::priority_queue<Item> open;

    struct Goal { int ix, iy, side; double cost; QPointF port; };
    QVector<Goal> goals;
    for (const auto &c : to) {
        const int x = g.ix(c.stub.x()), y = g.iy(c.stub.y());
        if (x >= 0 && y >= 0)
            goals.append({x, y, c.side, c.cost, c.port});
    }
    if (goals.isEmpty())
        return false;
    auto heuristic = [&](int x, int y) {
        double h = 1e18;
        for (const auto &goal : goals)
            h = std::min(h, std::abs(g.xs[x] - g.xs[goal.ix]) + std::abs(g.ys[y] - g.ys[goal.iy]) + goal.cost);
        return float(h);
    };
    QVector<QPointF> startPort(count);
    for (const auto &c : from) {
        const int x = g.ix(c.stub.x()), y = g.iy(c.stub.y());
        if (x < 0 || y < 0)
            continue;
        const int state = (y * g.nx + x) * 4 + c.side;
        if (c.cost < best[state]) {
            best[state] = float(c.cost);
            startPort[state] = c.port;
            open.push({float(c.cost) + heuristic(x, y), state});
        }
    }
    auto related = [&](int user) {
        return user == edgeIndex || d.edges[user].source == e.source || d.edges[user].target == e.target;
    };

    int endState = -1;
    const Goal *endGoal = nullptr;
    float endCost = 1e30f;
    while (!open.empty()) {
        const Item item = open.top();
        open.pop();
        const int state = item.state, dir = state & 3, cell = state >> 2;
        const int x = cell % g.nx, y = cell / g.nx;
        const float cost = best[state];
        if (item.f > cost + heuristic(x, y) + 0.01f)
            continue;
        if (item.f >= endCost)
            break;
        for (const auto &goal : goals) {
            // Arriving, the flow turns into the shape; it cannot come out of it.
            if (goal.ix != x || goal.iy != y || dir == goal.side)
                continue;
            const int inward = (goal.side + 2) % 4;
            const float total = cost + float(goal.cost) + (dir == inward ? 0 : float(kBend));
            if (total < endCost) {
                endCost = total;
                endState = state;
                endGoal = &goal;
            }
        }
        for (int nd = 0; nd < 4; ++nd) {
            if (nd == (dir + 2) % 4)
                continue;
            const int tx = x + DX[nd], ty = y + DY[nd];
            if (tx < 0 || ty < 0 || tx >= g.nx || ty >= g.ny)
                continue;
            const bool horizontal = nd == 1 || nd == 3;
            const int stretch = horizontal ? y * g.nx + std::min(x, tx) : std::min(y, ty) * g.nx + x;
            if (horizontal ? g.hBlocked[stretch] : g.vBlocked[stretch])
                continue;
            const double len = horizontal ? std::abs(g.xs[tx] - g.xs[x]) : std::abs(g.ys[ty] - g.ys[y]);
            double step = len + (nd == dir ? 0 : kBend);
            const int user = (horizontal ? g.hUser[stretch] : g.vUser[stretch]) - 1;
            if (user >= 0 && !related(user))
                step += len * 0.5 + 6;
            // Running right along a pool or lane border reads badly; a
            // detour of a few times the length is worth avoiding it.
            if (horizontal ? g.hEdge[stretch] : g.vEdge[stretch])
                step += len * 3;
            // Crossing another flow is allowed, but a way without is better.
            if (horizontal) {
                if (ty > 0 && ty + 1 < g.ny && g.vUser[(ty - 1) * g.nx + tx] && g.vUser[ty * g.nx + tx]) step += 14;
            } else if (tx > 0 && tx + 1 < g.nx && g.hUser[ty * g.nx + tx - 1] && g.hUser[ty * g.nx + tx]) {
                step += 14;
            }
            const int next = (ty * g.nx + tx) * 4 + nd;
            if (cost + step < best[next]) {
                best[next] = float(cost + step);
                prev[next] = state;
                open.push({best[next] + heuristic(tx, ty), next});
            }
        }
    }
    if (endState < 0)
        return false;

    QVector<QPointF> points{endGoal->port};
    int state = endState;
    for (;;) {
        const int cell = state >> 2;
        points.prepend(QPointF(g.xs[cell % g.nx], g.ys[cell / g.nx]));
        if (prev[state] < 0)
            break;
        // Remember the stretch, so later flows prefer another way.
        const int before = prev[state] >> 2;
        const bool horizontal = before / g.nx == cell / g.nx;
        const int stretch = horizontal ? (cell / g.nx) * g.nx + std::min(cell % g.nx, before % g.nx)
                                       : std::min(cell / g.nx, before / g.nx) * g.nx + cell % g.nx;
        int &user = horizontal ? g.hUser[stretch] : g.vUser[stretch];
        if (user == 0) user = edgeIndex + 1;
        state = prev[state];
    }
    points.prepend(startPort[state]);
    simplify(points);
    *path = points;
    return true;
}

// When the grid offers no way (shapes packed too tightly), a plain step
// shape still connects the two.
QVector<QPointF> fallback(const Node &s, const Node &t) {
    const QRectF S = s.rect, T = t.rect;
    const QPointF sc = S.center(), tc = T.center();
    QVector<QPointF> pts;
    if (T.left() >= S.right() + 10) {
        const double mx = (S.right() + T.left()) / 2;
        pts << QPointF(S.right(), sc.y()) << QPointF(mx, sc.y()) << QPointF(mx, tc.y()) << QPointF(T.left(), tc.y());
    } else if (T.right() <= S.left() - 10) {
        const double mx = (S.left() + T.right()) / 2;
        pts << QPointF(S.left(), sc.y()) << QPointF(mx, sc.y()) << QPointF(mx, tc.y()) << QPointF(T.right(), tc.y());
    } else {
        const bool down = tc.y() > sc.y();
        const double y1 = down ? S.bottom() : S.top(), y2 = down ? T.top() : T.bottom();
        pts << QPointF(sc.x(), y1) << QPointF(sc.x(), (y1 + y2) / 2) << QPointF(tc.x(), (y1 + y2) / 2) << QPointF(tc.x(), y2);
    }
    simplify(pts);
    return pts;
}

}

namespace Router {

QString sideName(int side) { return side >= 0 && side < 4 ? kSides[side] : QString(); }

int sideFromName(const QString &name) {
    for (int i = 0; i < 4; ++i)
        if (name == QLatin1String(kSides[i]))
            return i;
    return -1;
}

QPointF portPoint(const Node &n, int side, double at) {
    const QRectF r = n.rect;
    const QPointF c = r.center();
    const double hw = r.width() / 2, hh = r.height() / 2;
    at = std::clamp(at, 0.0, 1.0);
    auto reach = [&](double offset, double half, double full) {
        const double u = half > 0 ? std::min(1.0, std::abs(offset) / half) : 0;
        if (roundish(n)) return full * std::sqrt(std::max(0.0, 1 - u * u));
        if (diamondish(n)) return full * (1 - u);
        return full;
    };
    if (side == Top || side == Bottom) {
        const double x = r.left() + at * r.width();
        const double dy = reach(x - c.x(), hw, hh);
        return {x, side == Top ? c.y() - dy : c.y() + dy};
    }
    const double y = r.top() + at * r.height();
    const double dx = reach(y - c.y(), hh, hw);
    return {side == Left ? c.x() - dx : c.x() + dx, y};
}

QVector<QPointF> ports(const Node &n) {
    return {portPoint(n, Top, 0.5), portPoint(n, Right, 0.5), portPoint(n, Bottom, 0.5), portPoint(n, Left, 0.5)};
}

void nearestAnchor(const Node &n, const QPointF &p, double snap, int *side, double *at) {
    const QRectF r = n.rect;
    const QPointF c = r.center();
    const double hw = std::max(1.0, r.width() / 2), hh = std::max(1.0, r.height() / 2);
    const double dx = (p.x() - c.x()) / hw, dy = (p.y() - c.y()) / hh;
    // Which side the point looks at, judged from the centre.
    if (std::abs(dx) > std::abs(dy)) {
        *side = dx > 0 ? Right : Left;
        *at = std::abs(p.y() - c.y()) <= snap ? 0.5 : std::clamp((p.y() - r.top()) / std::max(1.0, r.height()), 0.1, 0.9);
    } else {
        *side = dy > 0 ? Bottom : Top;
        *at = std::abs(p.x() - c.x()) <= snap ? 0.5 : std::clamp((p.x() - r.left()) / std::max(1.0, r.width()), 0.1, 0.9);
    }
    // Round shapes and diamonds are too small to dock anywhere but the ports.
    if (roundish(n) || diamondish(n))
        *at = 0.5;
}

// Shapes that stand a few pixels out of line would give every flow between
// them a tiny step. Instead the end slides along the edge of its shape and
// the flow runs straight.
static void straighten(const Diagram &d, Edge &e) {
    for (bool atStart : {true, false}) {
        QVector<QPointF> &p = e.points;
        const int n = p.size();
        if (n < 4)
            return;
        const Node &node = *d.node(atStart ? e.source : e.target);
        if (e.props.contains(atStart ? "sourceSide" : "targetSide"))
            continue;
        const bool curved = roundish(node) || diamondish(node);
        QPointF end = atStart ? p[0] : p[n - 1];
        const QPointF c1 = atStart ? p[1] : p[n - 2], c2 = atStart ? p[2] : p[n - 3];
        const bool level = std::abs(end.y() - c1.y()) < 0.5;
        if (level ? std::abs(c1.x() - c2.x()) > 0.5 : std::abs(c1.y() - c2.y()) > 0.5)
            continue;
        const double jog = level ? c2.y() - c1.y() : c2.x() - c1.x();
        if (std::abs(jog) < 0.5 || std::abs(jog) > 14)
            continue;
        const double moved = (level ? end.y() : end.x()) + jog;
        const double mid = level ? node.rect.center().y() : node.rect.center().x();
        const double half = (level ? node.rect.height() : node.rect.width()) / 2;
        // Round shapes and diamonds give only a little way off their ports.
        if (std::abs(moved - mid) > (curved ? half * 0.45 : half - 8))
            continue;
        if (level) end = Router::portPoint(node, c1.x() > end.x() ? Router::Right : Router::Left,
                                           (moved - node.rect.top()) / std::max(1.0, node.rect.height()));
        else end = Router::portPoint(node, c1.y() > end.y() ? Router::Bottom : Router::Top,
                                     (moved - node.rect.left()) / std::max(1.0, node.rect.width()));
        if (atStart) {
            p[0] = end;
            p.remove(1);
        } else {
            p[n - 1] = end;
            p.remove(n - 2);
        }
        simplify(p);
    }
}

// A name written under a shape moves above it when a flow docks below, so
// the line does not run through the words.
static void placeNames(Diagram &d) {
    for (auto &n : d.nodes) {
        if (n.hidden() || !Types::labelOutside(n.type))
            continue;
        bool above = false, below = false;
        for (const auto &e : d.edges) {
            if (e.points.size() < 2 || (e.source != n.id && e.target != n.id))
                continue;
            const QPointF end = e.source == n.id ? e.points.first() : e.points.last();
            const QPointF next = e.source == n.id ? e.points[1] : e.points[e.points.size() - 2];
            if (std::abs(end.x() - next.x()) > 0.5)
                continue;
            (next.y() > end.y() ? below : above) = true;
        }
        if (below && !above) n.props["labelPos"] = "top";
        else n.props.remove("labelPos");
    }
}

bool boxy(const Node &n) {
    return !Types::isEvent(n.type) && !Types::isGateway(n.type) && !n.type.startsWith("epc:") && !n.type.startsWith("flow:")
        && !n.type.startsWith("vc:") && n.type != "bpmn:conversation" && n.type != "bpmn:dataObjectReference"
        && n.type != "bpmn:dataStoreReference";
}

// One end of a path bent by hand follows its shape: the end stays on the
// outline, and the first bend moves along if the shape left its level.
static bool fixManualEnd(QVector<QPointF> &pts, int end, int next, int beyond, const Node &node) {
    const QRectF r = node.rect;
    QPointF &p = pts[end], &q = pts[next];
    const bool horizontal = std::abs(p.y() - q.y()) < 0.5, vertical = std::abs(p.x() - q.x()) < 0.5;
    if (horizontal == vertical)
        return false;
    const double inset = boxy(node) ? 6 : 1e9;
    if (horizontal) {
        if (q.x() > r.left() - 8 && q.x() < r.right() + 8)
            return false;
        double y = q.y();
        if (y < r.top() + inset || y > r.bottom() - inset) {
            // The neighbouring stretch has to be upright to let the bend go.
            if (beyond < 0 || beyond >= pts.size() || std::abs(pts[beyond].x() - q.x()) > 0.5)
                return false;
            y = r.center().y();
            q.setY(y);
        }
        p = QPointF(q.x() > r.center().x() ? r.right() : r.left(), y);
    } else {
        if (q.y() > r.top() - 8 && q.y() < r.bottom() + 8)
            return false;
        double x = q.x();
        if (x < r.left() + inset || x > r.right() - inset) {
            if (beyond < 0 || beyond >= pts.size() || std::abs(pts[beyond].y() - q.y()) > 0.5)
                return false;
            x = r.center().x();
            q.setX(x);
        }
        p = QPointF(x, q.y() > r.center().y() ? r.bottom() : r.top());
    }
    return true;
}

static bool keepManual(Edge &e, const Node &s, const Node &t) {
    QVector<QPointF> pts = e.points;
    const int n = pts.size();
    if (n < 2)
        return false;
    if (n == 2) {
        // A straight line can only stay if both shapes still face each other.
        if (!fixManualEnd(pts, 0, 1, -1, s))
            return false;
        QVector<QPointF> back = pts;
        if (!fixManualEnd(back, 1, 0, -1, t) || back[0] != pts[0])
            return false;
        e.points = back;
        return true;
    }
    if (!fixManualEnd(pts, 0, 1, 2, s) || !fixManualEnd(pts, n - 1, n - 2, n - 3, t))
        return false;
    for (int i = 0; i + 1 < n; ++i)
        if (std::abs(pts[i].x() - pts[i + 1].x()) > 0.5 && std::abs(pts[i].y() - pts[i + 1].y()) > 0.5)
            return false;
    e.points = pts;
    return true;
}

void route(Diagram &d, const QVector<int> &edges, bool separateAfter) {
    QVector<int> onGrid, done;
    for (int index : edges) {
        Edge &e = d.edges[index];
        const Node *s = d.node(e.source), *t = d.node(e.target);
        // A path the user bent by hand is kept as long as it still fits.
        if (e.props.value("route").toString() == "manual") {
            if (s && t && !s->hidden() && !t->hidden() && s != t && keepManual(e, *s, *t))
                continue;
            e.props.remove("route");
        }
        e.points.clear();
        if (!s || !t || s->hidden() || t->hidden() || s == t)
            continue;
        const End from = pinned(e, true), to = pinned(e, false);
        if (e.type == "bpmn:association" || e.type.startsWith("bpmn:data")) {
            // Notes and data hang on a straight dotted line.
            const QPointF a = from.side >= 0 ? portPoint(*s, from.side, from.at) : borderPoint(*s, t->rect.center());
            const QPointF b = to.side >= 0 ? portPoint(*t, to.side, to.at) : borderPoint(*t, s->rect.center());
            e.points = {a, b};
        } else if (Types::isContainer(s->type) || Types::isContainer(t->type)) {
            // A message to or from a whole pool drops straight onto its edge.
            const Node *shape = Types::isContainer(s->type) ? t : s, *pool = shape == s ? t : s;
            double x = shape->rect.center().x();
            if (Types::isContainer(shape->type))
                x = (std::max(s->rect.left(), t->rect.left()) + std::min(s->rect.right(), t->rect.right())) / 2;
            const bool down = t->rect.center().y() > s->rect.center().y();
            const QPointF a(x, down ? s->rect.bottom() : s->rect.top()), b(x, down ? t->rect.top() : t->rect.bottom());
            Q_UNUSED(pool)
            e.points = {a, b};
            done << index;
        } else {
            onGrid << index;
        }
    }

    // First with comfortable room around every shape; what finds no way in
    // a crowded corner tries again closer to the shapes.
    QVector<int> waiting = onGrid;
    for (double clear : {kClear, 8.0}) {
        if (waiting.isEmpty())
            break;
        Grid g;
        QVector<QRectF> walls;
        QRectF all;
        for (const auto &n : d.nodes) {
            if (!isObstacle(n))
                continue;
            walls << n.rect;
            all = all.isNull() ? n.rect : all.united(n.rect);
            g.xs << n.rect.left() - clear << n.rect.center().x() << n.rect.right() + clear;
            g.ys << n.rect.top() - clear << n.rect.center().y() << n.rect.bottom() + clear;
        }
        g.xs << all.left() - 3 * kClear << all.right() + 3 * kClear;
        g.ys << all.top() - 3 * kClear << all.bottom() + 3 * kClear;
        // Lanes of their own at a proper distance on both sides of every
        // border, so there is always a better way than along the border.
        const QVector<Border> edges_ = borders(d);
        for (const Border &b : edges_)
            (b.horizontal ? g.ys : g.xs) << b.c - kBorderRoom << b.c + kBorderRoom;
        for (int index : waiting) {
            const Edge &e = d.edges[index];
            for (bool source : {true, false}) {
                const Node &n = *d.node(source ? e.source : e.target);
                for (const auto &c : candidates(d, e, n, source, clear)) {
                    g.xs << c.stub.x();
                    g.ys << c.stub.y();
                }
            }
        }
        dedupe(g.xs);
        dedupe(g.ys);
        g.nx = g.xs.size();
        g.ny = g.ys.size();
        g.hBlocked.fill(0, g.nx * g.ny);
        g.vBlocked.fill(0, g.nx * g.ny);
        g.hUser.fill(0, g.nx * g.ny);
        g.vUser.fill(0, g.nx * g.ny);
        g.hEdge.fill(0, g.nx * g.ny);
        g.vEdge.fill(0, g.nx * g.ny);
        for (const Border &b : edges_) {
            if (b.horizontal) {
                for (int y = 0; y < g.ny; ++y) {
                    if (std::abs(g.ys[y] - b.c) >= kBorderRoom - 1) continue;
                    for (int x = 0; x + 1 < g.nx; ++x)
                        if (g.xs[x] < b.hi && g.xs[x + 1] > b.lo) g.hEdge[y * g.nx + x] = 1;
                }
            } else {
                for (int x = 0; x < g.nx; ++x) {
                    if (std::abs(g.xs[x] - b.c) >= kBorderRoom - 1) continue;
                    for (int y = 0; y + 1 < g.ny; ++y)
                        if (g.ys[y] < b.hi && g.ys[y + 1] > b.lo) g.vEdge[y * g.nx + x] = 1;
                }
            }
        }
        for (const QRectF &wall : walls) {
            // A flow may run along the clearance line, not inside it.
            const QRectF r = wall.adjusted(-clear + 1, -clear + 1, clear - 1, clear - 1);
            const int x0 = int(std::lower_bound(g.xs.begin(), g.xs.end(), r.left()) - g.xs.begin());
            const int x1 = int(std::upper_bound(g.xs.begin(), g.xs.end(), r.right()) - g.xs.begin()) - 1;
            const int y0 = int(std::lower_bound(g.ys.begin(), g.ys.end(), r.top()) - g.ys.begin());
            const int y1 = int(std::upper_bound(g.ys.begin(), g.ys.end(), r.bottom()) - g.ys.begin()) - 1;
            for (int y = y0; y <= y1; ++y)
                for (int x = std::max(0, x0 - 1); x <= x1 && x + 1 < g.nx; ++x)
                    g.hBlocked[y * g.nx + x] = 1;
            for (int x = x0; x <= x1; ++x)
                for (int y = std::max(0, y0 - 1); y <= y1 && y + 1 < g.ny; ++y)
                    g.vBlocked[y * g.nx + x] = 1;
        }
        // Flows that are already drawn count, so new ones avoid lying on
        // them and cross them as little as possible.
        const QSet<int> pending(waiting.begin(), waiting.end());
        for (int other = 0; other < d.edges.size(); ++other) {
            const auto &pts = d.edges[other].points;
            if (pending.contains(other) || pts.size() < 2 || d.edges[other].type == "bpmn:association")
                continue;
            for (int k = 0; k + 1 < pts.size(); ++k) {
                const QPointF a = pts[k], b = pts[k + 1];
                if (std::abs(a.y() - b.y()) < 0.5) {
                    const int y = g.iy(a.y());
                    if (y < 0) continue;
                    for (int x = 0; x + 1 < g.nx; ++x)
                        if (g.xs[x] >= std::min(a.x(), b.x()) - 0.5 && g.xs[x + 1] <= std::max(a.x(), b.x()) + 0.5 && !g.hUser[y * g.nx + x])
                            g.hUser[y * g.nx + x] = other + 1;
                } else if (std::abs(a.x() - b.x()) < 0.5) {
                    const int x = g.ix(a.x());
                    if (x < 0) continue;
                    for (int y = 0; y + 1 < g.ny; ++y)
                        if (g.ys[y] >= std::min(a.y(), b.y()) - 0.5 && g.ys[y + 1] <= std::max(a.y(), b.y()) + 0.5 && !g.vUser[y * g.nx + x])
                            g.vUser[y * g.nx + x] = other + 1;
                }
            }
        }
        QVector<int> failed;
        for (int index : waiting) {
            Edge &e = d.edges[index];
            const Node &s = *d.node(e.source), &t = *d.node(e.target);
            QVector<QPointF> path;
            if (search(g, d, index, candidates(d, e, s, true, clear), candidates(d, e, t, false, clear), &path)) {
                e.points = path;
                straighten(d, e);
                done << index;
            } else {
                failed << index;
            }
        }
        waiting = failed;
    }
    for (int index : waiting) {
        Edge &e = d.edges[index];
        e.points = fallback(*d.node(e.source), *d.node(e.target));
        done << index;
    }
    if (separateAfter)
        separate(d, done);
    else
        placeNames(d);
}

void separate(Diagram &d, const QVector<int> &movable) {
    struct Seg {
        bool horizontal;
        double c, lo, hi;
        int edge;
    };
    QVector<Seg> placed;
    auto collect = [&](int index, const QVector<QPointF> &pts) {
        for (int i = 0; i + 1 < pts.size(); ++i) {
            const QPointF a = pts[i], b = pts[i + 1];
            const bool h = std::abs(a.y() - b.y()) < 0.5, v = std::abs(a.x() - b.x()) < 0.5;
            if (h == v) continue;
            placed.append({h, h ? a.y() : a.x(), h ? std::min(a.x(), b.x()) : std::min(a.y(), b.y()),
                           h ? std::max(a.x(), b.x()) : std::max(a.y(), b.y()), index});
        }
    };
    auto visible = [&](const Edge &e) {
        const Node *s = d.node(e.source), *t = d.node(e.target);
        return s && t && !s->hidden() && !t->hidden() && e.points.size() >= 2;
    };
    const QSet<int> moving(movable.begin(), movable.end());
    for (int i = 0; i < d.edges.size(); ++i)
        if (!moving.contains(i) && visible(d.edges[i]) && d.edges[i].type != "bpmn:association")
            collect(i, d.edges[i].points);
    QVector<QRectF> walls;
    QVector<QString> wallIds;
    for (const auto &n : d.nodes)
        if (isObstacle(n)) {
            walls << n.rect.adjusted(-3, -3, 3, 3);
            wallIds << n.id;
        }

    const QVector<Border> frames = borders(d);
    for (int index : movable) {
        Edge &e = d.edges[index];
        if (!visible(e) || e.type == "bpmn:association" || e.type.startsWith("bpmn:data"))
            continue;
        const Node &s = *d.node(e.source), &t = *d.node(e.target);
        QVector<QPointF> pts = e.points;
        const int n = pts.size();
        // Two flows may share a line only if they leave the same shape or
        // arrive at the same shape.
        auto clash = [&](bool horizontal, double c, double lo, double hi) {
            for (const Seg &seg : placed) {
                if (seg.horizontal != horizontal || std::abs(seg.c - c) >= 6)
                    continue;
                if (std::min(hi, seg.hi) - std::max(lo, seg.lo) <= 2)
                    continue;
                const Edge &other = d.edges[seg.edge];
                if (other.source != e.source && other.target != e.target)
                    return true;
            }
            return false;
        };
        const double borderRoom = 9;
        bool movedStart = false, movedEnd = false;
        for (int i = 0; i + 1 < n; ++i) {
            const QPointF a = pts[i], b = pts[i + 1];
            const bool h = std::abs(a.y() - b.y()) < 0.5, v = std::abs(a.x() - b.x()) < 0.5;
            if (h == v) continue;
            const double c = h ? a.y() : a.x();
            const double lo = h ? std::min(a.x(), b.x()) : std::min(a.y(), b.y());
            const double hi = h ? std::max(a.x(), b.x()) : std::max(a.y(), b.y());
            // The stretch next to a shape belongs to its connection point;
            // only stretches in between are pulled away from borders.
            const bool inner = i > 0 && i < n - 2;
            const bool atBorder = inner && hi - lo > 12 && hugsBorder(frames, h, c, lo, hi, borderRoom);
            if (!clash(h, c, lo, hi) && !atBorder)
                continue;
            for (double off : {8.0, -8.0, 16.0, -16.0, 24.0, -24.0, 32.0, -32.0}) {
                const double c2 = c + off;
                // An end may slide along its side, unless the user put it there.
                auto endOk = [&](const Node &node, bool source) {
                    if (e.props.contains(source ? "sourceSide" : "targetSide")) return false;
                    const double mid = h ? node.rect.center().y() : node.rect.center().x();
                    const double half = (h ? node.rect.height() : node.rect.width()) / 2;
                    const double room = roundish(node) || diamondish(node) ? half * 0.45 : half - 8;
                    return std::abs(c2 - mid) <= room;
                };
                if (i == 0 && !endOk(s, true)) continue;
                if (i == n - 2 && !endOk(t, false)) continue;
                // The corners next to it must not fold back on themselves.
                auto neighbourOk = [&](const QPointF &outer, const QPointF &shared) {
                    const double before = h ? shared.y() - outer.y() : shared.x() - outer.x();
                    const double after = before + off;
                    return (before > 0) == (after > 0) && std::abs(after) >= 6;
                };
                if (i > 0 && !neighbourOk(pts[i - 1], a)) continue;
                if (i + 2 < n && !neighbourOk(pts[i + 2], b)) continue;
                const QRectF line = h ? QRectF(lo, c2 - 0.5, hi - lo, 1) : QRectF(c2 - 0.5, lo, 1, hi - lo);
                bool hitsWall = false;
                for (int w = 0; w < walls.size() && !hitsWall; ++w) {
                    if ((i == 0 && wallIds[w] == e.source) || (i == n - 2 && wallIds[w] == e.target))
                        continue;
                    hitsWall = walls[w].intersects(line);
                }
                if (hitsWall || clash(h, c2, lo, hi) || (inner && hugsBorder(frames, h, c2, lo, hi, borderRoom)))
                    continue;
                if (h) { pts[i].setY(c2); pts[i + 1].setY(c2); }
                else { pts[i].setX(c2); pts[i + 1].setX(c2); }
                movedStart |= i == 0;
                movedEnd |= i == n - 2;
                break;
            }
        }
        // An end that slid sideways is put back onto the outline.
        auto dock = [&](const Node &node, QPointF &end, const QPointF &next) {
            const bool vertical = std::abs(end.x() - next.x()) < 0.5;
            const int side = vertical ? (next.y() < end.y() ? Top : Bottom) : (next.x() < end.x() ? Left : Right);
            const double at = vertical ? (end.x() - node.rect.left()) / std::max(1.0, node.rect.width())
                                       : (end.y() - node.rect.top()) / std::max(1.0, node.rect.height());
            end = portPoint(node, side, at);
        };
        if (movedStart) dock(s, pts[0], pts[1]);
        if (movedEnd) dock(t, pts[n - 1], pts[n - 2]);
        e.points = pts;
        collect(index, pts);
    }
    placeNames(d);
}

}
