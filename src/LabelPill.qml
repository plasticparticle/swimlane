import QtQuick

// One label, as a pill. With `removable` it carries a cross; `suggested`
// draws it as an offer rather than as something that is set.
Rectangle {
    id: root
    property string text: ""
    property bool removable: false
    property bool suggested: false
    signal clicked()
    signal removed()

    implicitWidth: Math.min(row.implicitWidth + 18, 220)
    implicitHeight: 22
    radius: height / 2
    color: suggested ? (area.containsMouse ? ui.hover : "transparent") : Qt.alpha(theme.accent, 0.2)
    border.width: suggested ? 1 : 0
    border.color: ui.pressed

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 5
        Text {
            width: Math.min(implicitWidth, 220 - 18 - (root.removable ? 16 : 0))
            text: (root.suggested ? "+ " : "") + root.text
            color: root.suggested ? ui.muted : ui.accentText
            font.pixelSize: 12
            elide: Text.ElideRight
        }
        Text {
            visible: root.removable
            text: "✕"
            color: cross.containsMouse ? ui.text : ui.accentText
            font.pixelSize: 10
            anchors.verticalCenter: parent.verticalCenter
            MouseArea {
                id: cross
                anchors.fill: parent
                anchors.margins: -5
                hoverEnabled: true
                onClicked: root.removed()
            }
        }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        z: -1
        hoverEnabled: true
        onClicked: root.clicked()
    }
}
