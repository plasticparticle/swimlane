import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// One side of the window: columns of panels beside the canvas. A column
// stacks cells, and a cell shows one panel, or several as tabs. The window
// owns the arrangement and the panels themselves; this only draws the frames
// and reports what the user drags where.
Row {
    id: dock

    property var host
    property string side: "left"
    property var columns: []

    Repeater {
        model: dock.columns

        Item {
            id: column
            required property var modelData
            required property int index
            // Sizes follow the pointer while a divider is dragged and are
            // written back on release: writing rebuilds the frames, and that
            // would take the divider away from under the pointer.
            property real wide: modelData.width > 0 ? modelData.width : dock.host.naturalWidth(modelData)
            property var shares: modelData.cells.map(cell => cell.share > 0 ? cell.share : 1)
            readonly property real shareSum: shares.reduce((a, b) => a + b, 0)

            width: wide + 1
            height: dock.height

            Rectangle {
                x: dock.side === "left" ? column.wide : 0
                width: 1
                height: parent.height
                color: ui.border
            }

            Column {
                x: dock.side === "left" ? 0 : 1
                width: column.wide
                height: parent.height

                Repeater {
                    model: column.modelData.cells

                    Rectangle {
                        id: cell
                        required property var modelData
                        required property int index
                        readonly property var panels: modelData.panels
                        readonly property string shown: modelData.current
                        readonly property bool dockCell: true

                        width: column.wide
                        height: column.height * column.shares[index] / column.shareSum
                        color: ui.panel
                        clip: true

                        Component.onCompleted: {
                            dock.host.cells.push(cell)
                            dock.host.seat(cell.shown, seat)
                        }
                        Component.onDestruction: {
                            const at = dock.host.cells.indexOf(cell)
                            if (at >= 0) dock.host.cells.splice(at, 1)
                        }

                        // The divider to the cell above.
                        Rectangle {
                            visible: cell.index > 0
                            width: parent.width
                            height: 1
                            color: ui.border
                            z: 3
                            MouseArea {
                                y: -3
                                width: parent.width
                                height: 7
                                cursorShape: Qt.SizeVerState
                                preventStealing: true
                                property real from: 0
                                property var before: []
                                onPressed: (mouse) => { from = mapToItem(column, 0, mouse.y).y; before = column.shares.slice() }
                                onPositionChanged: (mouse) => {
                                    const moved = (mapToItem(column, 0, mouse.y).y - from) / column.height * column.shareSum
                                    const least = 90 / column.height * column.shareSum
                                    const next = before.slice()
                                    const step = Math.max(least - before[cell.index - 1], Math.min(before[cell.index] - least, moved))
                                    next[cell.index - 1] = before[cell.index - 1] + step
                                    next[cell.index] = before[cell.index] - step
                                    column.shares = next
                                }
                                onReleased: Qt.callLater(dock.host.setShares, dock.side, column.index, column.shares)
                            }
                        }

                        Item {
                            id: header
                            y: cell.index > 0 ? 1 : 0
                            width: parent.width
                            height: 46

                            Row {
                                id: tabs
                                x: 8
                                y: 8
                                width: parent.width - 16 - closer.width - 4
                                spacing: 4

                                Repeater {
                                    model: cell.panels

                                    Rectangle {
                                        id: tab
                                        required property string modelData
                                        readonly property bool current: modelData === cell.shown
                                        width: (tabs.width - (cell.panels.length - 1) * tabs.spacing) / cell.panels.length
                                        height: 30
                                        radius: Math.min(4, theme.radius)
                                        color: current && cell.panels.length > 1 ? Qt.alpha(theme.accent, 0.18)
                                             : grip.pressed ? ui.pressed : grip.containsMouse ? ui.hover : "transparent"

                                        Text {
                                            anchors.centerIn: parent
                                            width: Math.min(implicitWidth, parent.width - 8)
                                            text: dock.host.panelTitles[tab.modelData]
                                            color: tab.current && cell.panels.length > 1 ? ui.accentText : ui.soft
                                            font.pixelSize: 13
                                            elide: Text.ElideRight
                                        }
                                        // A click picks the tab, a drag takes the panel
                                        // along to wherever it is dropped.
                                        MouseArea {
                                            id: grip
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            preventStealing: true
                                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                                            cursorShape: dock.host.dragPanel !== "" ? Qt.ClosedHandCursor : Qt.ArrowCursor
                                            property point from
                                            onPressed: (mouse) => from = Qt.point(mouse.x, mouse.y)
                                            onPositionChanged: (mouse) => {
                                                if (!(pressedButtons & Qt.LeftButton)) return
                                                if (dock.host.dragPanel === "" && Math.abs(mouse.x - from.x) + Math.abs(mouse.y - from.y) < 10) return
                                                const at = mapToItem(null, mouse.x, mouse.y)
                                                dock.host.dragTo(tab.modelData, at.x, at.y)
                                            }
                                            onReleased: (mouse) => {
                                                if (dock.host.dragPanel !== "") Qt.callLater(dock.host.dropPanel)
                                                else if (mouse.button === Qt.RightButton) dock.host.panelMenu()
                                                else Qt.callLater(dock.host.showPanel, tab.modelData)
                                            }
                                            onCanceled: dock.host.cancelDrag()
                                        }
                                        ToolTip.visible: grip.containsMouse && !grip.pressed && dock.host.dragPanel === ""
                                        ToolTip.delay: 900
                                        ToolTip.text: qsTr("Drag to move this panel: beside another, below it, or to the other side")
                                    }
                                }
                            }
                            BarButton {
                                id: closer
                                x: parent.width - width - 8
                                y: 8
                                implicitWidth: 26
                                text: "✕"
                                tip: qsTr("Close this panel")
                                onClicked: Qt.callLater(dock.host.hidePanel, cell.shown)
                            }
                            Rectangle { y: parent.height - 1; width: parent.width; height: 1; color: ui.border }
                        }

                        Item {
                            id: seat
                            y: header.y + header.height
                            width: parent.width
                            height: parent.height - y
                        }
                    }
                }
            }

            // The edge towards the canvas makes the column wider or narrower.
            MouseArea {
                x: dock.side === "left" ? column.wide - 3 : -3
                width: 7
                height: parent.height
                z: 5
                cursorShape: Qt.SizeHorCursor
                preventStealing: true
                property real from: 0
                property real before: 0
                onPressed: (mouse) => { from = mapToItem(null, mouse.x, 0).x; before = column.wide }
                onPositionChanged: (mouse) => {
                    const moved = mapToItem(null, mouse.x, 0).x - from
                    column.wide = Math.max(170, Math.min(760, before + (dock.side === "left" ? moved : -moved)))
                }
                onReleased: Qt.callLater(dock.host.setWidth, dock.side, column.index, Math.round(column.wide))
            }
        }
    }
}
