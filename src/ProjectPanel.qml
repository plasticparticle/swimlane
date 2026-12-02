import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQml.Models

// The project: a folder with diagrams and whatever else belongs to the
// work. Diagrams open here, everything else in the app the desktop uses for
// it. The assistant reads from this folder.
Rectangle {
    id: root
    color: ui.panel
    signal openDiagram(string path)
    signal pickProject()
    signal newProject()
    signal pickFiles()
    signal newDiagram()

    readonly property var glyphs: ({ diagram: "◇", text: "≡", image: "▣", folder: "▾", other: "·" })

    // The file whose name is being typed over, by its path in the project.
    property string renaming: ""

    // What the name being typed is for: "note", or a kind of diagram.
    property string creating: "note"
    function startNote(kind) {
        creating = kind || "note"
        noteRow.visible = true
        noteName.text = ""
        noteName.forceActiveFocus()
    }
    function finishNote(create) {
        noteRow.visible = false
        if (!create || noteName.text.trim() === "") return
        if (creating !== "note") {
            const made = project.newDiagram(noteName.text, creating)
            if (made !== "") root.openDiagram(made)
            return
        }
        const path = project.newNote(noteName.text)
        if (path !== "") project.openExternally(path)
    }

    DropArea {
        anchors.fill: parent
        keys: ["text/uri-list"]
        enabled: project.open
        onDropped: (drop) => project.addUrls(drop.urls)
    }

    // No project yet: say what one is, and offer the recent ones.
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10
        visible: !project.open

        Text {
            Layout.fillWidth: true
            text: qsTr("A project is a folder: your diagrams, plus notes, images, and other files the assistant should know about.")
            color: ui.muted
            font.pixelSize: 12
            wrapMode: Text.Wrap
        }
        Button {
            Layout.fillWidth: true
            text: qsTr("Open project…")
            highlighted: true
            Material.roundedScale: theme.radius
            onClicked: root.pickProject()
        }
        Button {
            Layout.fillWidth: true
            text: qsTr("New project…")
            flat: true
            Material.roundedScale: theme.radius
            onClicked: root.newProject()
        }
        Text {
            visible: project.recent.length > 0
            text: qsTr("Recent")
            color: ui.muted
            font.pixelSize: 11
            font.capitalization: Font.AllUppercase
            font.letterSpacing: 0.6
            topPadding: 6
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 2
            model: project.recent
            delegate: Rectangle {
                id: recentRow
                required property var modelData
                width: ListView.view.width
                height: 40
                radius: Math.min(4, theme.radius)
                color: recentArea.pressed ? ui.pressed : recentArea.containsMouse ? ui.hover : "transparent"
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    x: 8
                    width: parent.width - 16
                    Text { width: parent.width; text: recentRow.modelData.name; color: ui.text; font.pixelSize: 13; elide: Text.ElideRight }
                    Text { width: parent.width; text: recentRow.modelData.folder; color: ui.faint; font.pixelSize: 11; elide: Text.ElideMiddle }
                }
                MouseArea {
                    id: recentArea
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: project.openFolder(recentRow.modelData.path)
                }
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 6
        visible: project.open

        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Text {
                Layout.fillWidth: true
                text: project.name
                color: ui.text
                font.pixelSize: 14
                font.bold: true
                elide: Text.ElideRight
            }
            BarButton {
                text: "+"
                tip: qsTr("Add to the project")
                onClicked: addMenu.popup(this, 0, height)
                Menu {
                    id: addMenu
                    Material.roundedScale: theme.radius
                    MenuItem { text: qsTr("New process (BPMN)…"); onTriggered: root.startNote("bpmn") }
                    MenuItem { text: qsTr("New decision model (DMN)…"); onTriggered: root.startNote("dmn") }
                    MenuItem { text: qsTr("New case model (CMMN)…"); onTriggered: root.startNote("cmmn") }
                    MenuItem { text: qsTr("New blank diagram"); onTriggered: root.newDiagram() }
                    MenuItem { text: qsTr("New note…"); onTriggered: root.startNote() }
                    MenuItem { text: qsTr("Add files…"); onTriggered: root.pickFiles() }
                }
            }
            BarButton {
                text: "⋯"
                tip: qsTr("Project")
                onClicked: projectMenu.popup(this, 0, height)
                Menu {
                    id: projectMenu
                    Material.roundedScale: theme.radius
                    MenuItem { text: qsTr("Show the folder"); onTriggered: project.showFolder() }
                    MenuItem { text: qsTr("Open another project…"); onTriggered: root.pickProject() }
                    MenuItem { text: qsTr("New project…"); onTriggered: root.newProject() }
                    MenuItem { text: qsTr("Close the project"); onTriggered: project.close() }
                }
            }
        }

        RowLayout {
            id: noteRow
            Layout.fillWidth: true
            visible: false
            TextField {
                id: noteName
                Layout.fillWidth: true
                Material.roundedScale: theme.radius
                placeholderText: root.creating === "note" ? qsTr("Name of the note") : qsTr("Name of the diagram")
                font.pixelSize: 13
                onAccepted: root.finishNote(true)
                Keys.onEscapePressed: root.finishNote(false)
            }
        }

        Text {
            Layout.fillWidth: true
            visible: project.fileCount === 0
            text: qsTr("Nothing here yet. Save a diagram into this folder, add a note, or drop files here.")
            color: ui.muted
            font.pixelSize: 12
            wrapMode: Text.Wrap
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: project.files
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            delegate: Rectangle {
                id: row
                required property var modelData
                readonly property bool current: !modelData.folder && doc.filePath === project.absolute(modelData.path)
                width: ListView.view.width
                height: 28
                radius: Math.min(4, theme.radius)
                color: current ? Qt.alpha(theme.accent, 0.18)
                     : rowArea.pressed && !modelData.folder ? ui.pressed
                     : rowArea.containsMouse && !modelData.folder ? ui.hover : "transparent"
                Row {
                    x: 6 + row.modelData.depth * 14
                    width: parent.width - x - 6
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Text {
                        width: 14
                        horizontalAlignment: Text.AlignHCenter
                        text: root.glyphs[row.modelData.kind]
                        color: row.modelData.kind === "diagram" ? ui.accentText : ui.faint
                        font.pixelSize: 13
                    }
                    Text {
                        width: parent.width - 20
                        visible: !renameField.visible
                        text: row.modelData.name
                        color: row.current ? ui.accentText : row.modelData.folder ? ui.muted : ui.soft
                        font.pixelSize: 13
                        elide: Text.ElideMiddle
                    }
                }
                MouseArea {
                    id: rowArea
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: !renameField.visible
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: (mouse) => {
                        if (row.modelData.folder) return
                        if (mouse.button === Qt.RightButton) {
                            rowMenu.path = row.modelData.path
                            rowMenu.diagram = row.modelData.kind === "diagram"
                            rowMenu.versions = project.versions(row.modelData.path)
                            rowMenu.popup()
                        } else if (row.modelData.kind === "diagram") {
                            root.openDiagram(project.absolute(row.modelData.path))
                        } else {
                            project.openExternally(row.modelData.path)
                        }
                    }
                }
                // Typed over in place. Enter renames, Escape or clicking
                // elsewhere leaves the name alone.
                TextInput {
                    id: renameField
                    visible: root.renaming !== "" && root.renaming === row.modelData.path
                    x: 26 + row.modelData.depth * 14
                    width: parent.width - x - 6
                    anchors.verticalCenter: parent.verticalCenter
                    color: ui.text
                    selectionColor: Qt.alpha(theme.accent, 0.45)
                    selectedTextColor: ui.text
                    font.pixelSize: 13
                    clip: true
                    selectByMouse: true
                    onVisibleChanged: {
                        if (!visible) return
                        text = row.modelData.name
                        forceActiveFocus()
                        // The ending is rarely what is being changed.
                        const dot = text.lastIndexOf(".")
                        select(0, dot > 0 ? dot : text.length)
                    }
                    onAccepted: {
                        const path = root.renaming
                        root.renaming = ""
                        project.rename(path, text)
                    }
                    Keys.onEscapePressed: root.renaming = ""
                    onActiveFocusChanged: if (!activeFocus && visible) root.renaming = ""
                    Rectangle {
                        z: -1
                        anchors.fill: parent
                        anchors.margins: -4
                        radius: Math.min(4, theme.radius)
                        color: ui.field
                        border.color: theme.accent
                    }
                }
                ToolTip.visible: rowArea.containsMouse && !row.modelData.folder && !renameField.visible
                ToolTip.delay: 600
                ToolTip.text: row.modelData.kind === "diagram"
                    ? qsTr("%1 · opens here").arg(row.modelData.size)
                    : qsTr("%1 · opens in its own app").arg(row.modelData.size)
            }
        }

        Text {
            Layout.fillWidth: true
            text: qsTr("The assistant can read everything in this folder.")
            color: ui.faint
            font.pixelSize: 11
            wrapMode: Text.Wrap
        }
    }

    Menu {
        id: rowMenu
        property string path: ""
        property bool diagram: false
        property var versions: []
        Material.roundedScale: theme.radius
        MenuItem {
            text: qsTr("Open here")
            visible: rowMenu.diagram
            height: visible ? implicitHeight : 0
            onTriggered: root.openDiagram(project.absolute(rowMenu.path))
        }
        MenuItem { text: qsTr("Open in its own app"); onTriggered: project.openExternally(rowMenu.path) }
        MenuItem {
            text: qsTr("Earlier versions…")
            visible: !rowMenu.diagram && rowMenu.versions.length > 1
            height: visible ? implicitHeight : 0
            onTriggered: { noteVersions.path = rowMenu.path; noteVersions.list = rowMenu.versions; noteVersions.popup() }
        }
        MenuItem { text: qsTr("Rename…"); onTriggered: root.renaming = rowMenu.path }
        MenuItem { text: qsTr("Move to the trash"); onTriggered: project.trash(rowMenu.path) }
    }
    // The kept states of a note; picking one puts it back into the file.
    Menu {
        id: noteVersions
        property string path: ""
        property var list: []
        Material.roundedScale: theme.radius
        MenuItem { enabled: false; text: qsTr("Bring back the version from") }
        Instantiator {
            model: noteVersions.list.slice(0, 15)
            delegate: MenuItem {
                required property var modelData
                text: modelData.when
                onTriggered: project.restoreVersion(noteVersions.path, modelData.id)
            }
            onObjectAdded: (index, object) => noteVersions.insertItem(1 + index, object)
            onObjectRemoved: (index, object) => noteVersions.removeItem(object)
        }
    }
}
