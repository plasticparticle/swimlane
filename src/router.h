#pragma once

#include <QPointF>
#include <QVector>

#include "model.h"

// Draws the flows. Every shape offers four connection points, one in the
// middle of each side; a flow takes the pair that gives the shortest clean
// path around the other shapes. An end the user has placed by hand stays on
// its side and position ("sourceSide"/"sourceAt", "targetSide"/"targetAt").
// Afterwards flows that have neither their start nor their end in common are
// moved apart, so no two of them share a stretch of line.
namespace Router {
enum Side { Top = 0, Right = 1, Bottom = 2, Left = 3 };

QString sideName(int side);
int sideFromName(const QString &name);
// A point on the outline of the shape: `at` runs 0..1 along the side.
QPointF portPoint(const Node &node, int side, double at);
QVector<QPointF> ports(const Node &node);
// The side and position nearest to a point, snapping to the middle port.
void nearestAnchor(const Node &node, const QPointF &point, double snap, int *side, double *at);

// True for shapes with straight sides, where a flow can dock anywhere.
bool boxy(const Node &node);
void route(Diagram &diagram, const QVector<int> &edges, bool separateAfter = true);
void separate(Diagram &diagram, const QVector<int> &movable);
}
