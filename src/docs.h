#pragma once

#include <QString>

#include "model.h"

// A written account of a diagram for people who do not have Swimlane: the
// picture, then every element with its notes, data, labels, and decision
// table. As one HTML page that carries the picture inside, or as Markdown
// with the picture in a file beside it.
namespace Docs {
QString html(const Diagram &diagram);
QString markdown(const Diagram &diagram, const QString &imageName);
bool write(const Diagram &diagram, const QString &path, QString *error);
}
