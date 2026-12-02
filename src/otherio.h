#pragma once

#include <QByteArray>
#include <QString>

#include "model.h"

// DMN decision models in and out: the decision requirements diagram and
// the decision tables. What Swimlane does not model (extension elements,
// item definitions, other boxed expressions, vendor attributes) is kept as
// raw XML on the element it belongs to and written back unchanged.
namespace DmnIO {
bool isDmn(const QByteArray &xml);
bool load(const QByteArray &xml, Diagram &diagram, QString *error);
QByteArray save(const Diagram &diagram, QString *error);
// Tries a decision table on input values, one text per input column.
// Understands the everyday entries: empty or "-" for anything, "text",
// numbers, true/false, comparisons (< <= > >=), ranges ([1..5], (1..5]),
// lists (a, b), and not(...). A rule with an entry beyond that is
// reported as unclear instead of guessed at.
QVariantMap evaluate(const QVariantMap &table, const QStringList &inputs);
}

// CMMN case models in and out: the case, its stages, tasks, milestones,
// listeners, criteria, and file items, with their drawing. As with DMN,
// content Swimlane has no use for is carried along unchanged.
namespace CmmnIO {
bool isCmmn(const QByteArray &xml);
bool load(const QByteArray &xml, Diagram &diagram, QString *error);
QByteArray save(const Diagram &diagram, QString *error);
}
