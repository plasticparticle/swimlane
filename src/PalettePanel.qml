import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Swimlane

// Every shape of the chosen notation. A click drops the shape into the
// view; a drag puts it exactly where it is released.
Rectangle {
    id: root
    color: ui.panel
    property string notation: "bpmn"
    signal picked(string type)
    signal dragMoved(string type, real x, real y)
    signal dropped(string type, real x, real y)

    readonly property var notations: [
        { key: "bpmn", label: qsTr("BPMN 2.0") },
        { key: "dmn", label: qsTr("DMN decisions") },
        { key: "cmmn", label: qsTr("CMMN cases") },
        { key: "epc", label: qsTr("EPC") },
        { key: "flow", label: qsTr("Flowchart") },
        { key: "vc", label: qsTr("Value chain") }
    ]

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8

        ComboBox {
            Layout.fillWidth: true
            Material.roundedScale: theme.radius
            model: root.notations
            textRole: "label"
            valueRole: "key"
            font.pixelSize: 13
            currentIndex: Math.max(0, root.notations.findIndex(n => n.key === root.notation))
            onActivated: root.notation = currentValue
        }
        // An opened diagram brings the shapes of its own notation.
        Connections {
            target: doc
            function onLoaded() { if (!doc.empty) root.notation = doc.notation() }
        }

        Flickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: groups.height
            clip: true
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            Column {
                id: groups
                width: parent.width
                spacing: 6
                Repeater {
                    model: { translator.language; return doc.palette(root.notation) }
                    Column {
                        id: group
                        required property var modelData
                        width: groups.width
                        spacing: 4
                        Text {
                            text: group.modelData.title
                            color: ui.muted
                            font.pixelSize: 11
                            font.capitalization: Font.AllUppercase
                            font.letterSpacing: 0.6
                            topPadding: 6
                        }
                        Flow {
                            width: parent.width
                            spacing: 4
                            Repeater {
                                model: group.modelData.items
                                Rectangle {
                                    id: cell
                                    required property var modelData
                                    width: 46
                                    height: 42
                                    radius: Math.min(4, theme.radius)
                                    color: cellArea.pressed ? ui.pressed : cellArea.containsMouse ? ui.hover : ui.cell
                                    ShapeIcon {
                                        anchors.fill: parent
                                        anchors.margins: 6
                                        type: cell.modelData.type
                                        accent: theme.accent; dark: !ui.light
                                    }
                                    MouseArea {
                                        id: cellArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        // Inside a Flickable, or the drag is taken away after a few pixels.
                                        preventStealing: true
                                        property bool dragging: false
                                        property point start
                                        onPressed: (mouse) => { start = Qt.point(mouse.x, mouse.y); dragging = false }
                                        onPositionChanged: (mouse) => {
                                            if (!pressed) return
                                            if (!dragging && Math.abs(mouse.x - start.x) + Math.abs(mouse.y - start.y) > 8) dragging = true
                                            if (dragging) {
                                                const p = mapToItem(null, mouse.x, mouse.y)
                                                root.dragMoved(cell.modelData.type, p.x, p.y)
                                            }
                                        }
                                        onReleased: (mouse) => {
                                            const p = mapToItem(null, mouse.x, mouse.y)
                                            if (dragging) root.dropped(cell.modelData.type, p.x, p.y)
                                            else root.picked(cell.modelData.type)
                                            dragging = false
                                        }
                                        onCanceled: { dragging = false; root.dropped("", 0, 0) }
                                    }
                                    ToolTip.visible: cellArea.containsMouse && !cellArea.pressed
                                    ToolTip.delay: 400
                                    ToolTip.text: cell.modelData.label
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
