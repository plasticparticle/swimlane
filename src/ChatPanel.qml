import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Talk to Claude or Copilot about the open diagram, and let it edit.
Item {
    id: root

    function focusInput() { input.forceActiveFocus() }
    function submit() {
        if (input.text.trim() === "" || assistant.busy) return
        assistant.send(input.text)
        input.text = ""
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            ComboBox {
                id: providerBox
                Layout.fillWidth: true
                Material.roundedScale: theme.radius
                model: assistant.providers
                textRole: "name"
                valueRole: "id"
                font.pixelSize: 13
                currentIndex: { model; return Math.max(0, indexOfValue(assistant.provider)) }
                onActivated: assistant.provider = currentValue
            }
            BarButton {
                text: qsTr("Clear")
                tip: qsTr("Start a new conversation")
                enabled: assistant.messages.length > 0
                onClicked: assistant.clear()
            }
        }

        Text {
            Layout.fillWidth: true
            visible: !assistant.available
            text: assistant.provider === "copilot"
                  ? qsTr("The GitHub Copilot CLI was not found. Install it and sign in with \"copilot login\".")
                  : qsTr("Claude Code was not found. Install it and sign in by running \"claude\" once in a terminal.")
            color: ui.errorText
            font.pixelSize: 12
            wrapMode: Text.Wrap
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 10
            model: assistant.messages
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            onCountChanged: Qt.callLater(positionViewAtEnd)

            // A ListView pins delegates to the left edge, so each one is a
            // full-width row that places its bubble itself.
            delegate: Item {
                id: row
                required property var modelData
                readonly property bool mine: modelData.role === "user"
                readonly property bool failed: modelData.role === "error"
                width: list.width
                height: bubble.height

                Rectangle {
                    id: bubble
                    x: row.mine ? row.width - width - 8 : 0
                    width: Math.min(row.width - 28, Math.max(60, body.implicitWidth + 24))
                    height: content.height + 18
                    radius: Math.min(8, theme.radius + 4)
                    color: row.mine ? Qt.alpha(theme.accent, 0.16) : row.failed ? ui.errorBack : ui.bubble
                    border.color: row.mine ? Qt.alpha(theme.accent, 0.35) : row.failed ? ui.errorBorder : ui.border

                    Column {
                        id: content
                        x: 12
                        y: 9
                        width: bubble.width - 24
                        spacing: 6
                        // How the answer came about, folded away until asked for.
                        Text {
                            id: trail
                            property bool open: false
                            readonly property var steps: row.modelData.steps || []
                            visible: steps.length > 0
                            width: parent.width
                            text: (open ? "▾  " : "▸  ") + (open ? qsTr("Hide the steps") : qsTr("Show how it got there (%n step(s))", "", steps.length))
                            color: trailArea.containsMouse ? ui.text : ui.muted
                            font.pixelSize: 11
                            MouseArea {
                                id: trailArea
                                anchors.fill: parent
                                anchors.margins: -4
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: trail.open = !trail.open
                            }
                        }
                        Column {
                            visible: trail.open
                            width: parent.width
                            spacing: 4
                            Repeater {
                                model: trail.open ? trail.steps : []
                                Row {
                                    required property string modelData
                                    required property int index
                                    width: parent.width
                                    spacing: 6
                                    Text { width: 14; text: (index + 1).toLocaleString(Qt.locale(), 'f', 0); color: ui.faint; font.pixelSize: 11; horizontalAlignment: Text.AlignRight }
                                    Text { width: parent.width - 20; text: modelData; color: ui.muted; font.pixelSize: 11; wrapMode: Text.Wrap }
                                }
                            }
                            Rectangle { width: parent.width; height: 1; color: ui.border }
                        }
                        TextEdit {
                            id: body
                            width: parent.width
                            text: row.modelData.text
                            textFormat: row.mine || row.failed ? TextEdit.PlainText : TextEdit.MarkdownText
                            readOnly: true
                            selectByMouse: true
                            wrapMode: TextEdit.Wrap
                            color: row.failed ? ui.errorText : ui.text
                            selectionColor: Qt.alpha(theme.accent, 0.4)
                            font.pixelSize: 13
                        }
                        Text {
                            visible: row.modelData.note !== ""
                            width: parent.width
                            text: row.modelData.note
                            color: ui.accentText
                            font.pixelSize: 11
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }

            Column {
                anchors.centerIn: parent
                width: parent.width - 16
                spacing: 8
                visible: assistant.messages.length === 0
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Ask about this diagram, or say what should change.")
                    color: ui.muted
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                    bottomPadding: 6
                }
                Repeater {
                    model: [
                        qsTr("Explain this process in plain words."),
                        qsTr("Review it: gaps, dead ends, unclear steps."),
                        qsTr("Where could this process be simpler?")
                    ]
                    Rectangle {
                        required property string modelData
                        width: parent.width
                        height: hint.implicitHeight + 16
                        radius: Math.min(6, theme.radius + 2)
                        color: hintArea.containsMouse ? ui.hover : ui.cell
                        border.color: ui.border
                        Text {
                            id: hint
                            anchors.verticalCenter: parent.verticalCenter
                            x: 12
                            width: parent.width - 24
                            text: modelData
                            color: ui.soft
                            font.pixelSize: 13
                            wrapMode: Text.Wrap
                        }
                        MouseArea {
                            id: hintArea
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: assistant.available && !assistant.busy
                            onClicked: assistant.send(modelData)
                        }
                    }
                }
            }
        }

        // While it works: each step as it happens, and the answer as it
        // is being written, so the wait can be read instead of sat through.
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(240, live.contentHeight + 16)
            visible: assistant.busy && (assistant.steps.length > 0 || assistant.draft !== "")
            radius: Math.min(8, theme.radius + 4)
            color: ui.cell
            border.color: ui.border
            clip: true
            Flickable {
                id: live
                anchors.fill: parent
                anchors.margins: 8
                contentHeight: liveColumn.height
                clip: true
                onContentHeightChanged: contentY = Math.max(0, contentHeight - height)
                Column {
                    id: liveColumn
                    width: live.width
                    spacing: 4
                    Repeater {
                        model: assistant.steps
                        Row {
                            required property string modelData
                            width: liveColumn.width
                            spacing: 6
                            Text { text: "·"; color: ui.accentText; font.pixelSize: 11 }
                            Text { width: parent.width - 14; text: modelData; color: ui.muted; font.pixelSize: 11; wrapMode: Text.Wrap }
                        }
                    }
                    Text {
                        visible: assistant.draft !== ""
                        width: liveColumn.width
                        text: assistant.draft
                        textFormat: Text.PlainText
                        color: ui.soft
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: assistant.busy
            spacing: 8
            BusyIndicator { running: assistant.busy; implicitWidth: 22; implicitHeight: 22 }
            Text {
                Layout.fillWidth: true
                text: (assistant.draft !== "" ? qsTr("Writing…") : assistant.steps.length > 0 ? qsTr("Working…") : qsTr("Thinking…"))
                      + "  " + qsTr("%n second(s)", "", waited.seconds)
                color: ui.muted
                font.pixelSize: 12
            }
            BarButton { text: qsTr("Stop"); onClicked: assistant.stop() }
            Timer {
                id: waited
                property int seconds: 0
                interval: 1000
                repeat: true
                running: assistant.busy
                onRunningChanged: if (running) seconds = 0
                onTriggered: ++seconds
            }
        }

        TextArea {
            id: input
            Layout.fillWidth: true
            Layout.maximumHeight: 160
            Material.roundedScale: theme.radius
            placeholderText: qsTr("Message")
            wrapMode: TextEdit.Wrap
            font.pixelSize: 13
            Keys.onPressed: (event) => {
                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !(event.modifiers & Qt.ShiftModifier)) {
                    root.submit()
                    event.accepted = true
                }
            }
        }
        Text {
            Layout.fillWidth: true
            text: project.open
                  ? qsTr("Enter sends, Shift+Enter starts a new line. The diagram and the project's notes and other diagrams go to the chosen service, which can also read the other files in the project folder.")
                  : qsTr("Enter sends, Shift+Enter starts a new line. The diagram's names and structure go to the chosen service.")
            color: ui.faint
            font.pixelSize: 11
            wrapMode: Text.Wrap
        }
    }
}
