import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A quiet text button for the top bar and the panels.
Item {
    id: root
    property string text: ""
    property string tip: ""
    property bool active: false
    property bool enabledLook: enabled
    signal clicked()

    implicitWidth: label.implicitWidth + 20
    implicitHeight: 30
    opacity: enabled ? 1 : 0.35

    Rectangle {
        anchors.fill: parent
        radius: Math.min(4, theme.radius)
        color: root.active ? Qt.alpha(theme.accent, 0.18) : area.pressed ? ui.pressed : area.containsMouse ? ui.hover : "transparent"
    }
    Text {
        id: label
        anchors.centerIn: parent
        text: root.text
        color: root.active ? ui.accentText : ui.soft
        font.pixelSize: 13
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        onClicked: root.clicked()
    }
    ToolTip.visible: area.containsMouse && root.tip !== ""
    ToolTip.delay: 500
    ToolTip.text: root.tip
}
