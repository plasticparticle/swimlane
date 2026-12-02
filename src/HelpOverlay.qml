import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// Every shortcut, shown with ?.
Rectangle {
    id: root
    color: Qt.rgba(0, 0, 0, 0.72)
    signal dismissed()

    readonly property var keys: [
        [qsTr("Open"), "Ctrl+O"], [qsTr("Open a project folder"), "Ctrl+Shift+O"], [qsTr("New project"), "Ctrl+Shift+N"], [qsTr("Save"), "Ctrl+S"], [qsTr("Save as"), "Ctrl+Shift+S"],
        [qsTr("New diagram"), "Ctrl+N"], [qsTr("Export"), "Ctrl+E"],
        [qsTr("Undo / redo"), "Ctrl+Z / Ctrl+Shift+Z"], [qsTr("Fit the diagram into view"), "Space"],
        [qsTr("Zoom in / out / 100 %"), "+ / − / 1"], [qsTr("Arrange automatically"), "Ctrl+L"], [qsTr("Draw all flows afresh"), "Ctrl+R"],
        [qsTr("Rename"), "F2"], [qsTr("Connect from the selection"), "C"],
        [qsTr("Add task / gateway / end event"), "T / G / E"], [qsTr("Delete"), "Del"],
        [qsTr("Copy / paste"), "Ctrl+C / Ctrl+V"], [qsTr("Select everything"), "Ctrl+A"],
        [qsTr("Ask the assistant"), "Ctrl+K"], [qsTr("Search the diagram"), "Ctrl+F"], [qsTr("Overview map"), "M"], [qsTr("Next / previous tab"), "Ctrl+Tab"], [qsTr("Close the tab"), "Ctrl+W"], [qsTr("Properties"), "I"], [qsTr("Palette"), "P"], [qsTr("Project files"), "F"],
        [qsTr("Light or dark mode"), "L"], [qsTr("Cancel"), "Esc"], [qsTr("This overview"), "?"], [qsTr("Quit"), "Q"]
    ]

    MouseArea { anchors.fill: parent; onClicked: root.dismissed() }

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 60, 720)
        height: Math.min(parent.height - 60, grid.height + 130)
        radius: theme.radius
        color: ui.panel
        border.color: ui.border

        Text { x: 28; y: 22; text: qsTr("Keyboard and mouse"); color: ui.text; font.pixelSize: 17; font.bold: true }
        Grid {
            id: grid
            x: 28
            y: 62
            width: parent.width - 56
            columns: 2
            columnSpacing: 28
            rowSpacing: 7
            Repeater {
                model: root.keys
                Row {
                    required property var modelData
                    width: (grid.width - 28) / 2
                    Text { width: parent.width * 0.6; text: modelData[0]; color: ui.soft; font.pixelSize: 13; elide: Text.ElideRight }
                    Text { width: parent.width * 0.4; text: modelData[1]; color: ui.accentText; font.pixelSize: 13; horizontalAlignment: Text.AlignRight }
                }
            }
        }
        Text {
            x: 28
            anchors.top: grid.bottom
            width: parent.width - 56
            topPadding: 12
            text: qsTr("Drag empty space to move the view, scroll to zoom. Shift-drag selects an area; hold Alt to move without the grid. Double-click anything to rename it. A shape with a tab on its corner has more behind it: double-click opens the linked diagram, the decision table, or the steps inside, and F2 renames it.")
            color: ui.muted
            font.pixelSize: 12
            wrapMode: Text.Wrap
        }
    }
}
