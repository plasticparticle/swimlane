#pragma once

#include <QStringList>

// The commands that need no window, so scripts and agents can read, check,
// change, and render diagrams. Returns the process exit code.
namespace Cli {
bool isCommand(const QString &word);
int run(const QStringList &arguments);
}
