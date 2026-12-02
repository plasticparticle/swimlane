#pragma once

#include <QColor>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QSet>
#include <QString>

#include "model.h"

// Colours of one drawing. The dark one follows the window; the light one is
// what goes into documents.
struct Style {
    QColor background, surface, lane, header, stroke, text, muted, accent;
    QColor start, end, intermediate, gateway, task, data, epcEvent, epcFunction, epcOrg, epcSystem;
    bool dark = true;

    static Style darkStyle(const QColor &accent);
    static Style lightStyle(const QColor &accent);
};

// One painter draws the canvas, the palette icons, and every export, so the
// screen and the file always agree.
namespace Render {
QFont font(int pixelSize, bool bold = false);
QSizeF measure(const QString &text, double width, int pixelSize);
// With `hits` (a search is on), those elements are highlighted and the rest
// is drawn faint.
void paint(QPainter &painter, const Diagram &diagram, const Style &style, const QSet<QString> *hits = nullptr);
void paintNode(QPainter &painter, const Diagram &diagram, const Node &node, const Style &style);
QPainterPath edgePath(const Edge &edge);
QRectF nodeLabelRect(const Node &node);
// Where the mark for stored notes sits.
QPointF detailsMark(const Node &node);
QPointF detailsMark(const Edge &edge);
// Where the mark for a link to another file sits.
QPointF linkMark(const Node &node);
QRectF edgeLabelRect(const Edge &edge);
QHash<QString, QRectF> edgeLabels(const Diagram &diagram);
// Everything the drawing touches, labels included.
QRectF contentBounds(const Diagram &diagram);
bool exportFile(const Diagram &diagram, const QString &path, bool dark, const QColor &accent, QString *error);
}
