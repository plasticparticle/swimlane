#include <QColor>
#include <QJsonObject>
#include "history.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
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

bool keep(const QString &file, int limit) {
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
    for (int i = std::min(limit, kKept); i < all.size(); ++i)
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

namespace Palette {

static QString fileIn(const QString &folder) { return folder + "/.swimlane/palette.json"; }

QString home(const QString &file) {
    if (file.isEmpty())
        return g_project;
    const QString path = QFileInfo(file).absoluteFilePath();
    if (!g_project.isEmpty() && path.startsWith(g_project + "/"))
        return g_project;
    QDir dir = QFileInfo(path).absoluteDir();
    for (int up = 0; up < 12; ++up) {
        if (QFile::exists(fileIn(dir.absolutePath())))
            return dir.absolutePath();
        if (!dir.cdUp())
            break;
    }
    return {};
}

bool read(const QString &folder, QVariantList *colors, QVariantList *removed) {
    if (folder.isEmpty())
        return false;
    QFile file(fileIn(folder));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    // Early files are a bare list of colours; later ones also remember
    // which colours were deleted.
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isArray() && !doc.object().value("colors").isArray())
        return false;
    if (colors) *colors = (doc.isArray() ? doc.array() : doc.object().value("colors").toArray()).toVariantList();
    if (removed) *removed = doc.object().value("removed").toArray().toVariantList();
    return true;
}

static bool same(const QVariant &a, const QVariant &b) {
    return a.toMap().value("id") == b.toMap().value("id")
        && QColor(a.toMap().value("color").toString()) == QColor(b.toMap().value("color").toString());
}

bool write(const QString &folder, const QVariantList &colors) {
    if (folder.isEmpty() || !QDir(folder).mkpath(".swimlane"))
        return false;
    // A colour that leaves the palette is remembered as deleted. A diagram
    // that was closed at the time still names it in its own copy, and must
    // not bring it back when it is opened.
    QVariantList before, removed;
    read(folder, &before, &removed);
    auto has = [](const QVariantList &list, const QVariant &entry) {
        for (const auto &v : list) if (same(v, entry)) return true;
        return false;
    };
    for (const auto &old : before)
        if (!has(colors, old) && !has(removed, old))
            removed << QVariantMap{{"id", old.toMap().value("id")}, {"color", old.toMap().value("color")}};
    QVariantList still;
    for (const auto &gone : removed)
        if (!has(colors, gone)) still << gone;
    while (still.size() > 200) still.removeFirst();
    QSaveFile file(fileIn(folder));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(QJsonObject{{"colors", QJsonArray::fromVariantList(colors)},
                                         {"removed", QJsonArray::fromVariantList(still)}}).toJson());
    return file.commit();
}

bool adopt(const QString &file, const QVariantList &colors) {
    const QString folder = home(file);
    QVariantList shared;
    if (folder.isEmpty() || (read(folder, &shared) && shared == colors))
        return false;
    return write(folder, colors);
}

}
