#pragma once

#include <QJsonArray>
#include <QStringList>

#include "model.h"

// Edits expressed as data. The assistant in the chat panel, the `apply`
// command, and outside agents all change a diagram through these, so there is
// one place that decides what a valid change is.
namespace Ops {
struct Result {
    int applied = 0;
    QStringList errors;
};
Result apply(Diagram &diagram, const QJsonArray &ops);
// Problems a reviewer would point out: dangling flows, dead ends, unnamed steps.
QJsonArray check(const Diagram &diagram);
// The operation format and every element type, as text for a prompt.
QString spec();
}

namespace Files {
bool load(const QString &path, Diagram &diagram, QString *error);
bool save(const QString &path, const Diagram &diagram, QString *error);
}
