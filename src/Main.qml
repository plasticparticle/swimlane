import QtQuick
import QtQml.Models
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Swimlane

ApplicationWindow {
    id: win
    width: 1440
    height: 900
    minimumWidth: 860
    minimumHeight: 560
    visible: true
    title: (doc.dirty ? "* " : "") + doc.title + (project.open ? " · " + project.name : "") + " – Swimlane"
    color: ui.window

    Material.theme: ui.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.roundedScale: theme.radius

    property bool helpVisible: false
    property bool searchVisible: false
    property bool mapVisible: true
    property int searchIndex: -1
    property bool paletteVisible: true
    property int leftTab: 1
    property string pendingPath: ""
    property bool sideVisible: true
    property int sideTab: 0
    property bool exportDark: false
    property string pendingAction: ""
    property bool closing: false
    property string editingId: ""
    property int scatter: 0
    property string dragType: ""

    // Opening and creating never throw work away: they add a tab. Only
    // closing a tab or the window can, so those two ask first.
    function guard(action) {
        if (action === "closeTab" && doc.dirty) {
            pendingAction = action
            discardDialog.open()
        } else {
            run(action)
        }
    }
    function run(action) {
        if (action === "quit") {
            const unsaved = doc.firstDirtyTab()
            if (unsaved >= 0) {
                doc.switchTab(unsaved)
                pendingAction = "quit"
                discardDialog.open()
            } else {
                closing = true
                Qt.quit()
            }
        }
        else if (action === "closeTab") doc.closeTab(doc.currentTab)
        else if (action === "open") files.pickOpen(qsTr("Open diagram"))
        else if (action === "new") doc.newTab()
        else if (action === "openFile") doc.openInTab(pendingPath)
    }
    // A link leads to a diagram, which opens beside this one, or to any
    // other file, which opens in the app the desktop uses for it.
    function followLink(link) {
        if (link === "") return
        if (/^[a-z][a-z0-9+.-]*:\/\//i.test(link)) { Qt.openUrlExternally(link); return }
        const path = link.startsWith("/") ? link : project.open ? project.absolute(link) : doc.folder() + "/" + link
        if (project.kindOf(path) === "diagram") doc.openInTab(path)
        else if (!Qt.openUrlExternally("file://" + path)) doc.say(qsTr("Could not open %1.").arg(link))
    }
    function closeTab(index) {
        if (index !== doc.currentTab) doc.switchTab(index)
        guard("closeTab")
    }
    // The save dialog asks for the name and the place; the result becomes
    // the project's folder.
    function newProject() { files.pickSave(qsTr("New project: name and place"), qsTr("New project"), project.defaultParent(), "project") }
    function showLeft(tab) {
        if (paletteVisible && leftTab === tab) paletteVisible = false
        else { paletteVisible = true; leftTab = tab }
    }
    function openDropped(urls) {
        // A folder is a project, a diagram opens, and anything else joins
        // the open project.
        if (urls.length === 0) return
        if (project.isFolder(urls[0])) { project.openUrl(urls[0]); paletteVisible = true; leftTab = 0 }
        else if (/\.(bpmn2?|swim|xml|dmn|cmmn)$/i.test(urls[0].toString()) || !project.open) doc.openUrl(urls[0])
        else project.addUrls(urls)
    }
    // A diagram that has no file yet is saved into the project.
    function saveFolder() { return doc.filePath === "" && project.open ? project.path : doc.folder() }
    function saveAs() {
        files.pickSave(qsTr("Save diagram"), doc.suggestedName(doc.saveSuffix()), saveFolder(), "save")
    }
    function save() {
        // BPMN files cannot hold EPC or flowchart shapes, so those diagrams
        // ask for a .swim file instead of failing.
        if (!doc.canSaveInPlace()) saveAs()
        else doc.save()
    }
    function exportAs(suffix) {
        files.pickSave(qsTr("Export diagram"), doc.suggestedName(suffix), saveFolder(), "export")
    }
    function insert(type) {
        const p = canvas.insertPoint()
        const id = doc.addNode(type, p.x, p.y)
        if (id !== "") canvas.forceActiveFocus()
    }
    function insertFromPalette(type) {
        // The pointer is over the palette, so the shape goes to the middle
        // of the view; a small step keeps several from stacking up.
        const p = canvas.insertPoint()
        const step = (scatter++ % 6) * 20
        doc.addNode(type, p.x + step, p.y + step)
    }
    function startEdit(id) {
        const r = canvas.itemRect(id)
        if (r.width <= 0) return
        editingId = id
        const container = doc.selected.container === true
        const w = Math.max(150, Math.min(r.width, 280)), h = Math.max(48, Math.min(r.height, 130))
        editor.width = w
        editor.height = h
        editor.x = Math.max(4, Math.min(canvasArea.width - w - 4, container ? r.x + 36 : r.x + r.width / 2 - w / 2))
        editor.y = Math.max(4, Math.min(canvasArea.height - h - 4, r.y + r.height / 2 - h / 2))
        editorText.text = doc.nameOf(id)
        editor.visible = true
        editorText.forceActiveFocus()
        editorText.selectAll()
    }
    function finishEdit(commit) {
        if (editingId === "") return
        const id = editingId
        editingId = ""
        editor.visible = false
        if (commit) doc.rename(id, editorText.text.trim())
        canvas.forceActiveFocus()
    }
    function openSearch() {
        if (doc.empty) return
        searchVisible = true
        searchField.forceActiveFocus()
        searchField.selectAll()
        canvas.search = searchField.text
    }
    function closeSearch() {
        searchVisible = false
        canvas.search = ""
        searchIndex = -1
        canvas.forceActiveFocus()
    }
    // Brings the next (or previous) hit into the middle of the view.
    function nextHit(step) {
        const hits = canvas.hits
        if (hits.length === 0) return
        searchIndex = ((searchIndex < 0 && step < 0 ? 0 : searchIndex) + step + hits.length) % hits.length
        canvas.reveal(hits[searchIndex])
    }
    function showChat() {
        sideVisible = true
        sideTab = 1
        chat.focusInput()
    }

    // Coming back from another app: a note may have been edited there.
    onActiveChanged: if (active && project.open) project.refresh()

    onClosing: (close) => {
        if (doc.anyDirty && !closing) {
            close.accepted = false
            guard("quit")
        }
    }

    Connections {
        target: files
        function onOpenPicked(path) { doc.openInTab(path) }
        function onSavePicked(path, purpose) {
            if (purpose === "export") doc.exportTo(path, win.exportDark)
            else if (purpose === "project") project.create(path)
            else if (doc.saveAs(path) && win.pendingAction !== "") { const a = win.pendingAction; win.pendingAction = ""; win.run(a) }
        }
        function onFolderPicked(path) { if (project.openFolder(path)) { win.paletteVisible = true; win.leftTab = 0 } }
        function onFilesPicked(paths) { project.addFiles(paths) }
        function onFailed(message) { doc.say(message) }
    }
    Connections {
        target: project
        function onChanged() { if (project.open) { win.paletteVisible = true; win.leftTab = 0 } }
    }
    Connections {
        target: doc
        function onMessageChanged() { toast.show(doc.message) }
    }

    Shortcut { sequence: "?"; context: Qt.ApplicationShortcut; onActivated: win.helpVisible = !win.helpVisible }
    Shortcut { sequence: "Q"; context: Qt.ApplicationShortcut; onActivated: win.guard("quit") }
    Shortcut { sequence: "Space"; context: Qt.ApplicationShortcut; onActivated: canvas.fit() }
    Shortcut { sequences: [StandardKey.Open]; context: Qt.ApplicationShortcut; onActivated: win.guard("open") }
    Shortcut { sequence: "Ctrl+Shift+O"; context: Qt.ApplicationShortcut; onActivated: files.pickFolder(qsTr("Open project folder")) }
    Shortcut { sequence: "Ctrl+Shift+N"; context: Qt.ApplicationShortcut; onActivated: win.newProject() }
    Shortcut { sequence: "F"; context: Qt.ApplicationShortcut; onActivated: win.showLeft(0) }
    Shortcut { sequences: [StandardKey.Save]; context: Qt.ApplicationShortcut; onActivated: win.save() }
    Shortcut { sequence: "Ctrl+Shift+S"; context: Qt.ApplicationShortcut; onActivated: win.saveAs() }
    Shortcut { sequences: [StandardKey.New]; context: Qt.ApplicationShortcut; onActivated: win.guard("new") }
    Shortcut { sequence: "Ctrl+E"; context: Qt.ApplicationShortcut; onActivated: win.exportAs("svg") }
    Shortcut { sequences: [StandardKey.Undo]; context: Qt.ApplicationShortcut; onActivated: doc.undo() }
    Shortcut { sequences: ["Ctrl+Shift+Z", "Ctrl+Y"]; context: Qt.ApplicationShortcut; onActivated: doc.redo() }
    Shortcut { sequence: "Ctrl+L"; context: Qt.ApplicationShortcut; onActivated: doc.autoLayout() }
    Shortcut { sequence: "Ctrl+R"; context: Qt.ApplicationShortcut; onActivated: doc.rerouteFlows() }
    Shortcut { sequence: "Ctrl+A"; context: Qt.ApplicationShortcut; onActivated: doc.selectAll() }
    Shortcut { sequence: "Ctrl+C"; context: Qt.ApplicationShortcut; enabled: canvas.activeFocus; onActivated: doc.copy() }
    Shortcut {
        sequence: "Ctrl+V"; context: Qt.ApplicationShortcut; enabled: canvas.activeFocus
        onActivated: { const p = canvas.insertPoint(); doc.paste(p.x, p.y) }
    }
    Shortcut { sequences: ["Delete", "Backspace"]; context: Qt.ApplicationShortcut; enabled: canvas.activeFocus; onActivated: doc.deleteSelection() }
    Shortcut { sequences: ["+", "="]; context: Qt.ApplicationShortcut; onActivated: canvas.zoomBy(1.25) }
    Shortcut { sequence: "-"; context: Qt.ApplicationShortcut; onActivated: canvas.zoomBy(0.8) }
    Shortcut { sequence: "1"; context: Qt.ApplicationShortcut; onActivated: canvas.resetZoom() }
    Shortcut { sequence: "F2"; context: Qt.ApplicationShortcut; onActivated: if (doc.selection.length === 1) win.startEdit(doc.selection[0]) }
    Shortcut { sequence: "C"; context: Qt.ApplicationShortcut; onActivated: canvas.startConnect() }
    Shortcut { sequence: "T"; context: Qt.ApplicationShortcut; onActivated: win.insert("bpmn:task") }
    Shortcut { sequence: "G"; context: Qt.ApplicationShortcut; onActivated: win.insert("bpmn:exclusiveGateway") }
    Shortcut { sequence: "E"; context: Qt.ApplicationShortcut; onActivated: win.insert("bpmn:endEvent") }
    Shortcut { sequence: "L"; context: Qt.ApplicationShortcut; onActivated: ui.light = !ui.light }
    Shortcut { sequence: "P"; context: Qt.ApplicationShortcut; onActivated: win.showLeft(1) }
    Shortcut {
        sequence: "I"; context: Qt.ApplicationShortcut
        onActivated: { if (win.sideVisible && win.sideTab === 0) win.sideVisible = false; else { win.sideVisible = true; win.sideTab = 0 } }
    }
    Shortcut { sequence: "Ctrl+K"; context: Qt.ApplicationShortcut; onActivated: win.showChat() }
    Shortcut { sequence: "M"; context: Qt.ApplicationShortcut; onActivated: win.mapVisible = !win.mapVisible }
    Shortcut { sequence: "Ctrl+W"; context: Qt.ApplicationShortcut; onActivated: win.guard("closeTab") }
    Shortcut { sequences: ["Ctrl+Tab", "Ctrl+PgDown"]; context: Qt.ApplicationShortcut; onActivated: doc.switchTab((doc.currentTab + 1) % doc.tabs.length) }
    Shortcut { sequences: ["Ctrl+Shift+Tab", "Ctrl+PgUp"]; context: Qt.ApplicationShortcut; onActivated: doc.switchTab((doc.currentTab + doc.tabs.length - 1) % doc.tabs.length) }
    Shortcut { sequences: [StandardKey.Find, "/"]; context: Qt.ApplicationShortcut; onActivated: win.openSearch() }
    Shortcut {
        sequence: "Escape"; context: Qt.ApplicationShortcut
        onActivated: {
            if (win.helpVisible) win.helpVisible = false
            else if (win.editingId !== "") win.finishEdit(false)
            else if (win.searchVisible) win.closeSearch()
            else { canvas.cancel(); canvas.forceActiveFocus() }
        }
    }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            Rectangle {
                Layout.fillWidth: true
                height: 46
                color: ui.panel
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 10
                    spacing: 2
                    Rectangle { width: 10; height: 10; radius: 5; color: theme.accent }
                    Text {
                        // The window title carries the name too, so a narrow
                        // window gives the room to the buttons.
                        visible: win.width >= 1200
                        Layout.leftMargin: 8
                        Layout.maximumWidth: 380
                        // With a single diagram there is no tab to carry
                        // the mark for unsaved changes.
                        text: (doc.dirty ? "* " : "") + doc.title
                        color: ui.text
                        font.pixelSize: 14
                        font.bold: true
                        elide: Text.ElideRight
                    }
                    Text {
                        Layout.leftMargin: 6
                        Layout.rightMargin: 10
                        text: doc.dirty ? qsTr("unsaved") : ""
                        color: ui.muted
                        font.pixelSize: 12
                    }
                    BarButton { text: qsTr("Open"); tip: "Ctrl+O"; onClicked: win.guard("open") }
                    BarButton { text: qsTr("Save"); tip: "Ctrl+S"; enabled: !doc.empty; onClicked: win.save() }
                    BarButton {
                        text: qsTr("Export")
                        tip: "Ctrl+E"
                        enabled: !doc.empty
                        onClicked: exportMenu.popup(this, 0, height)
                        Menu {
                            id: exportMenu
                            Material.roundedScale: theme.radius
                            MenuItem { text: qsTr("SVG, for the web and documents"); onTriggered: win.exportAs("svg") }
                            MenuItem { text: qsTr("PDF, for printing"); onTriggered: win.exportAs("pdf") }
                            MenuItem { text: qsTr("PNG image"); onTriggered: win.exportAs("png") }
                            MenuSeparator {}
                            MenuItem { text: qsTr("Documentation as a web page"); onTriggered: win.exportAs("html") }
                            MenuItem { text: qsTr("Documentation as Markdown"); onTriggered: win.exportAs("md") }
                            MenuSeparator {}
                            MenuItem { text: qsTr("Dark background"); checkable: true; checked: win.exportDark; onToggled: win.exportDark = checked }
                        }
                    }
                    Rectangle { width: 1; height: 20; color: ui.border; Layout.leftMargin: 6; Layout.rightMargin: 6 }
                    BarButton { visible: win.width >= 980; text: qsTr("Undo"); tip: "Ctrl+Z"; enabled: doc.canUndo; onClicked: doc.undo() }
                    BarButton { visible: win.width >= 980; text: qsTr("Redo"); tip: "Ctrl+Shift+Z"; enabled: doc.canRedo; onClicked: doc.redo() }
                    BarButton {
                        text: qsTr("Versions")
                        tip: qsTr("Earlier saved states of this file")
                        enabled: doc.filePath !== ""
                        onClicked: versionMenu.popup(this, 0, height)
                        Menu {
                            id: versionMenu
                            Material.roundedScale: theme.radius
                            MenuItem {
                                enabled: false
                                text: doc.versions.length === 0 ? qsTr("None yet. Every save keeps one.") : qsTr("Bring back a saved state")
                            }
                            Instantiator {
                                model: doc.versions.slice(0, 20)
                                delegate: MenuItem {
                                    required property var modelData
                                    text: modelData.when
                                    onTriggered: doc.restoreVersion(modelData.id)
                                }
                                onObjectAdded: (index, object) => versionMenu.insertItem(index + 1, object)
                                onObjectRemoved: (index, object) => versionMenu.removeItem(object)
                            }
                        }
                    }
                    Rectangle { width: 1; height: 20; color: ui.border; Layout.leftMargin: 6; Layout.rightMargin: 6 }
                    BarButton { text: qsTr("Auto layout"); tip: qsTr("Tidy up: arrange all shapes and flows automatically (Ctrl+L)"); enabled: !doc.empty; onClicked: doc.autoLayout() }
                    BarButton { visible: win.width >= 1120; text: qsTr("Search"); tip: qsTr("Find elements by name, notes, data, label, or colour (Ctrl+F)"); enabled: !doc.empty; active: win.searchVisible; onClicked: win.searchVisible ? win.closeSearch() : win.openSearch() }
                    Item { Layout.fillWidth: true }
                    BarButton { visible: win.width >= 1100; text: "−"; tip: qsTr("Zoom out"); onClicked: canvas.zoomBy(0.8) }
                    BarButton {
                        implicitWidth: 58
                        text: Math.round(canvas.zoom * 100).toLocaleString(Qt.locale(), 'f', 0) + " %"
                        tip: qsTr("Fit into view (Space)")
                        onClicked: canvas.fit()
                    }
                    BarButton { visible: win.width >= 1100; text: "+"; tip: qsTr("Zoom in"); onClicked: canvas.zoomBy(1.25) }
                    Rectangle { width: 1; height: 20; color: ui.border; Layout.leftMargin: 6; Layout.rightMargin: 6 }
                    BarButton { visible: win.width >= 980; text: ui.light ? qsTr("Dark") : qsTr("Light"); tip: qsTr("Switch between light and dark mode (L)"); onClicked: ui.light = !ui.light }
                    BarButton { text: qsTr("Project"); tip: qsTr("Project files (F), shapes (P)"); active: win.paletteVisible && win.leftTab === 0; onClicked: win.showLeft(0) }
                    BarButton {
                        text: qsTr("Assistant"); tip: qsTr("Assistant (Ctrl+K), properties (I)"); active: win.sideVisible && win.sideTab === 1
                        onClicked: { if (active) win.sideVisible = false; else win.showChat() }
                    }
                    BarButton { text: "?"; tip: qsTr("Shortcuts"); onClicked: win.helpVisible = true }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: ui.border }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                Rectangle {
                    visible: win.paletteVisible
                    Layout.preferredWidth: win.leftTab === 0 ? 256 : 184
                    Layout.fillHeight: true
                    color: ui.panel
                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.margins: 8
                            spacing: 4
                            BarButton { Layout.fillWidth: true; text: qsTr("Project"); active: win.leftTab === 0; onClicked: win.leftTab = 0 }
                            BarButton { Layout.fillWidth: true; text: qsTr("Shapes"); active: win.leftTab === 1; onClicked: win.leftTab = 1 }
                        }
                        Rectangle { Layout.fillWidth: true; height: 1; color: ui.border }
                        StackLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            currentIndex: win.leftTab
                            ProjectPanel {
                                onOpenDiagram: (path) => { win.pendingPath = path; win.guard("openFile") }
                                onPickProject: files.pickFolder(qsTr("Open project folder"))
                                onNewProject: win.newProject()
                                onPickFiles: files.pickFiles(qsTr("Add files to the project"))
                                onNewDiagram: win.guard("new")
                            }
                            PalettePanel {
                                id: palette
                                onPicked: (type) => win.insertFromPalette(type)
                                onDragMoved: (type, x, y) => { win.dragType = type; ghost.x = x - ghost.width / 2; ghost.y = y - ghost.height / 2 }
                                onDropped: (type, x, y) => {
                                    win.dragType = ""
                                    if (type === "") return
                                    const p = canvasArea.mapFromItem(null, x, y)
                                    if (p.x < 0 || p.y < 0 || p.x > canvasArea.width || p.y > canvasArea.height) return
                                    const s = canvas.toScene(p.x, p.y)
                                    doc.addNode(type, s.x, s.y)
                                    canvas.forceActiveFocus()
                                }
                            }
                        }
                    }
                }
                Rectangle { visible: win.paletteVisible; width: 1; Layout.fillHeight: true; color: ui.border }

                Item {
                    id: canvasArea
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true

                    DiagramCanvas {
                        id: canvas
                        anchors.fill: parent
                        document: doc
                        dark: !ui.light
                        accent: theme.accent
                        focus: true
                        onEditRequested: (id) => win.startEdit(id)
                        onLinkRequested: (link) => win.followLink(link)
                        onViewChanged: win.finishEdit(true)
                    }
                    PinchHandler {
                        target: null
                        onScaleChanged: (delta) => canvas.zoomAt(delta, centroid.position.x, centroid.position.y)
                    }
                    DropArea {
                        anchors.fill: parent
                        keys: ["text/uri-list"]
                        onDropped: (drop) => win.openDropped(drop.urls)
                    }

                    // Shown until there is something to look at: the ways to
                    // begin, with starting a project first.
                    Column {
                        id: start
                        anchors.centerIn: parent
                        visible: doc.empty
                        width: Math.min(canvasArea.width - 60, 560)
                        spacing: 14

                        component StartButton: Rectangle {
                            id: sb
                            property string text: ""
                            property string hint: ""
                            property bool primary: false
                            signal clicked()
                            width: Math.max(172, sbText.implicitWidth + 36)
                            height: 54
                            radius: Math.min(6, theme.radius + 2)
                            color: primary ? (sbArea.pressed ? Qt.darker(theme.accent, 1.15) : theme.accent)
                                           : sbArea.pressed ? ui.pressed : sbArea.containsMouse ? ui.hover : ui.cell
                            border.color: primary ? theme.accent : ui.border
                            Column {
                                anchors.centerIn: parent
                                spacing: 2
                                Text {
                                    id: sbText
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: sb.text
                                    color: sb.primary ? theme.accentForeground : ui.text
                                    font.pixelSize: 14
                                    font.bold: true
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: sb.hint
                                    color: sb.primary ? theme.accentForeground : ui.muted
                                    opacity: sb.primary ? 0.7 : 1
                                    font.pixelSize: 11
                                }
                            }
                            MouseArea { id: sbArea; anchors.fill: parent; hoverEnabled: true; onClicked: sb.clicked() }
                        }

                        Text {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: project.open ? qsTr("Pick a diagram, or start drawing") : qsTr("Start a project, or open a diagram")
                            color: ui.text
                            font.pixelSize: 22
                            font.bold: true
                            wrapMode: Text.Wrap
                        }
                        Text {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: project.open
                                  ? qsTr("The project \"%1\" is open: its files are on the left. Pick shapes to draw a new diagram, or describe the process to the assistant and let it draw.").arg(project.name)
                                  : qsTr("A project is a folder for your diagrams, notes, and images, which the assistant can read. You can also drop a .bpmn file or a folder here, pick shapes on the left, or describe the process to the assistant and let it draw.")
                            color: ui.muted
                            font.pixelSize: 14
                            wrapMode: Text.Wrap
                        }
                        Grid {
                            anchors.horizontalCenter: parent.horizontalCenter
                            // Side by side where there is room, stacked otherwise.
                            columns: start.width >= 540 ? 3 : 1
                            spacing: 10
                            topPadding: 6
                            StartButton { text: qsTr("New project…"); hint: "Ctrl+Shift+N"; primary: !project.open; onClicked: win.newProject() }
                            StartButton { text: qsTr("Open project…"); hint: "Ctrl+Shift+O"; onClicked: files.pickFolder(qsTr("Open project folder")) }
                            StartButton { text: qsTr("Open diagram…"); hint: "Ctrl+O"; onClicked: win.guard("open") }
                        }
                        Column {
                            anchors.horizontalCenter: parent.horizontalCenter
                            visible: !project.open && project.recent.length > 0
                            spacing: 2
                            topPadding: 8
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: qsTr("Recent projects")
                                color: ui.muted
                                font.pixelSize: 11
                                font.capitalization: Font.AllUppercase
                                font.letterSpacing: 0.6
                                bottomPadding: 4
                            }
                            Repeater {
                                model: project.recent.slice(0, 4)
                                BarButton {
                                    required property var modelData
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: modelData.name + "  ·  " + modelData.folder
                                    onClicked: project.openFolder(modelData.path)
                                }
                            }
                        }
                        BarButton {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: qsTr("Ask the assistant")
                            tip: "Ctrl+K"
                            onClicked: win.showChat()
                        }
                    }

                    // Quick actions beside the selected element.
                    Rectangle {
                        id: pad
                        readonly property rect r: canvas.selectionRect
                        readonly property var sel: doc.selected
                        visible: r.width > 0 && sel.kind === "node" && win.editingId === "" && !canvas.connecting
                        width: padGrid.width + 8
                        height: padGrid.height + 8
                        // Below the element, where a lane usually has room; the
                        // flow continues to the right and must stay visible.
                        x: Math.max(4, Math.min(canvasArea.width - width - 4, r.x + r.width / 2 - width / 2))
                        y: r.y + r.height + 12 + height > canvasArea.height ? r.y - height - 12 : r.y + r.height + 12
                        radius: Math.min(6, theme.radius + 2)
                        color: ui.cell
                        border.color: ui.pressed
                        Grid {
                            id: padGrid
                            x: 4
                            y: 4
                            columns: 6
                            spacing: 2
                            component PadButton: Rectangle {
                                id: pb
                                property string shape: ""
                                property string glyph: ""
                                property string tip: ""
                                signal clicked()
                                width: 30
                                height: 30
                                radius: Math.min(4, theme.radius)
                                color: pbArea.pressed ? ui.pressed : pbArea.containsMouse ? ui.border : "transparent"
                                ShapeIcon { anchors.fill: parent; anchors.margins: 5; visible: pb.shape !== ""; type: pb.shape; accent: theme.accent; dark: !ui.light }
                                Text { anchors.centerIn: parent; visible: pb.glyph !== ""; text: pb.glyph; color: ui.text; font.pixelSize: 16 }
                                MouseArea { id: pbArea; anchors.fill: parent; hoverEnabled: true; onClicked: pb.clicked() }
                                ToolTip.visible: pbArea.containsMouse
                                ToolTip.delay: 400
                                ToolTip.text: pb.tip
                            }
                            PadButton {
                                visible: !pad.sel.container
                                shape: "bpmn:task"; tip: qsTr("Continue with a task")
                                onClicked: { const id = doc.appendNode(pad.sel.id, String(pad.sel.type).startsWith("epc:") ? "epc:function" : String(pad.sel.type).startsWith("flow:") ? "flow:process" : "bpmn:task"); if (id !== "") win.startEdit(id) }
                            }
                            PadButton {
                                visible: !pad.sel.container
                                shape: "bpmn:exclusiveGateway"; tip: qsTr("Continue with a decision")
                                onClicked: doc.appendNode(pad.sel.id, String(pad.sel.type).startsWith("epc:") ? "epc:xor" : String(pad.sel.type).startsWith("flow:") ? "flow:decision" : "bpmn:exclusiveGateway")
                            }
                            PadButton {
                                visible: !pad.sel.container
                                shape: "bpmn:endEvent"; tip: qsTr("End here")
                                onClicked: doc.appendNode(pad.sel.id, String(pad.sel.type).startsWith("flow:") ? "flow:terminator" : String(pad.sel.type).startsWith("epc:") ? "epc:event" : "bpmn:endEvent")
                            }
                            PadButton {
                                visible: !pad.sel.container
                                shape: "bpmn:textAnnotation"; tip: qsTr("Add a note")
                                onClicked: { const id = doc.appendNode(pad.sel.id, "bpmn:textAnnotation"); if (id !== "") win.startEdit(id) }
                            }
                            PadButton { glyph: "→"; tip: qsTr("Connect to another element (C)"); onClicked: canvas.startConnect() }
                            PadButton { glyph: "✕"; tip: qsTr("Delete (Del)"); onClicked: doc.deleteSelection() }
                        }
                    }

                    // The whole diagram small, while part of it is out of view.
                    Rectangle {
                        visible: win.mapVisible && canvas.cropped
                        z: 3
                        anchors.left: parent.left
                        anchors.bottom: parent.bottom
                        anchors.margins: 12
                        width: 220
                        height: 140
                        radius: Math.min(6, theme.radius + 2)
                        color: ui.field
                        border.color: ui.pressed
                        clip: true
                        MiniMap {
                            anchors.fill: parent
                            anchors.margins: 1
                            document: doc
                            view: canvas.visibleScene
                            dark: !ui.light
                            accent: theme.accent
                            onMoved: (x, y) => canvas.centerOn(x, y)
                        }
                    }

                    // The open diagrams, once there is more than one.
                    Rectangle {
                        id: tabStrip
                        visible: doc.tabs.length > 1
                        z: 4
                        width: parent.width
                        height: 34
                        color: ui.panel
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: ui.border }
                        ListView {
                            anchors.fill: parent
                            anchors.leftMargin: 6
                            orientation: ListView.Horizontal
                            spacing: 2
                            clip: true
                            model: doc.tabs
                            currentIndex: doc.currentTab
                            delegate: Rectangle {
                                id: tab
                                required property var modelData
                                required property int index
                                width: Math.min(220, tabTitle.implicitWidth + 54)
                                height: 28
                                y: 3
                                radius: Math.min(4, theme.radius)
                                color: modelData.current ? Qt.alpha(theme.accent, 0.18) : tabArea.containsMouse ? ui.hover : "transparent"
                                MouseArea {
                                    id: tabArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                                    onClicked: (mouse) => mouse.button === Qt.MiddleButton ? win.closeTab(tab.index) : doc.switchTab(tab.index)
                                }
                                Text {
                                    id: tabTitle
                                    x: 10
                                    width: parent.width - 40
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: (tab.modelData.dirty ? "* " : "") + tab.modelData.title
                                    color: tab.modelData.current ? ui.accentText : ui.soft
                                    font.pixelSize: 13
                                    elide: Text.ElideRight
                                }
                                Text {
                                    anchors.right: parent.right
                                    anchors.rightMargin: 9
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "✕"
                                    color: tabClose.containsMouse ? ui.text : ui.muted
                                    font.pixelSize: 10
                                    MouseArea { id: tabClose; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; onClicked: win.closeTab(tab.index) }
                                }
                            }
                        }
                    }

                    // Search: the hits stay bright, the rest of the diagram
                    // steps back. Enter walks through the hits.
                    Rectangle {
                        id: searchBar
                        visible: win.searchVisible
                        z: 6
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.margins: 12
                        anchors.topMargin: tabStrip.visible ? 46 : 12
                        width: Math.min(540, canvasArea.width - 24)
                        height: 44
                        radius: Math.min(6, theme.radius + 2)
                        color: ui.field
                        border.color: ui.pressed
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 6
                            spacing: 4
                            TextField {
                                id: searchField
                                objectName: "searchField"
                                Layout.fillWidth: true
                                Material.roundedScale: theme.radius
                                background: null
                                placeholderText: qsTr("Search the diagram")
                                font.pixelSize: 14
                                onTextChanged: { canvas.search = text; win.searchIndex = -1 }
                                onAccepted: win.nextHit(1)
                                Keys.onUpPressed: win.nextHit(-1)
                                Keys.onDownPressed: win.nextHit(1)
                            }
                            Text {
                                visible: searchField.text.trim() !== ""
                                text: canvas.hits.length === 0 ? qsTr("Nothing found")
                                    : win.searchIndex >= 0 ? qsTr("%1 of %2").arg(win.searchIndex + 1).arg(canvas.hits.length)
                                    : qsTr("%n hit(s)", "", canvas.hits.length)
                                color: canvas.hits.length === 0 ? ui.muted : ui.soft
                                font.pixelSize: 12
                            }
                            BarButton {
                                text: qsTr("Filter")
                                tip: qsTr("Show only what has a certain label or colour")
                                onClicked: filterMenu.popup(this, 0, height)
                                Menu {
                                    id: filterMenu
                                    Material.roundedScale: theme.radius
                                    function add(token) {
                                        const now = searchField.text.trim()
                                        if (now.split(" ").indexOf(token) < 0 && now.indexOf(token) < 0)
                                            searchField.text = now === "" ? token : now + " " + token
                                        searchField.forceActiveFocus()
                                    }
                                    function quoted(value) { return value.indexOf(" ") >= 0 ? '"' + value + '"' : value }
                                    MenuItem { enabled: false; text: doc.knownLabels.length > 0 ? qsTr("Labels") : qsTr("No labels in this diagram yet") }
                                    Instantiator {
                                        model: doc.knownLabels
                                        delegate: MenuItem {
                                            required property string modelData
                                            text: modelData
                                            onTriggered: filterMenu.add("label:" + filterMenu.quoted(modelData))
                                        }
                                        onObjectAdded: (index, object) => filterMenu.insertItem(1 + index, object)
                                        onObjectRemoved: (index, object) => filterMenu.removeItem(object)
                                    }
                                    MenuSeparator {}
                                    MenuItem { enabled: false; text: qsTr("Colours") }
                                    Instantiator {
                                        model: doc.colors
                                        delegate: MenuItem {
                                            id: colourItem
                                            required property var modelData
                                            text: modelData.name
                                            icon.color: "transparent"
                                            indicator: Rectangle {
                                                x: parent.width - 28; anchors.verticalCenter: parent.verticalCenter
                                                width: 14; height: 14; radius: 7; color: colourItem.modelData.color
                                            }
                                            onTriggered: filterMenu.add("color:" + filterMenu.quoted(modelData.name))
                                        }
                                        onObjectAdded: (index, object) => filterMenu.addItem(object)
                                        onObjectRemoved: (index, object) => filterMenu.removeItem(object)
                                    }
                                }
                            }
                            BarButton { implicitWidth: 26; text: "↑"; tip: qsTr("Previous hit"); enabled: canvas.hits.length > 0; onClicked: win.nextHit(-1) }
                            BarButton { implicitWidth: 26; text: "↓"; tip: qsTr("Next hit (Enter)"); enabled: canvas.hits.length > 0; onClicked: win.nextHit(1) }
                            BarButton { implicitWidth: 26; text: "✕"; tip: qsTr("Close the search (Esc)"); onClicked: win.closeSearch() }
                        }
                    }

                    // The same search in the project's other diagrams.
                    Rectangle {
                        id: elsewhere
                        readonly property var found: win.searchVisible && project.open && searchField.text.trim() !== ""
                                                     ? (project.fileCount, project.search(searchField.text, doc.filePath)) : []
                        visible: found.length > 0
                        z: 6
                        anchors.top: searchBar.bottom
                        anchors.topMargin: 6
                        anchors.right: searchBar.right
                        width: searchBar.width
                        height: Math.min(elsewhereColumn.height + 16, canvasArea.height - 90)
                        clip: true
                        radius: searchBar.radius
                        color: ui.field
                        border.color: ui.pressed
                        Column {
                            id: elsewhereColumn
                            x: 8
                            y: 8
                            width: parent.width - 16
                            spacing: 2
                            Text {
                                text: qsTr("In other diagrams of the project")
                                color: ui.muted
                                font.pixelSize: 11
                                font.capitalization: Font.AllUppercase
                                font.letterSpacing: 0.6
                                leftPadding: 6
                                bottomPadding: 4
                            }
                            Repeater {
                                model: elsewhere.found.slice(0, 8)
                                Rectangle {
                                    id: other
                                    required property var modelData
                                    width: elsewhereColumn.width
                                    height: 40
                                    radius: Math.min(4, theme.radius)
                                    color: otherArea.containsMouse ? ui.hover : "transparent"
                                    Column {
                                        x: 6
                                        width: parent.width - 12
                                        anchors.verticalCenter: parent.verticalCenter
                                        Text {
                                            width: parent.width
                                            text: other.modelData.name + "  ·  " + qsTr("%n hit(s)", "", other.modelData.count)
                                            color: ui.text
                                            font.pixelSize: 13
                                            elide: Text.ElideMiddle
                                        }
                                        Text {
                                            width: parent.width
                                            text: other.modelData.names
                                            color: ui.faint
                                            font.pixelSize: 11
                                            elide: Text.ElideRight
                                        }
                                    }
                                    MouseArea {
                                        id: otherArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        onClicked: { win.pendingPath = other.modelData.path; win.guard("openFile") }
                                    }
                                }
                            }
                        }
                    }

                    // What is written down about the element under the pointer.
                    Rectangle {
                        id: detailsCard
                        property var shown: ({})
                        readonly property var hovered: canvas.hoverDetails
                        onHoveredChanged: {
                            if (hovered.notes === undefined) { detailsTimer.stop(); visible = false }
                            else if (!visible) detailsTimer.restart()
                        }
                        Timer { id: detailsTimer; interval: 350; onTriggered: { detailsCard.shown = detailsCard.hovered; detailsCard.visible = detailsCard.shown.notes !== undefined } }
                        visible: false
                        z: 5
                        width: Math.min(340, canvasArea.width - 20)
                        height: detailsColumn.height + 20
                        x: Math.max(8, Math.min(canvasArea.width - width - 8, (shown.x || 0) + 16))
                        y: (shown.y || 0) + 20 + height > canvasArea.height ? Math.max(8, (shown.y || 0) - height - 12) : (shown.y || 0) + 20
                        radius: Math.min(6, theme.radius + 2)
                        color: ui.field
                        border.color: ui.pressed
                        Column {
                            id: detailsColumn
                            x: 12
                            y: 10
                            width: parent.width - 24
                            spacing: 6
                            Text {
                                width: parent.width
                                visible: (detailsCard.shown.link || "") !== ""
                                text: "↗  " + (detailsCard.shown.link || "")
                                color: ui.accentText
                                font.pixelSize: 12
                                elide: Text.ElideMiddle
                            }
                            Flow {
                                width: parent.width
                                visible: (detailsCard.shown.labels || []).length > 0
                                spacing: 5
                                Repeater {
                                    model: detailsCard.shown.labels || []
                                    LabelPill { required property string modelData; text: modelData }
                                }
                            }
                            Text {
                                width: parent.width
                                visible: (detailsCard.shown.notes || "") !== ""
                                text: detailsCard.shown.notes || ""
                                textFormat: Text.MarkdownText
                                color: ui.text
                                font.pixelSize: 13
                                wrapMode: Text.Wrap
                                maximumLineCount: 14
                                elide: Text.ElideRight
                            }
                            Text {
                                visible: (detailsCard.shown.data || "") !== ""
                                text: qsTr("Data")
                                color: ui.muted
                                font.pixelSize: 11
                                font.capitalization: Font.AllUppercase
                                font.letterSpacing: 0.6
                            }
                            Text {
                                width: parent.width
                                visible: (detailsCard.shown.data || "") !== ""
                                text: detailsCard.shown.data || ""
                                textFormat: Text.PlainText
                                color: ui.soft
                                font.family: "monospace"
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                                maximumLineCount: 12
                                elide: Text.ElideRight
                            }
                        }
                    }

                    // Renaming happens in place, on top of the element.
                    Rectangle {
                        id: editor
                        visible: false
                        radius: Math.min(6, theme.radius + 2)
                        color: ui.field
                        border.color: theme.accent
                        border.width: 1.5
                        ScrollView {
                            anchors.fill: parent
                            anchors.margins: 2
                            TextArea {
                                id: editorText
                                wrapMode: TextEdit.Wrap
                                horizontalAlignment: TextEdit.AlignHCenter
                                font.pixelSize: 13
                                color: ui.text
                                background: null
                                Keys.onPressed: (event) => {
                                    if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !(event.modifiers & Qt.ShiftModifier)) {
                                        win.finishEdit(true)
                                        event.accepted = true
                                    }
                                }
                                onActiveFocusChanged: if (!activeFocus) win.finishEdit(true)
                            }
                        }
                    }

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 14
                        visible: canvas.connecting
                        width: connectHint.implicitWidth + 28
                        height: 34
                        radius: Math.min(6, theme.radius + 2)
                        color: ui.cell
                        border.color: theme.accent
                        Text { id: connectHint; anchors.centerIn: parent; text: qsTr("Click the element to connect to. Esc cancels."); color: ui.text; font.pixelSize: 13 }
                    }

                    Rectangle {
                        id: toast
                        function show(message) { toastText.text = message; opacity = 1; toastTimer.restart() }
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 22
                        width: Math.min(parent.width - 60, toastText.implicitWidth + 32)
                        height: toastText.height + 20
                        radius: Math.min(6, theme.radius + 2)
                        color: ui.field
                        border.color: ui.pressed
                        opacity: 0
                        visible: opacity > 0
                        Behavior on opacity { NumberAnimation { duration: 160 } }
                        Text { id: toastText; anchors.centerIn: parent; width: Math.min(implicitWidth, toast.parent.width - 92); color: ui.text; font.pixelSize: 13; wrapMode: Text.Wrap }
                        Timer { id: toastTimer; interval: 4500; onTriggered: toast.opacity = 0 }
                    }
                }

                Rectangle { visible: win.sideVisible; width: 1; Layout.fillHeight: true; color: ui.border }
                Rectangle {
                    visible: win.sideVisible
                    Layout.preferredWidth: 348
                    Layout.fillHeight: true
                    color: ui.panel
                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.margins: 8
                            spacing: 4
                            BarButton { Layout.fillWidth: true; text: qsTr("Properties"); active: win.sideTab === 0; onClicked: win.sideTab = 0 }
                            BarButton { Layout.fillWidth: true; text: qsTr("Assistant"); active: win.sideTab === 1; onClicked: win.showChat() }
                        }
                        Rectangle { Layout.fillWidth: true; height: 1; color: ui.border }
                        StackLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            currentIndex: win.sideTab
                            InspectorPanel { onReveal: (id) => canvas.reveal(id); onOpenTable: (id) => tableEditor.openFor(id); onFollowLink: (link) => win.followLink(link) }
                            ChatPanel { id: chat }
                        }
                    }
                }
            }
        }

        // The shape that follows the pointer while it is dragged out of the palette.
        ShapeIcon {
            id: ghost
            visible: win.dragType !== ""
            width: 64
            height: 52
            opacity: 0.85
            type: win.dragType
            accent: theme.accent; dark: !ui.light
        }

        HelpOverlay {
            anchors.fill: parent
            visible: win.helpVisible
            onDismissed: win.helpVisible = false
        }
    }

    // After a crash: what was not saved is offered again.
    Dialog {
        id: recoveryDialog
        property var found: []
        anchors.centerIn: parent
        modal: true
        width: 460
        title: qsTr("Unsaved work found")
        Material.roundedScale: theme.radius
        Column {
            width: recoveryDialog.availableWidth
            spacing: 8
            Text {
                width: parent.width
                text: qsTr("Swimlane ended last time while %n diagram(s) had changes that were not saved:", "", recoveryDialog.found.length)
                color: ui.soft
                font.pixelSize: 14
                wrapMode: Text.Wrap
            }
            Repeater {
                model: recoveryDialog.found.slice(0, 6)
                Text {
                    required property var modelData
                    width: parent.width
                    text: "•  " + modelData.title + "  ·  " + modelData.when
                    color: ui.text
                    font.pixelSize: 13
                    elide: Text.ElideRight
                }
            }
        }
        footer: DialogButtonBox {
            Button { text: qsTr("Restore"); highlighted: true; flat: true; DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole }
            Button { text: qsTr("Discard"); flat: true; DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole }
            onAccepted: { for (const item of recoveryDialog.found) doc.recover(item.id); recoveryDialog.close() }
            onDiscarded: { for (const item of recoveryDialog.found) doc.discardRecovery(item.id); recoveryDialog.close() }
        }
    }
    Timer {
        interval: 400
        running: true
        onTriggered: {
            recoveryDialog.found = doc.recoverable()
            if (recoveryDialog.found.length > 0) recoveryDialog.open()
        }
    }

    TableEditor { id: tableEditor; objectName: "tableEditor" }

    Dialog {
        id: discardDialog
        anchors.centerIn: parent
        modal: true
        width: 420
        title: qsTr("Unsaved changes")
        Material.roundedScale: theme.radius
        Text {
            width: discardDialog.availableWidth
            text: qsTr("\"%1\" has changes that are not saved yet.").arg(doc.title)
            color: ui.soft
            font.pixelSize: 14
            wrapMode: Text.Wrap
        }
        footer: DialogButtonBox {
            Button { text: qsTr("Save"); highlighted: true; flat: true; DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole }
            Button { text: qsTr("Discard"); flat: true; DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole }
            Button { text: qsTr("Cancel"); flat: true; DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
            onAccepted: {
                discardDialog.close()
                // With a known file the action follows at once; otherwise it
                // waits for the save dialog.
                if (doc.canSaveInPlace()) {
                    const a = win.pendingAction
                    win.pendingAction = ""
                    if (doc.save()) win.run(a)
                } else {
                    win.saveAs()
                }
            }
            onDiscarded: {
                discardDialog.close()
                doc.forgetChanges()
                const a = win.pendingAction
                win.pendingAction = ""
                win.run(a)
            }
            onRejected: { win.pendingAction = ""; discardDialog.close() }
        }
    }
}
