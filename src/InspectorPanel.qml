import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// What is selected, and what can be changed about it. With nothing
// selected it describes the diagram and lists what a reviewer would flag.
Item {
    id: root
    signal reveal(string id)

    readonly property var sel: doc.selected
    property string boundId: ""

    function load() {
        if (nameField.activeFocus && boundId !== "" && boundId !== (sel.id || ""))
            doc.rename(boundId, nameField.text)
        boundId = sel.id || ""
        if (!nameField.activeFocus || nameField.text === "")
            nameField.text = sel.name || ""
    }
    Connections {
        target: doc
        function onSelectedChanged() { root.load() }
    }
    Component.onCompleted: load()

    component Caption: Text {
        color: ui.muted
        font.pixelSize: 11
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 0.6
        topPadding: 6
    }
    component Choice: ComboBox {
        Layout.fillWidth: true
        Material.roundedScale: theme.radius
        textRole: "label"
        valueRole: "value"
        font.pixelSize: 13
    }

    Flickable {
        anchors.fill: parent
        contentHeight: column.height + 24
        clip: true
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        ColumnLayout {
            id: column
            x: 14
            y: 12
            width: parent.width - 28
            spacing: 6

            // Nothing selected: the diagram itself.
            ColumnLayout {
                visible: root.sel.kind === "" && root.sel.count === 0
                Layout.fillWidth: true
                spacing: 6
                Caption { text: qsTr("Diagram") }
                TextField {
                    Layout.fillWidth: true
                    Material.roundedScale: theme.radius
                    text: doc.title
                    font.pixelSize: 14
                    onEditingFinished: doc.setDiagramName(text)
                    onTextChanged: if (!activeFocus) cursorPosition = 0
                }
                GridLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    columns: 4
                    columnSpacing: 6
                    Repeater {
                        model: [
                            { n: doc.stats.steps, t: qsTr("Steps") },
                            { n: doc.stats.flows, t: qsTr("Flows") },
                            { n: doc.stats.pools, t: qsTr("Pools") },
                            { n: doc.stats.lanes, t: qsTr("Lanes") }
                        ]
                        Rectangle {
                            required property var modelData
                            Layout.fillWidth: true
                            height: 52
                            radius: Math.min(4, theme.radius)
                            color: ui.cell
                            Column {
                                anchors.centerIn: parent
                                Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.n; color: ui.text; font.pixelSize: 17; font.bold: true }
                                Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.t; color: ui.muted; font.pixelSize: 11 }
                            }
                        }
                    }
                }
                Caption { text: qsTr("Findings"); topPadding: 12 }
                Text {
                    visible: doc.stats.issues === 0
                    text: doc.empty ? qsTr("Nothing here yet.") : qsTr("No loose ends found.")
                    color: ui.muted
                    font.pixelSize: 13
                }
                Repeater {
                    model: { doc.revision; return doc.issues() }
                    Rectangle {
                        id: finding
                        required property var modelData
                        Layout.fillWidth: true
                        implicitHeight: findingText.implicitHeight + 14
                        radius: Math.min(4, theme.radius)
                        color: findingArea.containsMouse ? ui.hover : ui.cell
                        Rectangle { width: 3; height: parent.height; color: finding.modelData.level === "error" ? "#ff6b6b" : "#f5c451" }
                        Text {
                            id: findingText
                            x: 11
                            y: 7
                            width: parent.width - 18
                            text: finding.modelData.message
                            color: ui.soft
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                        }
                        MouseArea {
                            id: findingArea
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: { doc.select(finding.modelData.id); root.reveal(finding.modelData.id) }
                        }
                    }
                }
            }

            Text {
                visible: root.sel.count > 1
                text: qsTr("%n elements selected", "", root.sel.count)
                color: ui.soft
                font.pixelSize: 14
                topPadding: 8
            }

            // One element or one flow.
            ColumnLayout {
                visible: root.sel.kind !== ""
                Layout.fillWidth: true
                spacing: 6

                Caption { text: root.sel.typeLabel || "" }
                TextArea {
                    id: nameField
                    Layout.fillWidth: true
                    Material.roundedScale: theme.radius
                    placeholderText: qsTr("Name")
                    wrapMode: TextEdit.Wrap
                    font.pixelSize: 14
                    onEditingFinished: if (root.boundId !== "") doc.rename(root.boundId, text)
                }

                Caption { text: qsTr("Type"); visible: typeBox.visible }
                Choice {
                    id: typeBox
                    visible: !root.sel.container
                    model: {
                        translator.language
                        return doc.typeChoices(root.sel.type || "").map(t => ({ label: t.label, value: t.type }))
                    }
                    currentIndex: { model; return indexOfValue(root.sel.type) }
                    onActivated: doc.setType(root.sel.id, currentValue)
                }

                Caption { text: qsTr("Trigger"); visible: eventBox.visible }
                Choice {
                    id: eventBox
                    visible: !!root.sel.isEvent
                    model: [
                        { label: qsTr("None"), value: "" },
                        { label: qsTr("Message"), value: "message" },
                        { label: qsTr("Timer"), value: "timer" },
                        { label: qsTr("Error"), value: "error" },
                        { label: qsTr("Escalation"), value: "escalation" },
                        { label: qsTr("Signal"), value: "signal" },
                        { label: qsTr("Conditional"), value: "conditional" },
                        { label: qsTr("Link"), value: "link" },
                        { label: qsTr("Compensation"), value: "compensate" },
                        { label: qsTr("Cancellation"), value: "cancel" },
                        { label: qsTr("Terminate"), value: "terminate" },
                        { label: qsTr("Multiple"), value: "multiple" },
                        { label: qsTr("Parallel multiple"), value: "parallelMultiple" }
                    ]
                    currentIndex: { model; return Math.max(0, indexOfValue(root.sel.eventDefinition || "")) }
                    onActivated: doc.setProp(root.sel.id, "eventDefinition", currentValue)
                }
                Switch {
                    visible: !!root.sel.canInterrupt
                    text: qsTr("Interrupts the activity")
                    checked: root.sel.interrupting !== false
                    onToggled: doc.setProp(root.sel.id, "interrupting", checked ? undefined : false)
                }

                Caption { text: qsTr("Repetition"); visible: markerBox.visible }
                Choice {
                    id: markerBox
                    visible: !!root.sel.isActivity
                    model: [
                        { label: qsTr("Once"), value: "" },
                        { label: qsTr("Loop"), value: "loop" },
                        { label: qsTr("Several at once"), value: "parallel" },
                        { label: qsTr("Several in sequence"), value: "sequential" }
                    ]
                    currentIndex: { model; return Math.max(0, indexOfValue(root.sel.marker || "")) }
                    onActivated: doc.setProp(root.sel.id, "marker", currentValue)
                }

                Switch {
                    visible: !!root.sel.isSequenceFlow
                    text: qsTr("Default path")
                    checked: !!root.sel["default"]
                    onToggled: doc.setProp(root.sel.id, "default", checked ? true : undefined)
                }
                Switch {
                    visible: !!root.sel.isSequenceFlow
                    text: qsTr("Has a condition")
                    checked: !!root.sel.conditional
                    onToggled: doc.setProp(root.sel.id, "conditional", checked ? true : undefined)
                }
                Text {
                    visible: root.sel.kind === "edge"
                    Layout.fillWidth: true
                    text: root.sel.pinned ? qsTr("An end of this flow was placed by hand and stays where it is.")
                                          : qsTr("Drag either end onto a connection point, anywhere along the edge of a shape, or onto another shape.")
                    color: ui.muted
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    topPadding: 6
                }
                BarButton {
                    visible: root.sel.kind === "edge" && !!root.sel.pinned
                    text: qsTr("Route automatically again")
                    onClicked: doc.resetRoute(root.sel.id)
                }
                Text {
                    visible: root.sel.kind === "edge"
                    Layout.fillWidth: true
                    text: (root.sel.from || "") + "  →  " + (root.sel.to || "")
                    color: ui.muted
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    topPadding: 6
                }

                Caption { text: qsTr("Details"); topPadding: 14 }
                Text {
                    Layout.fillWidth: true
                    text: "ID  " + (root.sel.id || "")
                          + (root.sel.kind === "node" ? "\n" + qsTr("Position") + "  " + root.sel.x + ", " + root.sel.y
                             + "\n" + qsTr("Size") + "  " + root.sel.w + " × " + root.sel.h : "")
                    color: ui.muted
                    font.pixelSize: 12
                    lineHeight: 1.35
                    wrapMode: Text.WrapAnywhere
                }
            }
        }
    }
}
