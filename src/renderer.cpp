#include "renderer.h"
#include <QFontMetricsF>

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLineF>
#include <QImage>
#include <QPageSize>
#include <QPdfWriter>
#include <QSvgGenerator>
#include <QTextLayout>
#include <algorithm>
#include <cmath>

namespace {

QColor mix(const QColor &a, const QColor &b, double t) {
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t);
}

QPen pen(const QColor &c, double w, Qt::PenStyle style = Qt::SolidLine) {
    QPen p(c, w, style, Qt::RoundCap, Qt::RoundJoin);
    return p;
}

QString prepared(QString t) {
    t.replace('\n', QChar::LineSeparator);
    return t;
}

QSizeF layoutText(QTextLayout &layout, double width, Qt::Alignment align) {
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    option.setAlignment(align & Qt::AlignHorizontal_Mask);
    layout.setTextOption(option);
    layout.beginLayout();
    double y = 0, w = 0;
    for (;;) {
        QTextLine line = layout.createLine();
        if (!line.isValid())
            break;
        line.setLineWidth(width);
        line.setPosition(QPointF(0, y));
        y += line.height();
        w = std::max(w, line.naturalTextWidth());
    }
    layout.endLayout();
    return {w, y};
}

void text(QPainter &p, const QRectF &r, const QString &t, const QFont &f, const QColor &c,
          Qt::Alignment align = Qt::AlignCenter) {
    if (t.isEmpty() || r.width() < 4)
        return;
    QTextLayout layout(prepared(t), f);
    const QSizeF size = layoutText(layout, r.width(), align);
    double y = r.top();
    if (align & Qt::AlignVCenter) y += (r.height() - size.height()) / 2;
    else if (align & Qt::AlignBottom) y += r.height() - size.height();
    p.setPen(c);
    layout.draw(&p, QPointF(r.left(), y));
}

void sideways(QPainter &p, const QRectF &r, const QString &t, const QFont &f, const QColor &c) {
    p.save();
    p.translate(r.left(), r.bottom());
    p.rotate(-90);
    text(p, QRectF(4, 0, r.height() - 8, r.width()), t, f, c);
    p.restore();
}

QPolygonF poly(const QPointF &c, double k, std::initializer_list<QPointF> pts) {
    QPolygonF out;
    for (const auto &pt : pts)
        out << QPointF(c.x() + pt.x() * k, c.y() + pt.y() * k);
    return out;
}

void envelope(QPainter &p, const QRectF &r, const QColor &line, const QColor &fill, bool filled) {
    p.setPen(pen(filled ? fill : line, 1.2));
    p.setBrush(filled ? line : fill);
    p.drawRect(r);
    p.drawPolyline(QPolygonF{r.topLeft(), QPointF(r.center().x(), r.center().y() + r.height() * 0.08), r.topRight()});
}

void eventIcon(QPainter &p, const QString &def, const QPointF &c, double r, bool filled, const QColor &col, const QColor &fill) {
    const double k = r * 0.58;
    p.setPen(pen(col, 1.3));
    p.setBrush(filled ? QBrush(col) : QBrush(fill));
    if (def == "message") {
        envelope(p, QRectF(c.x() - k, c.y() - k * 0.68, 2 * k, 1.36 * k), col, fill, filled);
    } else if (def == "timer") {
        p.setBrush(fill);
        p.drawEllipse(c, k, k);
        for (int i = 0; i < 12; ++i) {
            const double a = i * M_PI / 6;
            p.drawLine(QPointF(c.x() + std::cos(a) * k * 0.78, c.y() + std::sin(a) * k * 0.78),
                       QPointF(c.x() + std::cos(a) * k, c.y() + std::sin(a) * k));
        }
        p.drawPolyline(QPolygonF{QPointF(c.x(), c.y() - k * 0.62), c, QPointF(c.x() + k * 0.45, c.y())});
    } else if (def == "error") {
        p.drawPolygon(poly(c, k, {{-0.85, 0.8}, {-0.3, -0.75}, {0.2, 0.05}, {0.85, -0.8}, {0.3, 0.75}, {-0.2, -0.05}}));
    } else if (def == "escalation") {
        p.drawPolygon(poly(c, k, {{0, -0.95}, {0.7, 0.85}, {0, 0.1}, {-0.7, 0.85}}));
    } else if (def == "signal") {
        p.drawPolygon(poly(c, k, {{0, -0.9}, {0.95, 0.7}, {-0.95, 0.7}}));
    } else if (def == "conditional") {
        p.setBrush(fill);
        p.drawRect(QRectF(c.x() - k * 0.7, c.y() - k * 0.85, k * 1.4, k * 1.7));
        for (int i = 0; i < 4; ++i) {
            const double y = c.y() - k * 0.55 + i * k * 0.37;
            p.drawLine(QPointF(c.x() - k * 0.45, y), QPointF(c.x() + k * 0.45, y));
        }
    } else if (def == "link") {
        p.drawPolygon(poly(c, k, {{-0.9, -0.3}, {0.15, -0.3}, {0.15, -0.8}, {0.95, 0}, {0.15, 0.8}, {0.15, 0.3}, {-0.9, 0.3}}));
    } else if (def == "compensate") {
        p.drawPolygon(poly(c, k, {{-0.95, 0}, {-0.15, -0.65}, {-0.15, 0.65}}));
        p.drawPolygon(poly(c, k, {{-0.15, 0}, {0.65, -0.65}, {0.65, 0.65}}));
    } else if (def == "cancel") {
        p.setPen(pen(col, 3));
        p.drawLine(QPointF(c.x() - k * 0.7, c.y() - k * 0.7), QPointF(c.x() + k * 0.7, c.y() + k * 0.7));
        p.drawLine(QPointF(c.x() - k * 0.7, c.y() + k * 0.7), QPointF(c.x() + k * 0.7, c.y() - k * 0.7));
    } else if (def == "terminate") {
        p.setBrush(col);
        p.drawEllipse(c, k * 0.95, k * 0.95);
    } else if (def == "multiple") {
        QPolygonF pentagon;
        for (int i = 0; i < 5; ++i)
            pentagon << QPointF(c.x() + std::sin(i * 2 * M_PI / 5) * k, c.y() - std::cos(i * 2 * M_PI / 5) * k);
        p.drawPolygon(pentagon);
    } else if (def == "parallelMultiple") {
        p.setPen(pen(col, 3));
        p.drawLine(QPointF(c.x() - k, c.y()), QPointF(c.x() + k, c.y()));
        p.drawLine(QPointF(c.x(), c.y() - k), QPointF(c.x(), c.y() + k));
    }
}

void taskIcon(QPainter &p, const QString &type, const QRectF &b, const QColor &col, const QColor &fill) {
    const QPointF c = b.center();
    p.setPen(pen(col, 1.2));
    p.setBrush(Qt::NoBrush);
    if (type == "bpmn:userTask") {
        p.drawEllipse(QPointF(c.x(), b.top() + 4.5), 3.4, 3.4);
        QPainterPath body;
        body.moveTo(b.left() + 1.5, b.bottom());
        body.cubicTo(b.left() + 1.5, b.top() + 8, b.right() - 1.5, b.top() + 8, b.right() - 1.5, b.bottom());
        p.drawPath(body);
    } else if (type == "bpmn:serviceTask") {
        for (int i = 0; i < 8; ++i) {
            const double a = i * M_PI / 4;
            p.drawLine(QPointF(c.x() + std::cos(a) * 4.6, c.y() + std::sin(a) * 4.6),
                       QPointF(c.x() + std::cos(a) * 7.4, c.y() + std::sin(a) * 7.4));
        }
        p.setBrush(fill);
        p.drawEllipse(c, 5, 5);
        p.drawEllipse(c, 1.9, 1.9);
    } else if (type == "bpmn:scriptTask") {
        QPainterPath sheet;
        sheet.moveTo(b.left() + 4, b.top() + 1);
        sheet.lineTo(b.right() - 1, b.top() + 1);
        sheet.cubicTo(b.right() - 5, b.top() + 6, b.right() + 1, b.bottom() - 6, b.right() - 4, b.bottom() - 1);
        sheet.lineTo(b.left() + 1, b.bottom() - 1);
        sheet.cubicTo(b.left() + 5, b.bottom() - 6, b.left() - 1, b.top() + 6, b.left() + 4, b.top() + 1);
        p.drawPath(sheet);
        for (int i = 0; i < 3; ++i)
            p.drawLine(QPointF(b.left() + 5, b.top() + 5 + i * 3.2), QPointF(b.right() - 5, b.top() + 5 + i * 3.2));
    } else if (type == "bpmn:sendTask" || type == "bpmn:receiveTask") {
        envelope(p, QRectF(b.left() + 0.5, b.top() + 2.5, 15, 10.5), col, fill, type == "bpmn:sendTask");
    } else if (type == "bpmn:manualTask") {
        QPainterPath hand;
        hand.addRoundedRect(QRectF(b.left() + 1, b.top() + 5, 14, 8), 3, 3);
        p.drawPath(hand);
        p.drawLine(QPointF(b.left() + 4, b.top() + 5), QPointF(b.left() + 8, b.top() + 1.5));
        p.drawLine(QPointF(b.left() + 8, b.top() + 1.5), QPointF(b.left() + 10.5, b.top() + 5));
        for (int i = 0; i < 2; ++i)
            p.drawLine(QPointF(b.left() + 8, b.top() + 7.7 + i * 2.6), QPointF(b.left() + 15, b.top() + 7.7 + i * 2.6));
    } else if (type == "bpmn:businessRuleTask") {
        const QRectF t(b.left() + 0.5, b.top() + 2, 15, 12);
        p.setBrush(fill);
        p.drawRect(t);
        p.fillRect(QRectF(t.left(), t.top(), t.width(), 3.6), col);
        p.drawLine(QPointF(t.left(), t.top() + 7.8), QPointF(t.right(), t.top() + 7.8));
        p.drawLine(QPointF(t.left() + 5, t.top() + 3.6), QPointF(t.left() + 5, t.bottom()));
    }
}

void cylinder(QPainter &p, const QRectF &r) {
    const double ry = std::min(r.height() * 0.14, 12.0);
    QPainterPath body;
    body.moveTo(r.left(), r.top() + ry);
    body.arcTo(QRectF(r.left(), r.top(), r.width(), 2 * ry), 180, -180);
    body.lineTo(r.right(), r.bottom() - ry);
    body.arcTo(QRectF(r.left(), r.bottom() - 2 * ry, r.width(), 2 * ry), 0, -180);
    body.closeSubpath();
    p.drawPath(body);
    p.setBrush(Qt::NoBrush);
    p.drawArc(QRectF(r.left(), r.top(), r.width(), 2 * ry), 180 * 16, 180 * 16);
}

QPolygonF diamond(const QRectF &r) {
    return QPolygonF{QPointF(r.center().x(), r.top()), QPointF(r.right(), r.center().y()),
                     QPointF(r.center().x(), r.bottom()), QPointF(r.left(), r.center().y())};
}

int depthOf(const Diagram &d, const Node &n) {
    int depth = 0;
    for (const Node *up = d.node(n.parent); up && depth < 32; up = d.node(up->parent))
        ++depth;
    return depth;
}

bool expanded(const Node &n) {
    return Types::isSubProcess(n.type) && !n.props.value("collapsed").toBool() && n.rect.width() > 180;
}

void arrow(QPainter &p, const QPointF &from, const QPointF &tip, const QColor &line, const QColor &fill, int kind) {
    const double len = std::hypot(tip.x() - from.x(), tip.y() - from.y());
    if (len < 0.01)
        return;
    const QPointF u((tip.x() - from.x()) / len, (tip.y() - from.y()) / len), n(-u.y(), u.x());
    const QPointF base = tip - u * 11, a = base + n * 4.2, b = base - n * 4.2;
    p.setPen(pen(line, 1.4));
    if (kind == 2) {  // open, for data
        p.drawPolyline(QPolygonF{a, tip, b});
    } else {
        p.setBrush(kind == 1 ? fill : line);
        p.drawPolygon(QPolygonF{a, tip, b});
    }
}

struct Upright {
    double x, top, bottom;
    int edge;
};

// The line of a flow with rounded corners, and a small bridge wherever it
// passes over another flow, so a crossing is never mistaken for a junction.
QPainterPath bridgedPath(const Edge &e, int index, const QVector<Upright> &uprights) {
    QPainterPath path;
    const auto &pts = e.points;
    if (pts.size() < 2)
        return path;
    auto radius = [&](int corner) {
        if (corner <= 0 || corner >= pts.size() - 1) return 0.0;
        const double la = QLineF(pts[corner - 1], pts[corner]).length(), lb = QLineF(pts[corner], pts[corner + 1]).length();
        const double r = std::min({8.0, la / 2, lb / 2});
        return r < 0.5 ? 0.0 : r;
    };
    path.moveTo(pts.first());
    for (int i = 0; i + 1 < pts.size(); ++i) {
        const QPointF a = pts[i], b = pts[i + 1];
        const double len = QLineF(a, b).length();
        if (len < 0.01) continue;
        const QPointF u = (b - a) / len;
        const QPointF from = a + u * radius(i), to = b - u * radius(i + 1);
        if (std::abs(a.y() - b.y()) < 0.5) {
            const double dir = b.x() > a.x() ? 1 : -1;
            QVector<double> hops;
            for (const Upright &v : uprights)
                if (v.edge != index && (v.x - from.x()) * dir > 7 && (to.x() - v.x) * dir > 7 && a.y() > v.top + 3 && a.y() < v.bottom - 3)
                    hops << v.x;
            std::sort(hops.begin(), hops.end(), [dir](double l, double r) { return dir > 0 ? l < r : l > r; });
            double last = from.x() - dir * 100;
            for (double x : hops) {
                if (std::abs(x - last) < 11) continue;
                last = x;
                path.lineTo(x - dir * 4.5, a.y());
                path.arcTo(QRectF(x - 4.5, a.y() - 4.5, 9, 9), dir > 0 ? 180 : 0, dir > 0 ? -180 : 180);
            }
        }
        path.lineTo(to);
        if (i + 2 < pts.size() && radius(i + 1) > 0) {
            const QPointF c = pts[i + 2] - b;
            const double lc = std::hypot(c.x(), c.y());
            path.quadTo(b, b + c / lc * radius(i + 1));
        }
    }
    return path;
}

void paintEdge(QPainter &p, const Diagram &d, const Edge &e, const Style &s, int index, const QVector<Upright> &uprights) {
    const Node *src = d.node(e.source), *dst = d.node(e.target);
    if (!src || !dst || src->hidden() || dst->hidden() || e.points.size() < 2)
        return;
    const QColor own = d.colorOf(e.props);
    const QColor line = own.isValid() ? own : mix(s.stroke, s.background, 0.12);
    const bool dashed = e.type == "dmn:knowledgeRequirement" || e.type == "dmn:authorityRequirement";
    const bool message = e.type == "bpmn:messageFlow" || dashed;
    const bool dotted = e.type == "bpmn:association" || e.type.startsWith("bpmn:data") || e.type == "cmmn:connector";
    QPen stroke = pen(line, own.isValid() ? 2.0 : 1.5);
    if (message) stroke.setDashPattern({5, 4});
    if (dotted) stroke.setDashPattern({0.5, 3.5});
    stroke.setCapStyle(dotted ? Qt::RoundCap : Qt::FlatCap);
    p.setPen(stroke);
    p.setBrush(Qt::NoBrush);
    p.drawPath(bridgedPath(e, index, uprights));

    const QPointF first = e.points.first(), second = e.points[1];
    const QPointF last = e.points.last(), prev = e.points[e.points.size() - 2];
    if (e.type == "bpmn:association") {
        const QString direction = e.props.value("_attrs").toMap().value("associationDirection").toString();
        if (direction == "One" || direction == "Both") arrow(p, prev, last, line, s.background, 2);
        if (direction == "Both") arrow(p, second, first, line, s.background, 2);
    } else if (e.type == "dmn:authorityRequirement") {
        p.setPen(Qt::NoPen);
        p.setBrush(line);
        p.drawEllipse(last, 4, 4);
        return;
    } else if (e.type == "cmmn:connector") {
        return;
    } else {
        arrow(p, prev, last, line, s.background, dashed ? 2 : message ? 1 : dotted ? 2 : 0);
    }
    const double len = std::hypot(second.x() - first.x(), second.y() - first.y());
    if (len < 1)
        return;
    const QPointF u((second.x() - first.x()) / len, (second.y() - first.y()) / len), n(-u.y(), u.x());
    p.setPen(pen(line, 1.4));
    if (dashed) {
        return;
    } else if (message) {
        p.setBrush(s.background);
        p.drawEllipse(first + u * 4.5, 4.5, 4.5);
    } else if (e.props.value("default").toBool()) {
        const QPointF m = first + u * 10;
        p.drawLine(m - u * 3 + n * 5, m + u * 3 - n * 5);
    } else if (e.props.value("conditional").toBool() && !Types::isGateway(src->type)) {
        p.setBrush(s.background);
        p.drawPolygon(QPolygonF{first, first + u * 7 + n * 4, first + u * 14, first + u * 7 - n * 4});
    }
}

}

Style Style::darkStyle(const QColor &accent) {
    Style s;
    s.dark = true;
    s.background = QColor("#111114");
    s.surface = QColor("#1e1e24");
    s.lane = QColor("#16161a");
    s.header = QColor("#202027");
    s.stroke = QColor("#c9cad3");
    s.text = QColor("#ededf2");
    s.muted = QColor("#8d8e99");
    s.accent = accent;
    s.start = QColor("#5fd38d");
    s.end = QColor("#ff6b6b");
    s.intermediate = QColor("#6fb1ff");
    s.gateway = QColor("#f5c451");
    s.task = QColor("#a9afc2");
    s.data = QColor("#b89cff");
    s.epcEvent = QColor("#ff7ac6");
    s.epcFunction = QColor("#5fd38d");
    s.epcOrg = QColor("#f5c451");
    s.epcSystem = QColor("#6fb1ff");
    return s;
}

Style Style::lightStyle(const QColor &accent) {
    Style s;
    s.dark = false;
    s.background = QColor("#ffffff");
    s.surface = QColor("#ffffff");
    s.lane = QColor("#ffffff");
    s.header = QColor("#f1f2f5");
    s.stroke = QColor("#2a2c33");
    s.text = QColor("#16171a");
    s.muted = QColor("#5c6068");
    s.accent = accent;
    s.start = QColor("#1c8f4d");
    s.end = QColor("#cf2f2f");
    s.intermediate = QColor("#2563a8");
    s.gateway = QColor("#a86a12");
    s.task = QColor("#2a2c33");
    s.data = QColor("#6841b8");
    s.epcEvent = QColor("#b8237c");
    s.epcFunction = QColor("#1c8f4d");
    s.epcOrg = QColor("#a86a12");
    s.epcSystem = QColor("#2563a8");
    return s;
}

namespace Render {

QFont font(int pixelSize, bool bold) {
    QFont f;
    f.setPixelSize(pixelSize);
    f.setBold(bold);
    // The drawing is scaled freely, so glyphs must not snap to the pixel
    // grid of one zoom level.
    f.setHintingPreference(QFont::PreferNoHinting);
    return f;
}

QSizeF measure(const QString &t, double width, int pixelSize) {
    QTextLayout layout(prepared(t), font(pixelSize));
    return layoutText(layout, width, Qt::AlignLeft);
}

QPainterPath edgePath(const Edge &e) {
    QPainterPath path;
    const auto &pts = e.points;
    if (pts.size() < 2)
        return path;
    path.moveTo(pts.first());
    for (int i = 1; i + 1 < pts.size(); ++i) {
        const QPointF a = pts[i - 1], c = pts[i], b = pts[i + 1];
        const double la = std::hypot(c.x() - a.x(), c.y() - a.y()), lb = std::hypot(b.x() - c.x(), b.y() - c.y());
        const double r = std::min({8.0, la / 2, lb / 2});
        if (r < 0.5) {
            path.lineTo(c);
            continue;
        }
        path.lineTo(c - (c - a) / la * r);
        path.quadTo(c, c + (b - c) / lb * r);
    }
    path.lineTo(pts.last());
    return path;
}

QRectF nodeLabelRect(const Node &n) {
    if (n.name.isEmpty() || !Types::labelOutside(n.type))
        return {};
    const double w = 116;
    const QSizeF size = measure(n.name, w, 11);
    const double x = n.rect.center().x() - w / 2;
    if (n.props.value("labelPos").toString() == "top")
        return QRectF(x, n.rect.top() - 5 - size.height(), w, size.height());
    return QRectF(x, n.rect.bottom() + 5, w, size.height());
}

// Places for a flow's label, best first: along the first long stretch near
// its start, then along the longer stretches, on either side of the line.
static QVector<QRectF> labelSpots(const Edge &e, double w, double h) {
    QVector<QRectF> spots;
    QVector<int> order;
    for (int i = 0; i + 1 < e.points.size() && i < 3; ++i) {
        const QPointF a = e.points[i], b = e.points[i + 1];
        if (std::abs(a.y() - b.y()) < 0.5 && std::abs(b.x() - a.x()) >= 60) {
            order << i;
            break;
        }
    }
    QVector<int> byLength;
    for (int i = 0; i + 1 < e.points.size(); ++i) byLength << i;
    std::stable_sort(byLength.begin(), byLength.end(), [&](int x, int y) {
        return QLineF(e.points[x], e.points[x + 1]).length() > QLineF(e.points[y], e.points[y + 1]).length();
    });
    for (int i : byLength)
        if (!order.contains(i)) order << i;
    for (int i : order) {
        const QPointF a = e.points[i], b = e.points[i + 1];
        if (std::abs(a.y() - b.y()) < 0.5) {
            const double len = std::abs(b.x() - a.x()), dir = b.x() > a.x() ? 1 : -1;
            QVector<double> centres{(a.x() + b.x()) / 2};
            if (len >= w + 30) {
                centres.prepend(a.x() + dir * (w / 2 + 14));
                centres << b.x() - dir * (w / 2 + 18);
            }
            for (double cx : centres) {
                spots << QRectF(cx - w / 2, a.y() - 5 - h, w, h);
                spots << QRectF(cx - w / 2, a.y() + 5, w, h);
            }
        } else if (std::abs(a.x() - b.x()) < 0.5) {
            const double len = std::abs(b.y() - a.y()), dir = b.y() > a.y() ? 1 : -1;
            QVector<double> centres{(a.y() + b.y()) / 2};
            if (len >= h + 40) centres << a.y() + dir * (h / 2 + 14) << b.y() - dir * (h / 2 + 18);
            for (double cy : centres) {
                spots << QRectF(a.x() + 7, cy - h / 2, w, h);
                spots << QRectF(a.x() - 7 - w, cy - h / 2, w, h);
            }
        } else {
            spots << QRectF((a.x() + b.x()) / 2 - w / 2, (a.y() + b.y()) / 2 - h - 4, w, h);
        }
    }
    return spots;
}

QRectF edgeLabelRect(const Edge &e) {
    if (e.name.isEmpty() || e.points.size() < 2)
        return {};
    const QSizeF size = measure(e.name, 130, 11);
    return labelSpots(e, size.width() + 2, size.height()).value(0);
}

// Labels for all flows at once, each on the first spot that covers neither
// a shape, nor another label, nor somebody else's line.
QHash<QString, QRectF> edgeLabels(const Diagram &d) {
    QVector<QRectF> taken;
    for (const auto &n : d.nodes) {
        if (n.hidden() || Types::isContainer(n.type) || Types::isGroup(n.type) || expanded(n))
            continue;
        taken << n.rect;
        const QRectF label = nodeLabelRect(n);
        if (!label.isNull()) taken << label;
    }
    auto shown = [&](const Edge &e) {
        const Node *s = d.node(e.source), *t = d.node(e.target);
        return s && t && !s->hidden() && !t->hidden() && e.points.size() >= 2;
    };
    QVector<QRectF> lines;
    QVector<int> lineOwner;
    for (int i = 0; i < d.edges.size(); ++i) {
        if (!shown(d.edges[i])) continue;
        const auto &pts = d.edges[i].points;
        for (int k = 0; k + 1 < pts.size(); ++k) {
            lines << QRectF(pts[k], pts[k + 1]).normalized().adjusted(-1, -1, 1, 1);
            lineOwner << i;
        }
    }
    QHash<QString, QRectF> result;
    for (int i = 0; i < d.edges.size(); ++i) {
        const Edge &e = d.edges[i];
        if (e.name.isEmpty() || !shown(e))
            continue;
        const QSizeF size = measure(e.name, 130, 11);
        const QVector<QRectF> spots = labelSpots(e, size.width() + 2, size.height());
        QRectF chosen = spots.value(0);
        for (int pass = 0; pass < 2; ++pass) {
            bool found = false;
            for (const QRectF &spot : spots) {
                const QRectF box = spot.adjusted(-3, -2, 3, 2);
                bool free = true;
                for (const QRectF &r : taken)
                    if (r.intersects(box)) { free = false; break; }
                // The second pass settles for lying across a line.
                for (int k = 0; free && pass == 0 && k < lines.size(); ++k)
                    free = lineOwner[k] == i || !lines[k].intersects(box);
                if (free) {
                    chosen = spot;
                    found = true;
                    break;
                }
            }
            if (found) break;
        }
        taken << chosen;
        result.insert(e.id, chosen);
    }
    return result;
}

QColor stickerColor(const QString &name) {
    static const QHash<QString, QColor> colors{{"yellow", "#FBE56F"}, {"green", "#BFE8A6"}, {"blue", "#A8D3F5"},
                                               {"pink", "#F7B6CB"}, {"orange", "#FBC58B"}};
    return colors.value(name, colors.value("yellow"));
}

// The small mark that says: there is more written down about this one.
void paintBadge(QPainter &p, const QPointF &c, const Style &s) {
    p.setPen(QPen(s.background, 1.5));
    p.setBrush(s.accent);
    p.drawEllipse(c, 7.5, 7.5);
    p.setPen(QPen(s.accent.lightnessF() > 0.55 ? QColor("#1c1c1e") : QColor(Qt::white), 1.4, Qt::SolidLine, Qt::RoundCap));
    for (int i = -1; i <= 1; ++i)
        p.drawLine(QPointF(c.x() - 3.5, c.y() + i * 3), QPointF(c.x() + (i == 1 ? 1.0 : 3.5), c.y() + i * 3));
}

// A shape with a colour of its own is drawn as usual, with every colour
// that says "what kind of shape" replaced by that one.
Style recolored(const Style &base, const QColor &own) {
    Style s = base;
    s.start = s.end = s.intermediate = s.gateway = s.task = s.data = own;
    s.epcEvent = s.epcFunction = s.epcOrg = s.epcSystem = own;
    s.surface = mix(base.surface, own, base.dark ? 0.2 : 0.12);
    s.header = mix(base.header, own, base.dark ? 0.38 : 0.3);
    s.lane = mix(base.lane, own, base.dark ? 0.1 : 0.06);
    s.muted = mix(base.muted, own, 0.75);
    return s;
}

// The mark for "there is more behind this": a small tab that names what a
// click or double click opens. An arrow leads away from the diagram, a
// chevron folds something open or shut in place.
enum class Drill { Away, Open, Shut };

double drillWidth(const QString &label) {
    return QFontMetricsF(font(9, true)).horizontalAdvance(label) + (label.isEmpty() ? 16 : 23);
}

void paintDrillMark(QPainter &p, const QRectF &box, const QString &label, Drill kind, const Style &s) {
    // Bright accents (the default yellow) take dark writing.
    const double bright = 0.299 * s.accent.redF() + 0.587 * s.accent.greenF() + 0.114 * s.accent.blueF();
    const QColor ink = bright > 0.6 ? QColor("#1c1c1e") : QColor(Qt::white);
    p.setPen(QPen(s.background, 1.5));
    p.setBrush(s.accent);
    p.drawRoundedRect(box, 3.5, 3.5);
    p.setPen(ink);
    p.setFont(font(9, true));
    p.drawText(box.adjusted(5, 0, -14, 0), Qt::AlignVCenter | Qt::AlignLeft, label);
    const QPointF c(box.right() - 8, box.center().y());
    p.setPen(QPen(ink, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (kind == Drill::Away) {
        p.drawLine(QPointF(c.x() - 3, c.y() + 3), QPointF(c.x() + 3, c.y() - 3));
        p.drawPolyline(QPolygonF{QPointF(c.x() - 1, c.y() - 3), QPointF(c.x() + 3, c.y() - 3), QPointF(c.x() + 3, c.y() + 1)});
    } else {
        const double tip = kind == Drill::Open ? 2 : -2;
        p.drawPolyline(QPolygonF{QPointF(c.x() - 3.5, c.y() - tip), QPointF(c.x(), c.y() + tip), QPointF(c.x() + 3.5, c.y() - tip)});
    }
}

// What the tab says: the notation behind a link, the number of rules in a
// decision table, or the number of steps folded into a sub-process.
QString drillLabel(const Diagram &d, const Node &n, bool *has) {
    *has = true;
    const QString link = n.props.value("link").toString();
    if (!link.isEmpty()) {
        if (Types::isContainer(n.type))
            return {};
        const QString suffix = QFileInfo(link.section('?', 0, 0)).suffix().toLower();
        if (suffix == "dmn" || suffix == "cmmn") return suffix.toUpper();
        if (suffix == "bpmn" || suffix == "bpmn2") return "BPMN";
        if (suffix == "swim") return "SWIM";
        if (suffix == "md" || suffix == "markdown" || suffix == "txt") return "TXT";
        return suffix.size() >= 2 && suffix.size() <= 4 && !link.contains("://") ? suffix.toUpper() : QString();
    }
    if (n.type == "dmn:decision" && n.props.contains("table"))
        return "≡ " + QString::number(n.props.value("table").toMap().value("rules").toList().size());
    if (Types::isSubProcess(n.type) && n.props.value("collapsed").toBool()) {
        const int inside = d.stepsInside(n.id);
        if (inside > 0)
            return "+" + QString::number(inside);
    }
    *has = false;
    return {};
}

void paintNode(QPainter &p, const Diagram &d, const Node &n, const Style &base) {
    const QColor own = d.colorOf(n.props);
    const Style s = own.isValid() ? recolored(base, own) : base;
    const QRectF r = n.rect;
    const QPointF c = r.center();
    const QString &t = n.type;
    const QColor soft = own.isValid() ? own : mix(s.stroke, s.background, 0.45);
    auto tint = [&](const QColor &col) { return mix(s.surface, col, s.dark ? 0.16 : 0.09); };
    auto inside = [&](const QRectF &box, int px = 12) { text(p, box, n.name, font(px), s.text); };
    auto outside = [&] {
        const QRectF label = nodeLabelRect(n);
        if (!label.isNull())
            text(p, label, n.name, font(11), s.text, Qt::AlignHCenter | Qt::AlignTop);
    };

    if (t == "bpmn:participant" || t == "bpmn:lane") {
        const bool pool = t == "bpmn:participant";
        const bool horizontal = n.props.value("horizontal", true).toBool();
        const Node *parent = d.node(n.parent);
        const bool top = pool || !parent;
        p.setPen(Qt::NoPen);
        if (top) {
            p.setBrush(s.lane);
            p.drawRect(r);
        }
        const QRectF head = horizontal ? QRectF(r.left(), r.top(), 30, r.height()) : QRectF(r.left(), r.top(), r.width(), 30);
        p.setBrush(pool ? s.header : mix(s.lane, s.header, 0.6));
        p.drawRect(head);
        p.setPen(pen(soft, 1.2));
        p.setBrush(Qt::NoBrush);
        p.drawRect(r);
        if (pool) {
            if (horizontal) p.drawLine(head.topRight(), head.bottomRight());
            else p.drawLine(head.bottomLeft(), head.bottomRight());
        }
        if (horizontal) sideways(p, head, n.name, font(pool ? 12 : 11, pool), s.text);
        else text(p, head, n.name, font(pool ? 12 : 11, pool), s.text);
    } else if (Types::isEvent(t)) {
        const double rad = r.width() / 2;
        const QColor col = t == "bpmn:startEvent" ? s.start : t == "bpmn:endEvent" ? s.end : s.intermediate;
        const QColor fill = tint(col);
        const bool dashed = n.props.contains("interrupting") && !n.props.value("interrupting").toBool();
        QPen line = pen(col, t == "bpmn:endEvent" ? 3.2 : 1.6);
        if (dashed) line.setDashPattern({3, 2.4});
        p.setPen(line);
        p.setBrush(fill);
        p.drawEllipse(c, rad, r.height() / 2);
        if (t != "bpmn:startEvent" && t != "bpmn:endEvent") {
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(c, rad - 3.2, r.height() / 2 - 3.2);
        }
        eventIcon(p, n.props.value("eventDefinition").toString(), c, rad,
                  t == "bpmn:endEvent" || t == "bpmn:intermediateThrowEvent", col, fill);
        outside();
    } else if (Types::isGateway(t)) {
        const QColor col = s.gateway, fill = tint(col);
        p.setPen(pen(col, 1.6));
        p.setBrush(fill);
        p.drawPolygon(diamond(r));
        const double k = r.width() * 0.2;
        if (t == "bpmn:exclusiveGateway") {
            p.setPen(pen(col, 2.8));
            p.drawLine(QPointF(c.x() - k * 0.8, c.y() - k), QPointF(c.x() + k * 0.8, c.y() + k));
            p.drawLine(QPointF(c.x() - k * 0.8, c.y() + k), QPointF(c.x() + k * 0.8, c.y() - k));
        } else if (t == "bpmn:parallelGateway") {
            p.setPen(pen(col, 3));
            p.drawLine(QPointF(c.x() - k * 1.25, c.y()), QPointF(c.x() + k * 1.25, c.y()));
            p.drawLine(QPointF(c.x(), c.y() - k * 1.25), QPointF(c.x(), c.y() + k * 1.25));
        } else if (t == "bpmn:inclusiveGateway") {
            p.setPen(pen(col, 2.8));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(c, k * 1.15, k * 1.15);
        } else if (t == "bpmn:eventBasedGateway") {
            p.setPen(pen(col, 1.2));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(c, k * 1.45, k * 1.45);
            p.drawEllipse(c, k * 1.15, k * 1.15);
            eventIcon(p, "multiple", c, k * 1.25, false, col, fill);
        } else if (t == "bpmn:complexGateway") {
            p.setPen(pen(col, 2.6));
            for (int i = 0; i < 4; ++i) {
                const double a = i * M_PI / 4;
                p.drawLine(QPointF(c.x() - std::cos(a) * k * 1.2, c.y() - std::sin(a) * k * 1.2),
                           QPointF(c.x() + std::cos(a) * k * 1.2, c.y() + std::sin(a) * k * 1.2));
            }
        }
        outside();
    } else if (Types::isActivity(t)) {
        const bool open = expanded(n);
        const bool sub = Types::isSubProcess(t);
        QPen line = pen(s.task, t == "bpmn:callActivity" ? 3.2 : 1.6);
        if (n.props.value("triggeredByEvent").toBool()) line.setDashPattern({1, 3});
        p.setPen(line);
        p.setBrush(open ? s.lane : s.surface);
        p.drawRoundedRect(r, 10, 10);
        if (t == "bpmn:transaction") {
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(r.adjusted(3.5, 3.5, -3.5, -3.5), 7, 7);
        }
        const bool icon = !sub && t != "bpmn:task" && t != "bpmn:callActivity";
        if (icon)
            taskIcon(p, t, QRectF(r.left() + 8, r.top() + 8, 16, 16), s.task, s.surface);
        QStringList markers;
        const QString marker = n.props.value("marker").toString();
        if (!marker.isEmpty()) markers << marker;
        if (sub && !open) markers << "plus";
        if (t == "bpmn:adHocSubProcess") markers << "adhoc";
        double mx = c.x() - markers.size() * 9.0 + 2;
        for (const QString &m : markers) {
            const QRectF box(mx, r.bottom() - 19, 14, 14);
            p.setPen(pen(s.task, 1.3));
            p.setBrush(Qt::NoBrush);
            if (m == "plus") {
                p.drawRect(box);
                p.drawLine(QPointF(box.left() + 3, box.center().y()), QPointF(box.right() - 3, box.center().y()));
                p.drawLine(QPointF(box.center().x(), box.top() + 3), QPointF(box.center().x(), box.bottom() - 3));
            } else if (m == "loop") {
                p.drawArc(box.adjusted(1.5, 1.5, -1.5, -1.5), -60 * 16, 300 * 16);
                p.drawLine(QPointF(box.center().x() + 1, box.bottom() - 1.5), QPointF(box.center().x() + 5, box.bottom() - 5));
            } else if (m == "adhoc") {
                text(p, box.adjusted(-3, -4, 3, 2), "~", font(15, true), s.task);
            } else {
                for (int i = 0; i < 3; ++i) {
                    const double o = 3 + i * 4;
                    if (m == "parallel") p.drawLine(QPointF(box.left() + o, box.top() + 1), QPointF(box.left() + o, box.bottom() - 1));
                    else p.drawLine(QPointF(box.left() + 1, box.top() + o), QPointF(box.right() - 1, box.top() + o));
                }
            }
            mx += 18;
        }
        if (open) text(p, QRectF(r.left() + 10, r.top() + 8, r.width() - 20, 20), n.name, font(12, true), s.text, Qt::AlignLeft | Qt::AlignTop);
        else inside(r.adjusted(4, icon ? 14 : 4, -4, markers.isEmpty() ? -4 : -18));
    } else if (t == "bpmn:dataObjectReference") {
        QPainterPath page;
        page.moveTo(r.topLeft());
        page.lineTo(r.right() - 10, r.top());
        page.lineTo(r.right(), r.top() + 10);
        page.lineTo(r.bottomRight());
        page.lineTo(r.bottomLeft());
        page.closeSubpath();
        p.setPen(pen(s.data, 1.5));
        p.setBrush(tint(s.data));
        p.drawPath(page);
        p.drawPolyline(QPolygonF{QPointF(r.right() - 10, r.top()), QPointF(r.right() - 10, r.top() + 10), QPointF(r.right(), r.top() + 10)});
        outside();
    } else if (t == "bpmn:dataStoreReference" || t == "flow:database") {
        p.setPen(pen(s.data, 1.5));
        p.setBrush(tint(s.data));
        cylinder(p, r);
        if (t == "flow:database") inside(r.adjusted(4, r.height() * 0.25, -4, -2), 11);
        else outside();
    } else if (t == "bpmn:textAnnotation" && n.props.contains("sticker")) {
        // A sticky note keeps its paper colour and dark writing in both
        // modes, like a real one on any desk.
        const QColor paper = own.isValid() ? mix(own, QColor(Qt::white), 0.45) : stickerColor(n.props.value("sticker").toString());
        const double fold = std::min(16.0, std::min(r.width(), r.height()) / 3);
        QPainterPath sheet;
        sheet.moveTo(r.topLeft());
        sheet.lineTo(r.topRight());
        sheet.lineTo(r.right(), r.bottom() - fold);
        sheet.lineTo(r.right() - fold, r.bottom());
        sheet.lineTo(r.bottomLeft());
        sheet.closeSubpath();
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, s.dark ? 90 : 40));
        p.drawPath(sheet.translated(2, 3));
        p.setBrush(paper);
        p.drawPath(sheet);
        p.setBrush(paper.darker(118));
        p.drawPolygon(QPolygonF{QPointF(r.right(), r.bottom() - fold), QPointF(r.right() - fold, r.bottom()),
                                QPointF(r.right() - fold, r.bottom() - fold)});
        text(p, r.adjusted(10, 8, -10, -8), n.name, font(12), QColor("#1c1c1e"), Qt::AlignLeft | Qt::AlignTop);
    } else if (t == "bpmn:textAnnotation") {
        p.setPen(pen(s.muted, 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(QPolygonF{QPointF(r.left() + 10, r.top()), r.topLeft(), r.bottomLeft(), QPointF(r.left() + 10, r.bottom())});
        text(p, r.adjusted(9, 2, -4, -2), n.name, font(12), s.muted, Qt::AlignLeft | Qt::AlignVCenter);
    } else if (Types::isGroup(t)) {
        QPen line = pen(s.muted, 1.4);
        line.setDashPattern({6, 3, 1, 3});
        p.setPen(line);
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 10, 10);
        text(p, QRectF(r.left() + 10, r.top() + 6, r.width() - 20, 20), n.name, font(11, true), s.muted, Qt::AlignLeft | Qt::AlignTop);
    } else if (t == "bpmn:choreographyTask") {
        QPainterPath clip;
        clip.addRoundedRect(r, 9, 9);
        p.save();
        p.setClipPath(clip, Qt::IntersectClip);
        p.fillRect(r, s.surface);
        p.fillRect(QRectF(r.left(), r.bottom() - 22, r.width(), 22), mix(s.surface, s.stroke, 0.28));
        p.restore();
        p.setPen(pen(s.task, 1.6));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 9, 9);
        p.drawLine(QPointF(r.left(), r.top() + 22), QPointF(r.right(), r.top() + 22));
        p.drawLine(QPointF(r.left(), r.bottom() - 22), QPointF(r.right(), r.bottom() - 22));
        text(p, QRectF(r.left() + 4, r.top(), r.width() - 8, 22), n.props.value("initiator", "A").toString(), font(11), s.text);
        text(p, QRectF(r.left() + 4, r.bottom() - 22, r.width() - 8, 22), n.props.value("receiver", "B").toString(), font(11), s.text);
        inside(r.adjusted(6, 24, -6, -24));
    } else if (t == "bpmn:conversation" || t == "epc:event") {
        const double inset = std::min(r.height() / 2, t == "epc:event" ? 22.0 : r.width() / 4);
        const QColor col = t == "epc:event" ? s.epcEvent : s.intermediate;
        p.setPen(pen(col, 1.6));
        p.setBrush(tint(col));
        p.drawPolygon(QPolygonF{QPointF(r.left() + inset, r.top()), QPointF(r.right() - inset, r.top()), QPointF(r.right(), c.y()),
                                QPointF(r.right() - inset, r.bottom()), QPointF(r.left() + inset, r.bottom()), QPointF(r.left(), c.y())});
        if (t == "epc:event") inside(r.adjusted(inset * 0.7, 3, -inset * 0.7, -3));
        else outside();
    } else if (t == "epc:function" || t == "flow:process" || t == "flow:terminator" || t == "flow:subroutine" || t == "epc:infoSystem") {
        const QColor col = t == "epc:function" ? s.epcFunction : t == "epc:infoSystem" ? s.epcSystem : s.task;
        const double radius = t == "flow:terminator" ? r.height() / 2 : t == "epc:function" ? 14 : 3;
        p.setPen(pen(col, 1.6));
        p.setBrush(t.startsWith("epc:") ? tint(col) : s.surface);
        p.drawRoundedRect(r, radius, radius);
        if (t == "flow:subroutine" || t == "epc:infoSystem") {
            p.drawLine(QPointF(r.left() + 9, r.top()), QPointF(r.left() + 9, r.bottom()));
            p.drawLine(QPointF(r.right() - 9, r.top()), QPointF(r.right() - 9, r.bottom()));
        }
        inside(r.adjusted(12, 4, -12, -4));
    } else if (t == "epc:xor" || t == "epc:and" || t == "epc:or" || t == "flow:connector") {
        p.setPen(pen(s.gateway, 1.6));
        p.setBrush(tint(s.gateway));
        p.drawEllipse(r);
        if (t == "epc:xor") text(p, r, "XOR", font(10, true), s.text);
        else if (t == "epc:and") text(p, r, QString::fromUtf8("∧"), font(17, true), s.text);
        else if (t == "epc:or") text(p, r, QString::fromUtf8("∨"), font(17, true), s.text);
        else outside();
    } else if (t == "epc:orgUnit") {
        p.setPen(pen(s.epcOrg, 1.6));
        p.setBrush(tint(s.epcOrg));
        p.drawEllipse(r);
        const double lx = r.left() + r.width() * 0.13;
        const double dy = (r.height() / 2) * std::sqrt(1 - std::pow((lx - c.x()) / (r.width() / 2), 2));
        p.drawLine(QPointF(lx, c.y() - dy), QPointF(lx, c.y() + dy));
        inside(r.adjusted(r.width() * 0.17, 4, -r.width() * 0.1, -4));
    } else if (t == "epc:interface") {
        p.setPen(pen(s.epcFunction, 1.6));
        p.setBrush(tint(s.epcFunction));
        p.drawPolygon(QPolygonF{r.topLeft(), QPointF(r.right() - 18, r.top()), QPointF(r.right(), c.y()),
                                QPointF(r.right() - 18, r.bottom()), r.bottomLeft()});
        inside(r.adjusted(8, 4, -20, -4));
    } else if (t == "flow:decision") {
        p.setPen(pen(s.gateway, 1.6));
        p.setBrush(tint(s.gateway));
        p.drawPolygon(diamond(r));
        inside(r.adjusted(r.width() * 0.2, r.height() * 0.2, -r.width() * 0.2, -r.height() * 0.2), 11);
    } else if (t == "flow:io") {
        p.setPen(pen(s.intermediate, 1.6));
        p.setBrush(tint(s.intermediate));
        p.drawPolygon(QPolygonF{QPointF(r.left() + 16, r.top()), r.topRight(), QPointF(r.right() - 16, r.bottom()), r.bottomLeft()});
        inside(r.adjusted(18, 4, -18, -4));
    } else if (t == "dmn:decision" || t == "dmn:inputData" || t == "dmn:businessKnowledgeModel" || t == "dmn:knowledgeSource") {
        const QColor col = t == "dmn:decision" ? s.intermediate : t == "dmn:inputData" ? s.start
                         : t == "dmn:businessKnowledgeModel" ? s.gateway : s.data;
        p.setPen(pen(col, 1.6));
        p.setBrush(tint(col));
        if (t == "dmn:decision" && n.props.value("expanded").toBool() && n.props.contains("table")) {
            // Unfolded: the name on top, the rules below it, all in the shape.
            p.drawRect(r);
            text(p, QRectF(r.left() + 8, r.top() + 12, r.width() - 16, 22), n.name, font(12, true), s.text);
            paintTable(p, QPointF(r.left() + 8, r.top() + 40), n.props.value("table").toMap(), s);
            return;
        }
        if (t == "dmn:decision") {
            p.drawRect(r);
            // A small grid says: a decision table is stored here.
            if (n.props.contains("table")) {
                const QRectF g(r.left() + 7, r.top() + 7, 16, 12);
                p.setBrush(Qt::NoBrush);
                p.setPen(pen(col, 1.1));
                p.drawRect(g);
                p.drawLine(QPointF(g.left(), g.top() + 4), QPointF(g.right(), g.top() + 4));
                p.drawLine(QPointF(g.left() + 6, g.top()), QPointF(g.left() + 6, g.bottom()));
            }
        } else if (t == "dmn:inputData") {
            p.drawRoundedRect(r, r.height() / 2, r.height() / 2);
        } else if (t == "dmn:businessKnowledgeModel") {
            const double k = 14;
            p.drawPolygon(QPolygonF{QPointF(r.left() + k, r.top()), r.topRight(), QPointF(r.right(), r.bottom() - k),
                                    QPointF(r.right() - k, r.bottom()), r.bottomLeft(), QPointF(r.left(), r.top() + k)});
        } else {
            QPainterPath sheet;
            sheet.moveTo(r.topLeft());
            sheet.lineTo(r.topRight());
            sheet.lineTo(r.right(), r.bottom() - 8);
            sheet.cubicTo(r.left() + r.width() * 0.7, r.bottom() - 20, r.left() + r.width() * 0.3, r.bottom() + 8, r.left(), r.bottom() - 4);
            sheet.closeSubpath();
            p.drawPath(sheet);
        }
        inside(r.adjusted(8, 4, -8, t == "dmn:knowledgeSource" ? -12 : -4));
    } else if (Types::isFrame(t)) {
        const QColor col = s.task;
        p.setPen(pen(col, 1.6));
        if (t == "cmmn:casePlan") {
            // A case is drawn as a folder: a tab with the name on a sheet.
            const QRectF tab(r.left() + 16, r.top() - 22, std::min(r.width() - 32, std::max(120.0, measure(n.name, 400, 12).width() + 28)), 22);
            p.setBrush(s.header);
            p.drawPolygon(QPolygonF{tab.bottomLeft(), QPointF(tab.left() + 8, tab.top()), QPointF(tab.right() - 8, tab.top()), tab.bottomRight()});
            p.setBrush(s.lane);
            p.drawRect(r);
            text(p, tab, n.name, font(12, true), s.text);
        } else {
            const double k = 16;
            p.setBrush(s.lane);
            p.drawPolygon(QPolygonF{QPointF(r.left() + k, r.top()), QPointF(r.right() - k, r.top()), QPointF(r.right(), r.top() + k),
                                    QPointF(r.right(), r.bottom() - k), QPointF(r.right() - k, r.bottom()), QPointF(r.left() + k, r.bottom()),
                                    QPointF(r.left(), r.bottom() - k), QPointF(r.left(), r.top() + k)});
            text(p, QRectF(r.left() + 20, r.top() + 6, r.width() - 40, 20), n.name, font(12, true), s.text, Qt::AlignLeft | Qt::AlignTop);
        }
    } else if (t == "cmmn:humanTask" || t == "cmmn:processTask" || t == "cmmn:caseTask" || t == "cmmn:decisionTask" || t == "cmmn:task") {
        p.setPen(pen(s.task, 1.6));
        p.setBrush(s.surface);
        p.drawRoundedRect(r, 9, 9);
        const QRectF icon(r.left() + 8, r.top() + 8, 16, 16);
        p.setPen(pen(s.task, 1.2));
        p.setBrush(Qt::NoBrush);
        if (t == "cmmn:humanTask") {
            taskIcon(p, "bpmn:userTask", icon, s.task, s.surface);
        } else if (t == "cmmn:processTask") {
            p.drawPolygon(QPolygonF{icon.topLeft(), QPointF(icon.right() - 5, icon.top()), QPointF(icon.right(), icon.center().y()),
                                    QPointF(icon.right() - 5, icon.bottom()), icon.bottomLeft(), QPointF(icon.left() + 5, icon.center().y())});
        } else if (t == "cmmn:caseTask") {
            p.drawRect(icon.adjusted(0, 4, 0, 0));
            p.drawLine(QPointF(icon.left(), icon.top() + 4), QPointF(icon.left() + 3, icon.top() + 1));
            p.drawLine(QPointF(icon.left() + 3, icon.top() + 1), QPointF(icon.left() + 9, icon.top() + 1));
            p.drawLine(QPointF(icon.left() + 9, icon.top() + 1), QPointF(icon.left() + 11, icon.top() + 4));
        } else if (t == "cmmn:decisionTask") {
            p.drawRect(icon.adjusted(0, 2, 0, -2));
            p.drawLine(QPointF(icon.left(), icon.top() + 6), QPointF(icon.right(), icon.top() + 6));
            p.drawLine(QPointF(icon.left() + 6, icon.top() + 2), QPointF(icon.left() + 6, icon.bottom() - 2));
        }
        inside(r.adjusted(6, 4, -6, -4));
    } else if (t == "cmmn:milestone") {
        p.setPen(pen(s.start, 1.6));
        p.setBrush(tint(s.start));
        p.drawRoundedRect(r, r.height() / 2, r.height() / 2);
        inside(r.adjusted(10, 2, -10, -2));
    } else if (t == "cmmn:eventListener" || t == "cmmn:timerListener" || t == "cmmn:userListener") {
        const QColor col = s.intermediate;
        p.setPen(pen(col, 1.4));
        p.setBrush(tint(col));
        p.drawEllipse(c, r.width() / 2, r.height() / 2);
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(c, r.width() / 2 - 3.2, r.height() / 2 - 3.2);
        if (t == "cmmn:timerListener") eventIcon(p, "timer", c, r.width() / 2, false, col, tint(col));
        else if (t == "cmmn:userListener") taskIcon(p, "bpmn:userTask", QRectF(c.x() - 8, c.y() - 8, 16, 16), col, tint(col));
        outside();
    } else if (t == "cmmn:caseFileItem") {
        const double fold = 14;
        p.setPen(pen(s.data, 1.5));
        p.setBrush(tint(s.data));
        p.drawPolygon(QPolygonF{r.topLeft(), QPointF(r.right() - fold, r.top()), QPointF(r.right(), r.top() + fold), r.bottomRight(), r.bottomLeft()});
        p.drawPolyline(QPolygonF{QPointF(r.right() - fold, r.top()), QPointF(r.right() - fold, r.top() + fold), QPointF(r.right(), r.top() + fold)});
        outside();
    } else if (t == "cmmn:entryCriterion" || t == "cmmn:exitCriterion") {
        p.setPen(pen(s.stroke, 1.4));
        p.setBrush(t == "cmmn:exitCriterion" ? s.stroke : s.background);
        p.drawPolygon(diamond(r));
    } else if (t == "flow:document") {
        QPainterPath sheet;
        sheet.moveTo(r.topLeft());
        sheet.lineTo(r.topRight());
        sheet.lineTo(r.right(), r.bottom() - 10);
        sheet.cubicTo(r.left() + r.width() * 0.7, r.bottom() - 24, r.left() + r.width() * 0.3, r.bottom() + 10, r.left(), r.bottom() - 6);
        sheet.closeSubpath();
        p.setPen(pen(s.data, 1.6));
        p.setBrush(tint(s.data));
        p.drawPath(sheet);
        inside(r.adjusted(8, 4, -8, -14));
    } else if (t == "vc:chevron" || t == "vc:start") {
        const double notch = r.height() * 0.35;
        QPolygonF shape{r.topLeft(), QPointF(r.right() - notch, r.top()), QPointF(r.right(), c.y()),
                        QPointF(r.right() - notch, r.bottom()), r.bottomLeft()};
        if (t == "vc:chevron") shape << QPointF(r.left() + notch, c.y());
        p.setPen(pen(s.epcFunction, 1.6));
        p.setBrush(tint(s.epcFunction));
        p.drawPolygon(shape);
        inside(r.adjusted(notch + 4, 4, -notch - 2, -4));
    } else {
        p.setPen(pen(s.task, 1.6));
        p.setBrush(s.surface);
        p.drawRect(r);
        inside(r.adjusted(6, 4, -6, -4));
    }
}

void paint(QPainter &p, const Diagram &d, const Style &s, const QSet<QString> *hits) {
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    // During a search the hits stay as they are, with a glow behind them,
    // and everything else steps back.
    const double faded = 0.22;
    auto dim = [&](const QString &id) { p.setOpacity(!hits || hits->contains(id) ? 1.0 : faded); };
    auto glowNode = [&](const Node &n) {
        if (!hits || !hits->contains(n.id) || Types::isContainer(n.type))
            return;
        QColor glow = s.accent;
        glow.setAlphaF(0.3);
        p.setPen(Qt::NoPen);
        p.setBrush(glow);
        p.drawRoundedRect(n.rect.adjusted(-7, -7, 7, 7), 10, 10);
    };
    struct Entry { int rank, depth, index; };
    QVector<Entry> order;
    for (int i = 0; i < d.nodes.size(); ++i) {
        const Node &n = d.nodes[i];
        if (n.hidden())
            continue;
        const int rank = n.type == "bpmn:participant" ? 0 : n.type == "bpmn:lane" ? 1
                       : (Types::isGroup(n.type) || expanded(n) || Types::isFrame(n.type)) ? 2 : n.type == "bpmn:boundaryEvent" ? 4 : 3;
        order.append({rank, depthOf(d, n), i});
    }
    std::stable_sort(order.begin(), order.end(), [](const Entry &a, const Entry &b) {
        return a.rank != b.rank ? a.rank < b.rank : a.depth < b.depth;
    });
    int k = 0;
    for (; k < order.size() && order[k].rank <= 2; ++k) {
        const Node &n = d.nodes[order[k].index];
        dim(n.id);
        glowNode(n);
        paintNode(p, d, n, s);
        if (hits && hits->contains(n.id) && Types::isContainer(n.type)) {
            p.setPen(QPen(s.accent, 3));
            p.setBrush(Qt::NoBrush);
            p.drawRect(n.rect);
        }
    }
    QVector<Upright> uprights;
    for (int i = 0; i < d.edges.size(); ++i) {
        const Edge &e = d.edges[i];
        const Node *src = d.node(e.source), *dst = d.node(e.target);
        if (!src || !dst || src->hidden() || dst->hidden() || e.type == "bpmn:association")
            continue;
        for (int k = 0; k + 1 < e.points.size(); ++k)
            if (std::abs(e.points[k].x() - e.points[k + 1].x()) < 0.5)
                uprights.append({e.points[k].x(), std::min(e.points[k].y(), e.points[k + 1].y()),
                                 std::max(e.points[k].y(), e.points[k + 1].y()), i});
    }
    for (int i = 0; i < d.edges.size(); ++i) {
        const Edge &e = d.edges[i];
        dim(e.id);
        if (hits && hits->contains(e.id) && e.points.size() >= 2 && d.node(e.source) && d.node(e.target)) {
            QColor glow = s.accent;
            glow.setAlphaF(0.35);
            p.setPen(QPen(glow, 9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            p.drawPath(edgePath(e));
        }
        paintEdge(p, d, e, s, i, uprights);
    }
    for (; k < order.size(); ++k) {
        const Node &n = d.nodes[order[k].index];
        dim(n.id);
        glowNode(n);
        paintNode(p, d, n, s);
    }
    p.setOpacity(1);
    QColor halo = s.background;
    halo.setAlphaF(0.82);
    const QHash<QString, QRectF> labels = edgeLabels(d);
    for (const auto &e : d.edges) {
        const Node *src = d.node(e.source), *dst = d.node(e.target);
        if (!src || !dst || src->hidden() || dst->hidden())
            continue;
        const QRectF label = labels.value(e.id);
        if (label.isNull())
            continue;
        dim(e.id);
        p.setPen(Qt::NoPen);
        p.setBrush(halo);
        p.drawRoundedRect(label.adjusted(-4, -1, 4, 1), 3, 3);
        text(p, label, e.name, font(11), s.muted.lighter(s.dark ? 125 : 100), Qt::AlignHCenter | Qt::AlignTop);
    }
    for (const auto &n : d.nodes)
        if (!n.hidden() && Types::hasDetails(n.props)) {
            dim(n.id);
            paintBadge(p, detailsMark(n), s);
        }
    for (const auto &n : d.nodes) {
        bool has = false;
        const QString label = n.hidden() ? QString() : drillLabel(d, n, &has);
        if (!has)
            continue;
        dim(n.id);
        const bool table = !tableMark(n).isEmpty();
        const QPointF right = linkMark(n);
        paintDrillMark(p, table ? tableMark(n) : QRectF(right.x() - drillWidth(label), right.y() - 7.5, drillWidth(label), 15), label,
                       !table ? Drill::Away : n.props.value("expanded").toBool() ? Drill::Shut : Drill::Open, s);
    }
    for (const auto &e : d.edges) {
        const Node *src = d.node(e.source), *dst = d.node(e.target);
        if (src && dst && !src->hidden() && !dst->hidden() && e.points.size() >= 2 && Types::hasDetails(e.props)) {
            dim(e.id);
            paintBadge(p, detailsMark(e), s);
        }
    }
    p.setOpacity(1);
}

QPointF detailsMark(const Node &n) {
    // Pools and lanes carry it at the top of their name strip; everything
    // else on its top right corner.
    if (Types::isContainer(n.type))
        return n.rect.topLeft() + QPointF(15, 14);
    return QPointF(n.rect.right() - 1, n.rect.top() + 1);
}

QRectF tableMark(const Node &n) {
    if (n.type != "dmn:decision" || !n.props.contains("table") || !n.props.value("link").toString().isEmpty())
        return {};
    const double wide = drillWidth("≡ " + QString::number(n.props.value("table").toMap().value("rules").toList().size()));
    return QRectF(n.rect.center().x() - wide / 2, n.rect.top() - 7.5, wide, 15);
}

namespace {

// One line per rule: its number, then a cell for every input and output.
struct Grid {
    QVector<double> columns;
    QStringList heads;
    QVector<QStringList> rows;
    int inputs = 0, more = 0;
    double width = 0;
};
const double kRow = 20, kHead = 24;

Grid gridOf(const QVariantMap &table) {
    Grid g;
    g.heads << table.value("hitPolicy").toString().left(1).toUpper();
    for (const auto &v : table.value("inputs").toList()) g.heads << v.toMap().value("label").toString();
    g.inputs = g.heads.size() - 1;
    for (const auto &v : table.value("outputs").toList()) g.heads << v.toMap().value("label").toString();
    const QVariantList rules = table.value("rules").toList();
    // A very long table is cut; the editor shows all of it.
    const int shown = std::min<int>(rules.size(), 40);
    g.more = rules.size() - shown;
    for (int i = 0; i < shown; ++i) {
        QStringList row{QString::number(i + 1)};
        for (const auto &cell : rules[i].toList()) row << (cell.toString().trimmed().isEmpty() ? QString("-") : cell.toString().simplified());
        while (row.size() < g.heads.size()) row << "-";
        g.rows << row;
    }
    const QFontMetricsF bold(font(10, true)), plain(font(10));
    for (int c = 0; c < g.heads.size(); ++c) {
        double wide = bold.horizontalAdvance(g.heads[c]);
        for (const auto &row : g.rows) wide = std::max(wide, plain.horizontalAdvance(row.value(c)));
        g.columns << (c == 0 ? std::max(22.0, wide + 10) : std::clamp(wide + 14, 46.0, 190.0));
        g.width += g.columns.last();
    }
    return g;
}

}

QSizeF tableSize(const QVariantMap &table) {
    const Grid g = gridOf(table);
    return QSizeF(g.width, kHead + (g.rows.size() + (g.more > 0 ? 1 : 0)) * kRow);
}

QSizeF expandedSize(const Node &n) {
    const QSizeF table = tableSize(n.props.value("table").toMap());
    const double name = QFontMetricsF(font(12, true)).horizontalAdvance(n.name) + 40;
    return QSizeF(std::max({160.0, table.width() + 16, name}), table.height() + 50);
}

void paintTable(QPainter &p, const QPointF &at, const QVariantMap &table, const Style &s) {
    const Grid g = gridOf(table);
    const QSizeF size = tableSize(table);
    const QRectF box(at, size);
    const QColor line = mix(s.stroke, s.surface, 0.55);
    auto wash = [&](const QColor &c) { return mix(s.surface, c, s.dark ? 0.26 : 0.16); };
    p.setPen(Qt::NoPen);
    p.setBrush(s.surface);
    p.drawRect(box);
    // Inputs and outputs are told apart by the colour of their heading.
    double x = at.x();
    for (int c = 0; c < g.columns.size(); ++c) {
        p.setBrush(c == 0 ? wash(s.muted) : c <= g.inputs ? wash(s.intermediate) : wash(s.start));
        p.drawRect(QRectF(x, at.y(), g.columns[c], kHead));
        x += g.columns[c];
    }
    auto cell = [&](const QRectF &r, const QString &textIn, const QFont &f, const QColor &c, Qt::Alignment align) {
        p.setFont(f);
        p.setPen(c);
        p.drawText(r.adjusted(6, 0, -6, 0), align | Qt::AlignVCenter, QFontMetricsF(f).elidedText(textIn, Qt::ElideRight, r.width() - 10));
    };
    x = at.x();
    for (int c = 0; c < g.columns.size(); ++c) {
        cell(QRectF(x, at.y(), g.columns[c], kHead), g.heads[c], font(10, true), s.text, c == 0 ? Qt::AlignHCenter : Qt::AlignLeft);
        double y = at.y() + kHead;
        for (const auto &row : g.rows) {
            cell(QRectF(x, y, g.columns[c], kRow), row.value(c), font(10), c == 0 ? s.muted : s.text, c == 0 ? Qt::AlignHCenter : Qt::AlignLeft);
            y += kRow;
        }
        x += g.columns[c];
    }
    if (g.more > 0)
        cell(QRectF(at.x(), box.bottom() - kRow, size.width(), kRow), QString("+ %1").arg(g.more), font(10), s.muted, Qt::AlignHCenter);
    p.setPen(QPen(line, 0.8));
    p.setBrush(Qt::NoBrush);
    for (double y = at.y() + kHead; y < box.bottom() - 1; y += kRow)
        p.drawLine(QPointF(box.left(), y), QPointF(box.right(), y));
    x = at.x();
    for (int c = 0; c + 1 < g.columns.size(); ++c) {
        x += g.columns[c];
        p.drawLine(QPointF(x, box.top()), QPointF(x, box.bottom()));
    }
    p.setPen(QPen(mix(s.stroke, s.surface, 0.25), 1));
    p.drawRect(box);
    // The line between what goes in and what comes out is the heavy one.
    x = at.x();
    for (int c = 0; c <= g.inputs && c < g.columns.size(); ++c) x += g.columns[c];
    if (g.inputs + 1 < g.columns.size())
        p.drawLine(QPointF(x, box.top()), QPointF(x, box.bottom()));
}

QPointF linkMark(const Node &n) {
    if (Types::isContainer(n.type))
        return n.rect.topLeft() + QPointF(23, 34);
    return QPointF(n.rect.right() + 5, n.rect.bottom() - 1);
}

QPointF detailsMark(const Edge &e) {
    // Halfway along the line.
    double total = 0;
    for (int i = 0; i + 1 < e.points.size(); ++i)
        total += QLineF(e.points[i], e.points[i + 1]).length();
    double left = total / 2;
    for (int i = 0; i + 1 < e.points.size(); ++i) {
        const QLineF part(e.points[i], e.points[i + 1]);
        if (left <= part.length() || i + 2 == e.points.size())
            return part.length() > 0 ? part.pointAt(std::min(1.0, left / part.length())) : part.p1();
        left -= part.length();
    }
    return e.points.value(0);
}

QRectF contentBounds(const Diagram &d) {
    QRectF r = d.bounds();
    for (const auto &n : d.nodes)
        if (!n.hidden())
            r = r.united(nodeLabelRect(n));
    for (const QRectF &label : edgeLabels(d))
        r = r.united(label);
    return r;
}

bool exportFile(const Diagram &d, const QString &path, bool dark, const QColor &accent, QString *error) {
    const Style style = dark ? Style::darkStyle(accent) : Style::lightStyle(accent);
    const QRectF bounds = contentBounds(d).adjusted(-30, -30, 30, 30);
    if (bounds.width() < 61 && bounds.height() < 61) {
        if (error) *error = QCoreApplication::translate("Render", "The diagram is empty.");
        return false;
    }
    const QString suffix = QFileInfo(path).suffix().toLower();
    const QString part = path + ".part";
    auto draw = [&](QPainter &p) {
        p.fillRect(QRectF(QPointF(0, 0), bounds.size()), style.background);
        p.translate(-bounds.topLeft());
        paint(p, d, style);
    };
    bool ok = true;
    if (suffix == "svg") {
        QSvgGenerator svg;
        svg.setFileName(part);
        svg.setSize(bounds.size().toSize());
        svg.setViewBox(QRectF(QPointF(0, 0), bounds.size()));
        svg.setTitle(d.name);
        QPainter p(&svg);
        ok = p.isActive();
        if (ok) draw(p);
    } else if (suffix == "pdf") {
        QPdfWriter pdf(part);
        pdf.setPageSize(QPageSize(bounds.size() * 0.75, QPageSize::Point));
        pdf.setPageMargins(QMarginsF(0, 0, 0, 0));
        pdf.setTitle(d.name);
        QPainter p(&pdf);
        ok = p.isActive();
        if (ok) {
            p.scale(pdf.resolution() / 96.0, pdf.resolution() / 96.0);
            draw(p);
        }
    } else if (suffix == "png") {
        const double scale = std::min(2.0, 16000.0 / std::max(bounds.width(), bounds.height()));
        QImage image((bounds.size() * scale).toSize(), QImage::Format_ARGB32_Premultiplied);
        image.fill(style.background);
        QPainter p(&image);
        p.scale(scale, scale);
        draw(p);
        p.end();
        ok = image.save(part, "PNG");
    } else {
        if (error) *error = QCoreApplication::translate("Render", "Unknown export format \"%1\". Use .svg, .pdf, or .png.").arg(suffix);
        return false;
    }
    // Written beside the target and renamed, so a failed export never
    // leaves half a file under the real name.
    if (ok) {
        QFile::remove(path);
        ok = QFile::rename(part, path);
    }
    if (!ok) {
        QFile::remove(part);
        if (error) *error = QCoreApplication::translate("Render", "Could not write %1.").arg(path);
    }
    return ok;
}

}
