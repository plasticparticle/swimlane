#include "history.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QStandardPaths>
#include <QVariantMap>

namespace {

QString g_project;
const int kKept = 60;
const char *kStamp = "yyyyMMdd-HHmmss-zzz";

QByteArray contents(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QStringList copies(const QString &folder) {
    return QDir(folder).entryList(QDir::Files, QDir::Name | QDir::Reversed);
}

}

namespace History {

void setProject(const QString &folder) { g_project = folder; }

QString folderFor(const QString &file) {
    const QString path = QFileInfo(file).absoluteFilePath();
    if (!g_project.isEmpty() && path.startsWith(g_project + "/"))
        return g_project + "/.swimlane/versions/" + QDir(g_project).relativeFilePath(path);
    const QString key = QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha1).toHex().left(16));
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/versions/" + key + "-" + QFileInfo(path).fileName();
}

bool keep(const QString &file) {
    const QByteArray now = contents(file);
    if (now.isEmpty())
        return false;
    const QString folder = folderFor(file);
    const QStringList existing = copies(folder);
    if (!existing.isEmpty() && contents(folder + "/" + existing.first()) == now)
        return false;
    if (!QDir().mkpath(folder))
        return false;
    const QString suffix = QFileInfo(file).suffix();
    // Two copies within the same millisecond must not share a name.
    QDateTime stamp = QDateTime::currentDateTime();
    const QString ending = suffix.isEmpty() ? QString() : "." + suffix;
    while (QFileInfo::exists(folder + "/" + stamp.toString(kStamp) + ending))
        stamp = stamp.addMSecs(1);
    QFile copy(folder + "/" + stamp.toString(kStamp) + ending);
    if (!copy.open(QIODevice::WriteOnly) || copy.write(now) != now.size())
        return false;
    copy.close();
    // Old copies make room, oldest first.
    const QStringList all = copies(folder);
    for (int i = kKept; i < all.size(); ++i)
        QFile::remove(folder + "/" + all[i]);
    return true;
}

QVariantList versions(const QString &file) {
    QVariantList out;
    const QString folder = folderFor(file);
    for (const QString &name : copies(folder)) {
        const QDateTime when = QDateTime::fromString(name.left(int(strlen(kStamp))), kStamp);
        if (!when.isValid())
            continue;
        out << QVariantMap{{"id", folder + "/" + name}, {"when", QLocale().toString(when, QLocale::ShortFormat)},
                           {"time", when.toString(Qt::ISODate)}};
    }
    return out;
}

}
