import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The decision table of a DMN decision: inputs on the left, outputs on the
// right, one rule per row. Every change goes to the document at once and
// can be undone there.
Popup {
    id: root
    property string decisionId: ""
    readonly property var sel: doc.selected
    readonly property var table: sel.id === decisionId && sel.table ? sel.table : ({ hitPolicy: "UNIQUE", inputs: [], outputs: [], rules: [] })
    readonly property int cellWidth: 170
    // Trying the table out: one value per input, and the rules that apply.
    property var tryValues: []
    property bool trying: false
    readonly property var verdict: trying ? doc.tryTable(table, tryValues) : ({ matches: [], outputs: [], unclear: [], conflict: false })

    function openFor(id) {
        decisionId = id
        if (!doc.selected.table)
            doc.setTable(id, { hitPolicy: "UNIQUE", inputs: [{ label: qsTr("Input"), expression: "", typeRef: "" }],
                               outputs: [{ label: qsTr("Output"), name: "", typeRef: "" }], rules: [["", ""]] })
        open()
    }
    function copy() { return JSON.parse(JSON.stringify(table)) }
    function commit(t) { doc.setTable(decisionId, t) }
    function setCell(row, column, text) {
        const t = copy()
        if ((t.rules[row][column] || "") === text) return
        t.rules[row][column] = text
        commit(t)
    }
    function setHeader(output, index, text) {
        const t = copy()
        const list = output ? t.outputs : t.inputs
        if (list[index].label === text) return
        list[index].label = text
        commit(t)
    }
    function addColumn(output) {
        const t = copy()
        const at = output ? t.inputs.length + t.outputs.length : t.inputs.length
        if (output) t.outputs.push({ label: qsTr("Output"), name: "", typeRef: "" })
        else t.inputs.push({ label: qsTr("Input"), expression: "", typeRef: "" })
        for (const rule of t.rules) rule.splice(at, 0, "")
        commit(t)
    }
    function removeColumn(output, index) {
        const t = copy()
        if ((output ? t.outputs : t.inputs).length <= 1) return
        const at = output ? t.inputs.length + index : index
        if (output) t.outputs.splice(index, 1)
        else t.inputs.splice(index, 1)
        for (const rule of t.rules) rule.splice(at, 1)
        commit(t)
    }
    function addRule() {
        const t = copy()
        t.rules.push(Array(t.inputs.length + t.outputs.length).fill(""))
        if (t.ruleMeta) t.ruleMeta.push({})
        commit(t)
    }
    function removeRule(row) {
        const t = copy()
        t.rules.splice(row, 1)
        if (t.ruleMeta) t.ruleMeta.splice(row, 1)
        commit(t)
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width - 80, Math.max(760, 110 + cellWidth * (table.inputs.length + table.outputs.length) + 40))
    height: Math.min(parent.height - 80, 230 + 38 * Math.max(3, table.rules.length + 1))
    modal: true
    focus: true
    padding: 18
    Material.roundedScale: theme.radius
    onClosed: { decisionId = ""; trying = false; tryValues = [] }
    background: Rectangle {
        color: ui.panel
        radius: Math.min(8, theme.radius + 2)
        border.color: ui.pressed
    }

    component Cell: TextField {
        width: root.cellWidth - 4
        height: 32
        Material.roundedScale: theme.radius
        Material.containerStyle: Material.Filled
        topPadding: 4; bottomPadding: 4
        leftPadding: 8; rightPadding: 6
        font.pixelSize: 13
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

    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Text {
                Layout.fillWidth: true
                text: root.sel.name || qsTr("Decision table")
                color: ui.text
                font.pixelSize: 16
                font.bold: true
                elide: Text.ElideRight
            }
            Text { text: qsTr("Hit policy"); color: ui.muted; font.pixelSize: 12 }
            ComboBox {
                Material.roundedScale: theme.radius
                implicitWidth: 170
                font.pixelSize: 13
                model: ["UNIQUE", "FIRST", "PRIORITY", "ANY", "COLLECT", "RULE ORDER", "OUTPUT ORDER"]
                currentIndex: Math.max(0, model.indexOf(root.table.hitPolicy))
                onActivated: { const t = root.copy(); t.hitPolicy = currentText; root.commit(t) }
            }
            BarButton { text: "✕"; tip: qsTr("Close (Esc)"); onClicked: root.close() }
        }
        Flickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: grid.width
            contentHeight: grid.height
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }
            Column {
                id: grid
                spacing: 4
                Row {
                    spacing: 4
                    Item { width: 30; height: 32 }
                    Repeater {
                        model: root.table.inputs
                        Rectangle {
                            required property var modelData
                            required property int index
                            width: root.cellWidth - 4; height: 32
                            radius: Math.min(4, theme.radius)
                            color: Qt.alpha("#3D8BE8", 0.22)
                            TextInput {
                                anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: 22
                                verticalAlignment: TextInput.AlignVCenter
                                text: modelData.label; color: ui.text; font.pixelSize: 13; font.bold: true; clip: true
                                selectByMouse: true
                                onEditingFinished: root.setHeader(false, index, text)
                            }
                            Text {
                                anchors.right: parent.right; anchors.rightMargin: 7; anchors.verticalCenter: parent.verticalCenter
                                visible: root.table.inputs.length > 1
                                text: "✕"; color: ui.muted; font.pixelSize: 10
                                MouseArea { anchors.fill: parent; anchors.margins: -5; onClicked: root.removeColumn(false, index) }
                            }
                        }
                    }
                    Repeater {
                        model: root.table.outputs
                        Rectangle {
                            required property var modelData
                            required property int index
                            width: root.cellWidth - 4; height: 32
                            radius: Math.min(4, theme.radius)
                            color: Qt.alpha("#3FA65A", 0.24)
                            TextInput {
                                anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: 22
                                verticalAlignment: TextInput.AlignVCenter
                                text: modelData.label; color: ui.text; font.pixelSize: 13; font.bold: true; clip: true
                                selectByMouse: true
                                onEditingFinished: root.setHeader(true, index, text)
                            }
                            Text {
                                anchors.right: parent.right; anchors.rightMargin: 7; anchors.verticalCenter: parent.verticalCenter
                                visible: root.table.outputs.length > 1
                                text: "✕"; color: ui.muted; font.pixelSize: 10
                                MouseArea { anchors.fill: parent; anchors.margins: -5; onClicked: root.removeColumn(true, index) }
                            }
                        }
                    }
                }
                Repeater {
                    model: root.table.rules
                    Row {
                        id: ruleRow
                        required property var modelData
                        required property int index
                        readonly property bool hit: root.verdict.matches.indexOf(index) >= 0
                        readonly property bool unclear: root.verdict.unclear.indexOf(index) >= 0
                        spacing: 4
                        opacity: root.trying && !hit && !unclear ? 0.4 : 1
                        Text { width: 30; height: 32; text: ruleRow.hit ? "✓" : ruleRow.unclear ? "?" : ruleRow.index + 1; color: ui.muted; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                        Repeater {
                            model: root.table.inputs.length + root.table.outputs.length
                            Cell {
                                required property int index
                                text: ruleRow.modelData[index] || ""
                                font.family: "monospace"
                                onEditingFinished: root.setCell(ruleRow.index, index, text)
                            }
                        }
                        BarButton { implicitWidth: 26; text: "✕"; tip: qsTr("Remove this rule"); onClicked: root.removeRule(ruleRow.index) }
                    }
                }
            }
        }
        // The values to try, under their input columns.
        Row {
            visible: root.trying
            spacing: 4
            Text { width: 30; height: 32; text: "▶"; color: ui.accentText; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
            Repeater {
                model: root.trying ? root.table.inputs.length : 0
                Cell {
                    required property int index
                    font.family: "monospace"
                    hint: root.table.inputs[index] ? root.table.inputs[index].label : ""
                    onTextEdited: { const v = root.tryValues.slice(); while (v.length <= index) v.push(""); v[index] = text; root.tryValues = v }
                }
            }
            Text {
                height: 32
                leftPadding: 8
                verticalAlignment: Text.AlignVCenter
                font.pixelSize: 13
                color: root.verdict.conflict ? "#ff6b6b" : ui.text
                text: root.verdict.conflict ? qsTr("%n rule(s) apply, but the hit policy allows only one", "", root.verdict.matches.length)
                    : root.verdict.matches.length === 0
                      ? (root.verdict.unclear.length > 0 ? qsTr("No rule applies for certain; %n could not be checked", "", root.verdict.unclear.length) : qsTr("No rule applies"))
                    : "→  " + root.verdict.outputs.map(o => o.join(", ")).join("   ·   ")
            }
        }
        RowLayout {
            Layout.fillWidth: true
            BarButton { text: qsTr("Try it"); active: root.trying; tip: qsTr("Enter values and see which rules apply"); onClicked: { root.trying = !root.trying; root.tryValues = [] } }
            BarButton { text: qsTr("+ Rule"); onClicked: root.addRule() }
            BarButton { text: qsTr("+ Input"); onClicked: root.addColumn(false) }
            BarButton { text: qsTr("+ Output"); onClicked: root.addColumn(true) }
            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight
                text: qsTr("Blue columns are inputs, green ones outputs. An empty input cell means: any value.")
                color: ui.faint
                font.pixelSize: 11
            }
        }
    }
}
