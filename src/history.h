#pragma once

#include <QString>
#include <QVariantList>

// Earlier versions of a diagram. Every save keeps a copy, so a saved state
// can be brought back later. Inside a project the copies live in the
// project's hidden .swimlane folder and travel with it; for a loose file
// they go to the app's data folder.
namespace History {

// The open project's folder, or empty; decides where copies are kept.
void setProject(const QString &folder);
QString folderFor(const QString &file);

// Keeps the file as it is on disk right now, unless the newest copy is
// already the same. Returns false when nothing was stored.
bool keep(const QString &file);
// Newest first: {"id": path of the copy, "when": local date and time}.
QVariantList versions(const QString &file);

}
