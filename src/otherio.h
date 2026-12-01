#pragma once

#include <QByteArray>
#include <QString>

#include "model.h"

// DMN decision models in and out: the decision requirements diagram and
// the decision tables. Unlike the BPMN reader this one keeps only what
// Swimlane models (names, requirements, tables, literal expressions, type
// references); other content of a file is not written back.
namespace DmnIO {
bool isDmn(const QByteArray &xml);
bool load(const QByteArray &xml, Diagram &diagram, QString *error);
QByteArray save(const Diagram &diagram, QString *error);
}

// CMMN case models, read only: the case, its stages, tasks, milestones,
// listeners, criteria, and file items, with their drawing.
namespace CmmnIO {
bool isCmmn(const QByteArray &xml);
bool load(const QByteArray &xml, Diagram &diagram, QString *error);
}
