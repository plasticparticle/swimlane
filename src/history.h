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
bool keep(const QString &file, int copies = 60);
// Newest first: {"id": path of the copy, "when": local date and time}.
QVariantList versions(const QString &file);

}

// The palette of a project: one list of colours for all its diagrams, kept
// in the project's .swimlane folder. Each diagram also carries a copy, so
// a file that leaves the project still shows its colours.
namespace Palette {

// The folder whose palette a diagram follows: the open project when the
// file is in it (or not saved yet), else the nearest folder above the file
// that already has a palette. Empty for a loose file.
QString home(const QString &file);
bool read(const QString &folder, QVariantList *colors, QVariantList *removed = nullptr);
bool write(const QString &folder, const QVariantList &colors);
// After a diagram was changed and saved without a window (a command, the
// assistant writing another file): its palette becomes the project's, so
// the colours it gained are still there when the window opens it.
bool adopt(const QString &file, const QVariantList &colors);

}
