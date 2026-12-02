import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Dialogs
import QtQml.Models

// What is selected, and what can be changed about it. With nothing
// selected it describes the diagram and lists what a reviewer would flag.
Item {
    id: root
    signal reveal(string id)
    signal openTable(string id)
    signal followLink(string link)

    readonly property var sel: doc.selected
    property string boundId: ""

    function load() {
        // What was being typed belongs to the element it was typed for.
        if (boundId !== "" && boundId !== (sel.id || "")) {
            if (nameField.activeFocus) doc.rename(boundId, nameField.text)
            if (notesField.activeFocus) doc.setProp(boundId, "notes", notesField.text)
            if (dataField.activeFocus) doc.setProp(boundId, "data", dataField.text)
            labelField.text = ""
        }
        boundId = sel.id || ""
        if (!nameField.activeFocus || nameField.text === "")
            nameField.text = sel.name || ""
        if (!notesField.activeFocus) notesField.text = sel.notes || ""
        if (!dataField.activeFocus) dataField.text = sel.data || ""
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
    property bool editingColors: false
    property bool dataAsText: false

    // The data description is text, one field per line: "name: type -
    // description". The table is another way to edit the same text.
    readonly property var dataRows: parseData(sel.data || "")
    function parseData(text) {
        const rows = []
        for (const raw of text.split("\n")) {
            const line = raw.trim()
            if (line === "") continue
            const colon = line.indexOf(":")
            let name = colon < 0 ? line : line.slice(0, colon).trim()
            let rest = colon < 0 ? "" : line.slice(colon + 1).trim()
            let description = ""
            if (colon < 0 && line.indexOf(" - ") >= 0) { name = line.slice(0, line.indexOf(" - ")).trim(); rest = line.slice(line.indexOf(" - ")) }
            const dash = rest.indexOf(" - ")
            if (rest.startsWith("- ")) { description = rest.slice(2).trim(); rest = "" }
            else if (dash >= 0) { description = rest.slice(dash + 3).trim(); rest = rest.slice(0, dash).trim() }
            rows.push({ name: name, type: rest, description: description })
        }
        return rows
    }
    function writeData(rows) {
        const lines = rows.filter(r => (r.name + r.type + r.description).trim() !== "").map(r =>
            (r.name.trim() || "?") + (r.type.trim() !== "" ? ": " + r.type.trim() : "")
            + (r.description.trim() !== "" ? (r.type.trim() !== "" ? " - " : ": - ") + r.description.trim() : ""))
        if (sel.id) doc.setProp(sel.id, "data", lines.join("\n"))
    }
    function setDataCell(index, key, value) {
        const rows = parseData(sel.data || "")
        if (index >= rows.length || rows[index][key] === value.trim()) return
        rows[index][key] = value.replace(/\n/g, " ")
        writeData(rows)
    }
    function removeDataRow(index) {
        const rows = parseData(sel.data || "")
        rows.splice(index, 1)
        writeData(rows)
    }
    function addDataRow() {
        const rows = parseData(sel.data || "")
        let n = rows.length + 1
        while (rows.some(r => r.name === "field" + n)) ++n
        rows.push({ name: "field" + n, type: "string", description: "" })
        writeData(rows)
    }
    component DataCell: TextField {
        Material.roundedScale: theme.radius
        Material.containerStyle: Material.Filled
        topPadding: 4; bottomPadding: 4
        leftPadding: 8; rightPadding: 6
        implicitHeight: 30
        font.pixelSize: 12
        // Material would float a placeholder into the text at this height.
        property string hint: ""
        Text {
            visible: parent.text === ""
            x: parent.leftPadding
            anchors.verticalCenter: parent.verticalCenter
            text: parent.hint
            color: ui.faint
            font.pixelSize: 12
        }
    }

    ColorDialog {
        id: colorDialog
        property string colorId: ""
        title: qsTr("Choose a colour")
        onAccepted: {
            if (colorId === "") doc.addColor(qsTr("New colour"), selectedColor.toString())
            else doc.changeColor(colorId, "", selectedColor.toString())
        }
    }

    // The colours of the palette as dots; a click colours the selection.
    component Swatches: Flow {
        id: swatches
        Layout.fillWidth: true
        spacing: 6
        Rectangle {
            width: 24; height: 24; radius: 12
            color: "transparent"
            border.width: (root.sel.color || "") === "" && root.sel.count === 1 ? 2 : 1
            border.color: (root.sel.color || "") === "" && root.sel.count === 1 ? ui.text : ui.muted
            Rectangle { anchors.centerIn: parent; width: 16; height: 1.5; rotation: -45; color: ui.muted }
            MouseArea {
                id: noneArea
                anchors.fill: parent
                hoverEnabled: true
                onClicked: doc.colorSelection("")
            }
            ToolTip.visible: noneArea.containsMouse
            ToolTip.delay: 400
            ToolTip.text: qsTr("The usual colour")
        }
        Repeater {
            model: doc.colors
            Rectangle {
                id: dot
                required property var modelData
                readonly property bool current: root.sel.color === modelData.id
                width: 24; height: 24; radius: 12
                color: modelData.color
                border.width: current ? 2 : 0
                border.color: ui.text
                Rectangle {
                    visible: dot.current
                    anchors.centerIn: parent
                    width: 18; height: 18; radius: 9
                    color: "transparent"
                    border.width: 2
                    border.color: ui.panel
                }
                MouseArea {
                    id: dotArea
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: doc.colorSelection(dot.current ? "" : dot.modelData.id)
                }
                ToolTip.visible: dotArea.containsMouse
                ToolTip.delay: 400
                ToolTip.text: modelData.name
            }
        }
        BarButton {
            implicitHeight: 24
            text: root.editingColors ? qsTr("Done") : qsTr("Edit…")
            tip: qsTr("Add, rename, change, or delete the colours of the palette")
            onClicked: root.editingColors = !root.editingColors
        }
    }

    // The palette itself: one row per colour, and a row to add one.
    component PaletteEditor: ColumnLayout {
        Layout.fillWidth: true
        spacing: 4
        Repeater {
            model: doc.colors
            RowLayout {
                id: entry
                required property var modelData
                Layout.fillWidth: true
                spacing: 6
                Rectangle {
                    width: 24; height: 24; radius: 12
                    color: entry.modelData.color
                    MouseArea {
                        id: pickArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            colorDialog.colorId = entry.modelData.id
                            colorDialog.selectedColor = entry.modelData.color
                            colorDialog.open()
                        }
                    }
                    ToolTip.visible: pickArea.containsMouse
                    ToolTip.delay: 400
                    ToolTip.text: qsTr("Choose another colour")
                }
                TextField {
                    Layout.fillWidth: true
                    Material.roundedScale: theme.radius
                    Material.containerStyle: Material.Filled
                    topPadding: 4; bottomPadding: 4
                    implicitHeight: 30
                    text: entry.modelData.name
                    font.pixelSize: 13
                    onEditingFinished: doc.changeColor(entry.modelData.id, text, "")
                }
                TextField {
                    Layout.preferredWidth: 84
                    Material.roundedScale: theme.radius
                    Material.containerStyle: Material.Filled
                    topPadding: 4; bottomPadding: 4
                    leftPadding: 8; rightPadding: 6
                    implicitHeight: 30
                    text: entry.modelData.color
                    font.family: "monospace"
                    font.pixelSize: 12
                    onEditingFinished: {
                        doc.changeColor(entry.modelData.id, "", text.charAt(0) === "#" ? text : "#" + text)
                        text = Qt.binding(() => entry.modelData.color)
                    }
                }
                BarButton {
                    implicitWidth: 26
                    text: "✕"
                    tip: {
                        doc.revision
                        const used = doc.colorUse(entry.modelData.id)
                        return used === 0 ? qsTr("Delete this colour")
                                          : qsTr("Delete this colour; %n element(s) using it go back to the usual colour", "", used)
                    }
                    onClicked: doc.removeColor(entry.modelData.id)
                }
            }
        }
        BarButton {
            text: qsTr("+ Add a colour…")
            onClicked: {
                colorDialog.colorId = ""
                colorDialog.selectedColor = "#3D8BE8"
                colorDialog.open()
            }
        }
        Text {
            Layout.fillWidth: true
            text: qsTr("In a project, all its diagrams share this palette; otherwise it is saved with the diagram. Click a dot to change its colour.")
            color: ui.faint
            font.pixelSize: 11
            wrapMode: Text.Wrap
        }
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
                Caption { text: qsTr("Colours"); topPadding: 12 }
                PaletteEditor {}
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
            ColumnLayout {
                visible: root.sel.count > 1
                Layout.fillWidth: true
                spacing: 6
                Caption { text: qsTr("Line up") }
                Flow {
                    Layout.fillWidth: true
                    spacing: 2
                    Repeater {
                        model: [
                            { how: "left", glyph: "⇤", tip: qsTr("Left edges on one line") },
                            { how: "center", glyph: "↔", tip: qsTr("Centres on one upright line") },
                            { how: "right", glyph: "⇥", tip: qsTr("Right edges on one line") },
                            { how: "top", glyph: "⤒", tip: qsTr("Top edges on one line") },
                            { how: "middle", glyph: "↕", tip: qsTr("Centres on one level line") },
                            { how: "bottom", glyph: "⤓", tip: qsTr("Bottom edges on one line") },
                            { how: "spreadH", glyph: "⋯", tip: qsTr("Equal gaps from left to right (three or more)") },
                            { how: "spreadV", glyph: "⋮", tip: qsTr("Equal gaps from top to bottom (three or more)") }
                        ]
                        BarButton {
                            required property var modelData
                            implicitWidth: 34
                            text: modelData.glyph
                            tip: modelData.tip
                            onClicked: doc.align(modelData.how)
                        }
                    }
                }
                Caption { text: qsTr("Colour") }
                Swatches {}
                PaletteEditor { visible: root.editingColors }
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

                RowLayout {
                    visible: !!root.sel.isLane
                    Layout.fillWidth: true
                    BarButton { text: root.sel.laneRows ? qsTr("Move up") : qsTr("Move left"); tip: qsTr("Swap this lane with its neighbour"); onClicked: doc.moveLane(root.sel.id, -1) }
                    BarButton { text: root.sel.laneRows ? qsTr("Move down") : qsTr("Move right"); tip: qsTr("Swap this lane with its neighbour"); onClicked: doc.moveLane(root.sel.id, 1) }
                }
                // The rules are the point of a decision, so the way to
                // them is a proper button and not one more quiet link.
                Button {
                    visible: !!root.sel.isDecisionShape
                    Layout.fillWidth: true
                    Material.roundedScale: theme.radius
                    highlighted: !!root.sel.table
                    font.pixelSize: 13
                    text: root.sel.table ? qsTr("Show the %n rule(s)…", "", root.sel.ruleCount) : qsTr("Add a decision table…")
                    onClicked: root.openTable(root.sel.id)
                }
                BarButton {
                    visible: !!root.sel.isDecisionShape && !!root.sel.table
                    text: root.sel.tableShown ? qsTr("Fold the rules away") : qsTr("Show the rules in the diagram")
                    tip: qsTr("The same as a click on the rule count on top of the decision")
                    onClicked: doc.showTable(root.sel.id, !root.sel.tableShown)
                }
                Text {
                    visible: !!root.sel.isDecisionShape && !!root.sel.table
                    Layout.fillWidth: true
                    text: qsTr("A double click on the decision opens its table too.")
                    color: ui.faint
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                }
                BarButton {
                    visible: !!root.sel.isSubProcess && (root.sel.insideCount > 0 || !root.sel.collapsed)
                    text: root.sel.collapsed ? qsTr("Show the %n step(s) inside", "", root.sel.insideCount) : qsTr("Close it again")
                    tip: root.sel.collapsed ? qsTr("Opens the sub-process up; what stands to its right moves over")
                                            : qsTr("Hides the inside; it stays in the file")
                    onClicked: doc.setCollapsed(root.sel.id, !root.sel.collapsed)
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

                Caption { text: qsTr("Paper"); visible: stickerBox.visible }
                Choice {
                    id: stickerBox
                    visible: (root.sel.sticker || "") !== ""
                    model: [
                        { label: qsTr("Yellow"), value: "yellow" },
                        { label: qsTr("Green"), value: "green" },
                        { label: qsTr("Blue"), value: "blue" },
                        { label: qsTr("Pink"), value: "pink" },
                        { label: qsTr("Orange"), value: "orange" }
                    ]
                    currentIndex: { model; return Math.max(0, indexOfValue(root.sel.sticker || "yellow")) }
                    onActivated: doc.setProp(root.sel.id, "sticker", currentValue)
                }

                Caption { text: qsTr("Colour"); topPadding: 14 }
                Swatches {}
                PaletteEditor { visible: root.editingColors }

                Caption { text: qsTr("Leads to"); topPadding: 14; visible: root.sel.kind === "node" }
                RowLayout {
                    visible: root.sel.kind === "node"
                    Layout.fillWidth: true
                    spacing: 4
                    TextField {
                        id: linkField
                        Layout.fillWidth: true
                        Material.roundedScale: theme.radius
                        placeholderText: qsTr("A file of the project")
                        font.pixelSize: 13
                        text: root.sel.link || ""
                        onEditingFinished: if (root.boundId !== "" && text !== (root.sel.link || "")) doc.setProp(root.boundId, "link", text.trim())
                    }
                    BarButton {
                        text: "▾"
                        tip: qsTr("Choose a file of the project")
                        visible: project.open
                        onClicked: linkMenu.popup(this, 0, height)
                        Menu {
                            id: linkMenu
                            Material.roundedScale: theme.radius
                            width: 280
                            Instantiator {
                                model: project.open ? project.files.filter(f => !f.folder && project.absolute(f.path) !== doc.filePath).slice(0, 40) : []
                                delegate: MenuItem {
                                    required property var modelData
                                    text: modelData.path
                                    onTriggered: doc.setProp(root.sel.id, "link", modelData.path)
                                }
                                onObjectAdded: (index, object) => linkMenu.insertItem(index, object)
                                onObjectRemoved: (index, object) => linkMenu.removeItem(object)
                            }
                        }
                    }
                    BarButton {
                        text: qsTr("Open")
                        enabled: (root.sel.link || "") !== ""
                        tip: qsTr("Open what this element leads to (double-click on the shape)")
                        onClicked: root.followLink(root.sel.link)
                    }
                }

                Caption { text: qsTr("Labels"); topPadding: 14 }
                Flow {
                    Layout.fillWidth: true
                    visible: (root.sel.labels || []).length > 0
                    spacing: 5
                    Repeater {
                        model: root.sel.labels || []
                        LabelPill {
                            required property string modelData
                            text: modelData
                            removable: true
                            onRemoved: doc.removeLabel(root.sel.id, modelData)
                        }
                    }
                }
                TextField {
                    id: labelField
                    Layout.fillWidth: true
                    Material.roundedScale: theme.radius
                    placeholderText: qsTr("Add a label, then Enter")
                    font.pixelSize: 13
                    onAccepted: { if (root.boundId !== "") doc.addLabel(root.boundId, text); text = "" }
                }
                Flow {
                    id: offers
                    readonly property var list: doc.knownLabels.filter(l => (root.sel.labels || []).indexOf(l) < 0).slice(0, 10)
                    Layout.fillWidth: true
                    visible: list.length > 0
                    spacing: 5
                    Repeater {
                        model: offers.list
                        LabelPill {
                            required property string modelData
                            text: modelData
                            suggested: true
                            onClicked: doc.addLabel(root.sel.id, modelData)
                        }
                    }
                }

                Caption { text: qsTr("Notes"); topPadding: 14 }
                TextArea {
                    id: notesField
                    Layout.fillWidth: true
                    Layout.minimumHeight: 96
                    Material.roundedScale: theme.radius
                    wrapMode: TextEdit.Wrap
                    font.pixelSize: 13
                    onEditingFinished: if (root.boundId !== "") doc.setProp(root.boundId, "notes", text)
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTr("Free text in Markdown: background, rules, open questions.")
                    color: ui.faint
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                }
                RowLayout {
                    Layout.fillWidth: true
                    Caption { text: qsTr("Data"); Layout.fillWidth: true }
                    BarButton {
                        implicitHeight: 24
                        text: root.dataAsText ? qsTr("As a table") : qsTr("As text")
                        onClicked: root.dataAsText = !root.dataAsText
                    }
                }
                // One row per field: name and type, and below what it means.
                Repeater {
                    model: root.dataAsText ? [] : root.dataRows
                    ColumnLayout {
                        id: fieldRow
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        spacing: 2
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            DataCell {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 3
                                text: fieldRow.modelData.name
                                hint: qsTr("Field")
                                font.bold: true
                                onEditingFinished: root.setDataCell(fieldRow.index, "name", text)
                            }
                            DataCell {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 2
                                text: fieldRow.modelData.type
                                hint: qsTr("Type")
                                font.family: "monospace"
                                onEditingFinished: root.setDataCell(fieldRow.index, "type", text)
                            }
                            BarButton { implicitWidth: 26; text: "✕"; tip: qsTr("Remove this field"); onClicked: root.removeDataRow(fieldRow.index) }
                        }
                        DataCell {
                            Layout.fillWidth: true
                            Layout.rightMargin: 30
                            text: fieldRow.modelData.description
                            hint: qsTr("What it means")
                            onEditingFinished: root.setDataCell(fieldRow.index, "description", text)
                        }
                    }
                }
                BarButton {
                    visible: !root.dataAsText
                    text: qsTr("+ Add a field")
                    onClicked: root.addDataRow()
                }
                TextArea {
                    id: dataField
                    visible: root.dataAsText
                    Layout.fillWidth: true
                    Layout.minimumHeight: 72
                    Material.roundedScale: theme.radius
                    wrapMode: TextEdit.Wrap
                    font.family: "monospace"
                    font.pixelSize: 12
                    onEditingFinished: if (root.boundId !== "") doc.setProp(root.boundId, "data", text)
                }
                Text {
                    visible: root.dataAsText
                    Layout.fillWidth: true
                    text: qsTr("The data used or produced here, one field per line, for example: orderId: string - the shop's order number")
                    color: ui.faint
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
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
