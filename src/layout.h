#pragma once

#include <QStringList>

#include "model.h"

namespace Layout {
// Lays the whole diagram out left to right: pools stacked, lanes as rows,
// the flow in layers, long and backward edges in their own channels.
void autoLayout(Diagram &diagram);
// Orthogonal route between two placed nodes, for edges drawn or moved by hand.
void routeEdge(Diagram &diagram, Edge &edge);
// Several at once, so they are also kept apart from each other.
void routeEdges(Diagram &diagram, const QVector<int> &edges);
// Draws all flows (or the given ones) afresh without moving any shape.
void rerouteAll(Diagram &diagram, const QVector<int> &only = {});
// Gives new, unplaced nodes a spot next to what they connect to.
void placeNew(Diagram &diagram, const QStringList &ids);
// After loading: lay out a file that carries no drawing, route edges that
// came without waypoints.
void finishImport(Diagram &diagram);
// Height a text annotation needs for its text at a given width.
double annotationHeight(const QString &text, double width);
}
