// swimlane - view and model business process diagrams.

#include <QFileInfo>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QUrl>

#include "appearance.h"
#include "assistant.h"
#include "canvas.h"
#include "cli.h"
#include "document.h"
#include "filepicker.h"
#include "project.h"
#include "theme.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    // The commands for scripts and agents never open a window.
    const bool command = argc > 1 && Cli::isCommand(QString::fromLocal8Bit(argv[1]));
    if (command)
        qputenv("QT_QPA_PLATFORM", "offscreen");

    // Started from a terminal, the desktop portal already counts the app as
    // part of that terminal and says so when Qt introduces it by its own
    // name. Nothing depends on that introduction; file dialogs ask the
    // portal directly.
    QLoggingCategory::setFilterRules(QStringLiteral("qt.qpa.services.warning=false"));
    QGuiApplication app(argc, argv);
    app.setApplicationName("swimlane");
    app.setOrganizationName("swimlane");
    app.setApplicationVersion("0.2.0");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);
    if (command)
        return Cli::run(app.arguments().mid(1));

    // Matches the window to swimlane.desktop, so the compositor (Wayland
    // app_id) and the launcher pick up the installed icon.
    app.setDesktopFileName("swimlane");
    app.setWindowIcon(QIcon::fromTheme("swimlane"));

    QQuickStyle::setStyle("Material");

    Theme theme;
    Appearance appearance(&theme);
    Document document;
    Project project;
    Assistant assistant(&document);
    assistant.setProject(&project);
    QObject::connect(&project, &Project::message, &document, &Document::say);
    // Versions are kept with the project, so the list follows it.
    // and so is the palette.
    QObject::connect(&project, &Project::changed, &document, &Document::projectChanged);
    QObject::connect(&project, &Project::renamed, &document, &Document::fileRenamed);
    FilePicker files;

    qmlRegisterType<Canvas>("Swimlane", 1, 0, "DiagramCanvas");
    qmlRegisterType<ShapeIcon>("Swimlane", 1, 0, "ShapeIcon");
    qmlRegisterType<MiniMap>("Swimlane", 1, 0, "MiniMap");
    qmlRegisterUncreatableType<Document>("Swimlane", 1, 0, "Document", "The app owns the document.");

    QStringList args = app.arguments().mid(1);
    if (!args.isEmpty() && args.first() == "open")
        args.removeFirst();

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("ui", &appearance);
    engine.rootContext()->setContextProperty("doc", &document);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("assistant", &assistant);
    engine.rootContext()->setContextProperty("files", &files);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    // A folder opens as a project, a file as a diagram. Without either, the
    // project from last time comes back; a file from inside it brings it
    // along too.
    const QString last = project.lastProject();
    if (args.isEmpty()) {
        if (!last.isEmpty())
            project.openFolder(last);
    } else if (QFileInfo(args.first()).isDir()) {
        project.openFolder(args.first());
    } else {
        if (!last.isEmpty() && QFileInfo(args.first()).absoluteFilePath().startsWith(last + "/"))
            project.openFolder(last);
        document.open(args.first());
    }

    return app.exec();
}
