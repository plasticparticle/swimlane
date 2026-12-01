#include "filepicker.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QFile>
#include <QRandomGenerator>
#include <QUrl>

struct FilterRule {
    uint kind;
    QString pattern;
};
struct Filter {
    QString name;
    QList<FilterRule> rules;
};
Q_DECLARE_METATYPE(FilterRule)
Q_DECLARE_METATYPE(Filter)

QDBusArgument &operator<<(QDBusArgument &a, const FilterRule &r) {
    a.beginStructure();
    a << r.kind << r.pattern;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, FilterRule &r) {
    a.beginStructure();
    a >> r.kind >> r.pattern;
    a.endStructure();
    return a;
}
QDBusArgument &operator<<(QDBusArgument &a, const Filter &f) {
    a.beginStructure();
    a << f.name << f.rules;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, Filter &f) {
    a.beginStructure();
    a >> f.name >> f.rules;
    a.endStructure();
    return a;
}

FilePicker::FilePicker(QObject *parent) : QObject(parent) {
    qDBusRegisterMetaType<FilterRule>();
    qDBusRegisterMetaType<QList<FilterRule>>();
    qDBusRegisterMetaType<Filter>();
    qDBusRegisterMetaType<QList<Filter>>();
}

void FilePicker::call(const QString &method, const QString &title, QVariantMap options) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        emit failed(tr("No session bus, so the file dialog cannot open. Pass the file on the command line instead."));
        return;
    }
    if (!m_request.isEmpty())
        bus.disconnect("org.freedesktop.portal.Desktop", m_request, "org.freedesktop.portal.Request", "Response",
                       this, SLOT(response(uint, QVariantMap)));
    // The portal answers on a request object whose path is known up front,
    // so listening can start before the call and no answer is missed.
    const QString token = "swimlane" + QString::number(QRandomGenerator::global()->generate());
    const QString sender = bus.baseService().mid(1).replace('.', '_');
    m_request = "/org/freedesktop/portal/desktop/request/" + sender + "/" + token;
    bus.connect("org.freedesktop.portal.Desktop", m_request, "org.freedesktop.portal.Request", "Response",
                this, SLOT(response(uint, QVariantMap)));
    options["handle_token"] = token;

    QDBusMessage message = QDBusMessage::createMethodCall("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                                                          "org.freedesktop.portal.FileChooser", method);
    message << QString() << title << options;
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        if (w->isError())
            emit failed(tr("The file dialog is not available: %1").arg(w->error().message()));
        w->deleteLater();
    });
}

void FilePicker::pickFolder(const QString &title) {
    m_kind = Kind::Folder;
    call("OpenFile", title, {{"directory", true}});
}

void FilePicker::pickFiles(const QString &title) {
    m_kind = Kind::Files;
    call("OpenFile", title, {{"multiple", true}});
}

void FilePicker::pickOpen(const QString &title) {
    m_kind = Kind::Open;
    QList<Filter> filters{
        {tr("Process diagrams"), {{0, "*.bpmn"}, {0, "*.bpmn2"}, {0, "*.xml"}, {0, "*.swim"}, {0, "*.dmn"}, {0, "*.cmmn"}}},
        {tr("All files"), {{0, "*"}}},
    };
    call("OpenFile", title, {{"filters", QVariant::fromValue(filters)}});
}

void FilePicker::pickSave(const QString &title, const QString &name, const QString &folder, const QString &purpose) {
    m_kind = Kind::Save;
    m_purpose = purpose;
    QVariantMap options{{"current_name", name}};
    if (!folder.isEmpty()) {
        // The portal wants the folder as a zero-terminated byte string.
        QByteArray bytes = QFile::encodeName(folder);
        bytes.append('\0');
        options["current_folder"] = bytes;
    }
    call("SaveFile", title, options);
}

void FilePicker::response(uint code, const QVariantMap &results) {
    QDBusConnection::sessionBus().disconnect("org.freedesktop.portal.Desktop", m_request, "org.freedesktop.portal.Request",
                                             "Response", this, SLOT(response(uint, QVariantMap)));
    m_request.clear();
    // Anything but 0 is the user closing the dialog.
    if (code != 0)
        return;
    const QStringList uris = results.value("uris").toStringList();
    if (uris.isEmpty())
        return;
    QStringList paths;
    for (const QString &uri : uris)
        paths << QUrl(uri).toLocalFile();
    if (m_kind == Kind::Save) emit savePicked(paths.first(), m_purpose);
    else if (m_kind == Kind::Folder) emit folderPicked(paths.first());
    else if (m_kind == Kind::Files) emit filesPicked(paths);
    else emit openPicked(paths.first());
}
