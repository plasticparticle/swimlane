QT += core gui qml quick quickcontrols2 dbus xml svg

CONFIG += c++17 release
TARGET = swimlane
TEMPLATE = app

HEADERS += \
    src/appearance.h \
    src/model.h \
    src/bpmnio.h \
    src/otherio.h \
    src/docs.h \
    src/layout.h \
    src/router.h \
    src/renderer.h \
    src/ops.h \
    src/document.h \
    src/project.h \
    src/history.h \
    src/canvas.h \
    src/assistant.h \
    src/filepicker.h \
    src/cli.h \
    src/theme.h \
    src/translator.h

SOURCES += \
    src/main.cpp \
    src/model.cpp \
    src/bpmnio.cpp \
    src/otherio.cpp \
    src/docs.cpp \
    src/layout.cpp \
    src/router.cpp \
    src/renderer.cpp \
    src/ops.cpp \
    src/document.cpp \
    src/project.cpp \
    src/history.cpp \
    src/canvas.cpp \
    src/assistant.cpp \
    src/filepicker.cpp \
    src/cli.cpp \
    src/theme.cpp \
    src/translator.cpp

RESOURCES += src/resources.qrc
