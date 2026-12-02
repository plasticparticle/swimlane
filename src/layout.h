#pragma once

#include <QStringList>

#include "model.h"

namespace Layout {
// Lays the whole diagram out left to right: pools stacked, lanes as rows,
// the flow in layers, long and backward edges in their own channels.
void autoLayout(Diagram &diagram);
// In a decision model: arranges it, then draws a group around every decision
// and the inputs and knowledge that belong to it, unless one is there.
void groupDecisions(Diagram &diagram);
// Orthogonal route between two placed nodes, for edges drawn or moved by hand.
// Gives a shape another size, its top left corner staying where it is.
// What it would then cover moves out of the way, to the right or down, and
// the flows of everything that moved are drawn again.
void resizeInPlace(Diagram &diagram, const QString &id, const QSizeF &size);
void routeEdge(Diagram &diagram, Edge &edge);
// Several at once, so they are also kept apart from each other.
void routeEdges(Diagram &diagram, const QVector<int> &edges);
// Draws all flows (or the given ones) afresh without moving any shape.
void rerouteAll(Diagram &diagram, const QVector<int> &only = {});
// Makes a pool or lane taller (or, with a negative amount, lower) and
// moves everything beneath it along.
void growDown(Diagram &diagram, const QString &containerId, double amount);
// Shows the inside of a collapsed sub-process: its steps are arranged in
// it, it grows to hold them, and what stood to its right moves over.
void openSubProcess(Diagram &diagram, const QString &id);
// The reverse: the inside is hidden again and the shape shrinks.
void closeSubProcess(Diagram &diagram, const QString &id);
// Gives new, unplaced nodes a spot next to what they connect to.
void placeNew(Diagram &diagram, const QStringList &ids);
// After loading: lay out a file that carries no drawing, route edges that
// came without waypoints.
void finishImport(Diagram &diagram);
// Height a text annotation needs for its text at a given width.
double annotationHeight(const QString &text, double width);
}
