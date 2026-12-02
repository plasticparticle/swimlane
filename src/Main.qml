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
    title: (doc.dirty ? "● " : "") + doc.title + (project.open ? " · " + project.name : "") + " – Swimlane"
    color: ui.window

    Material.theme: ui.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.roundedScale: theme.radius

    property bool helpVisible: false
    property bool searchVisible: false
    property bool mapVisible: true
    property int searchIndex: -1
    // Where the four panels sit: columns on either side of the canvas, each
    // a stack of cells, each cell one panel or several as tabs.
    property var layout: ({ left: [], right: [] })
    readonly property var panelTitles: ({ project: qsTr("Project"), shapes: qsTr("Shapes"),
                                          properties: qsTr("Properties"), assistant: qsTr("Assistant") })
    readonly property var panelWidths: ({ project: 256, shapes: 184, properties: 348, assistant: 348 })
    readonly property var panelItems: ({ project: projectPanel, shapes: palette, properties: inspector, assistant: chat })
    // The frames on screen register here, so a drag can ask what is under it.
    property var cells: []
    property string dragPanel: ""
    property point dragAt
    property var dropTarget: null
    property string pendingPath: ""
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
    function defaultLayout() {
        // Side by side needs the room; a narrow window gets tabs.
        const right = win.width >= 1500
            ? [{ width: 0, cells: [{ panels: ["properties"], current: "properties", share: 1 }] },
               { width: 0, cells: [{ panels: ["assistant"], current: "assistant", share: 1 }] }]
            : [{ width: 0, cells: [{ panels: ["properties", "assistant"], current: "properties", share: 1 }] }]
        return { left: [{ width: 0, cells: [{ panels: ["project", "shapes"], current: project.open ? "project" : "shapes", share: 1 }] }],
                 right: right }
    }
    // A stored arrangement counts only when it is whole: known panels, each
    // at most once, no empty frames.
    function soundLayout(candidate) {
        if (!candidate || !Array.isArray(candidate.left) || !Array.isArray(candidate.right)) return false
        const seen = {}
        for (const side of ["left", "right"])
            for (const column of candidate[side]) {
                if (!column || !Array.isArray(column.cells) || column.cells.length === 0) return false
                for (const cell of column.cells) {
                    if (!cell || !Array.isArray(cell.panels) || cell.panels.length === 0) return false
                    for (const name of cell.panels) {
                        if (!(name in panelWidths) || seen[name]) return false
                        seen[name] = true
                    }
                    if (cell.panels.indexOf(cell.current) < 0) return false
                }
            }
        return true
    }
    function copyLayout() { return JSON.parse(JSON.stringify(layout)) }
    property int layoutStamp: 0
    function setLayout(next, keep) {
        // The panels step out of their frames first: the frames are rebuilt.
        for (const name in panelItems) panelItems[name].parent = panelHome
        // A side that stayed the same would keep its frames, now empty; the
        // stamp makes every frame new, and each seats its panel as it comes.
        ++layoutStamp
        for (const side of ["left", "right"]) for (const column of next[side]) column.stamp = layoutStamp
        layout = next
        if (keep === undefined || keep) ui.panels = JSON.stringify(next)
    }
    function seat(name, frame) { panelItems[name].parent = frame }
    function locate(where, name) {
        for (const side of ["left", "right"])
            for (let c = 0; c < where[side].length; ++c)
                for (let r = 0; r < where[side][c].cells.length; ++r)
                    if (where[side][c].cells[r].panels.indexOf(name) >= 0) return { side: side, column: c, row: r }
        return null
    }
    function panelShown(name) {
        const at = locate(layout, name)
        return at !== null && layout[at.side][at.column].cells[at.row].current === name
    }
    function naturalWidth(column) {
        let wide = 0
        for (const cell of column.cells) wide = Math.max(wide, panelWidths[cell.current])
        return wide
    }
    function take(where, name) {
        const at = locate(where, name)
        if (!at) return
        const column = where[at.side][at.column], cell = column.cells[at.row]
        cell.panels.splice(cell.panels.indexOf(name), 1)
        if (cell.current === name) cell.current = cell.panels[0]
        if (cell.panels.length === 0) column.cells.splice(at.row, 1)
        if (column.cells.length === 0) where[at.side].splice(at.column, 1)
    }
    function freshCell(name) { return { panels: [name], current: name, share: 1 } }
    function showPanel(name) {
        const next = copyLayout()
        const at = locate(next, name)
        if (at) {
            if (next[at.side][at.column].cells[at.row].current === name) return
            next[at.side][at.column].cells[at.row].current = name
        } else {
            // Back to where its kind lives: files and shapes on the left,
            // the rest on the right, as a tab of what is there.
            const side = name === "project" || name === "shapes" ? "left" : "right"
            if (next[side].length === 0) next[side].push({ width: 0, cells: [freshCell(name)] })
            else {
                const cell = next[side][side === "left" ? 0 : next[side].length - 1].cells[0]
                cell.panels.push(name)
                cell.current = name
            }
        }
        setLayout(next)
    }
    function hidePanel(name) {
        const next = copyLayout()
        take(next, name)
        setLayout(next)
    }
    function togglePanel(name) { if (panelShown(name)) hidePanel(name); else showPanel(name) }
    function setWidth(side, column, wide) {
        const next = copyLayout()
        if (!next[side][column]) return
        next[side][column].width = wide
        setLayout(next)
    }
    function setShares(side, column, shares) {
        const next = copyLayout()
        if (!next[side][column]) return
        for (let r = 0; r < next[side][column].cells.length; ++r) next[side][column].cells[r].share = shares[r] || 1
        setLayout(next)
    }
    function panelMenu() { panelsMenu.popup() }

    // Dragging a panel by its title: the place under the pointer lights up,
    // and letting go moves the panel there.
    function dragTo(name, x, y) {
        dragPanel = name
        dragAt = Qt.point(x, y)
        dropTarget = targetAt(name, x, y)
    }
    function cancelDrag() { dragPanel = ""; dropTarget = null }
    function dropPanel() {
        const name = dragPanel, target = dropTarget
        cancelDrag()
        if (name === "" || !target) return
        const next = copyLayout()
        take(next, name)
        if (target.mode === "side") {
            next[target.side].push({ width: 0, cells: [freshCell(name)] })
        } else {
            const at = locate(next, target.anchor)
            if (!at) return
            const column = next[at.side][at.column]
            if (target.mode === "tab") { column.cells[at.row].panels.push(name); column.cells[at.row].current = name }
            else if (target.mode === "above") column.cells.splice(at.row, 0, freshCell(name))
            else if (target.mode === "below") column.cells.splice(at.row + 1, 0, freshCell(name))
            else next[at.side].splice(at.column + (target.mode === "before" ? 0 : 1), 0, { width: 0, cells: [freshCell(name)] })
        }
        setLayout(next)
    }
    function targetAt(name, x, y) {
        const others = (panels) => panels.filter(p => p !== name)
        const top = docks.mapToItem(null, 0, 0).y, tall = docks.height
        if (y < top) return null
        // Close to the edge of a column: a column of its own beside it.
        for (const cell of cells) {
            const at = cell.mapToItem(null, 0, 0)
            const at2 = at.x + cell.width
            const where = locate(layout, cell.panels[0])
            if (!where) continue
            const rest = []
            for (const other of layout[where.side][where.column].cells) for (const p of others(other.panels)) rest.push(p)
            if (rest.length === 0) continue
            if (Math.abs(x - at.x) < 26) return { mode: "before", anchor: rest[0], x: at.x - 3, y: top, width: 6, height: tall }
            if (Math.abs(x - at2) < 26) return { mode: "after", anchor: rest[0], x: at2 - 3, y: top, width: 6, height: tall }
        }
        // On a panel: its upper part stacks above, its lower part below,
        // the middle joins it as a tab.
        for (const cell of cells) {
            const at = cell.mapToItem(null, 0, 0)
            if (x < at.x || x > at.x + cell.width || y < at.y || y > at.y + cell.height) continue
            const rest = others(cell.panels)
            if (rest.length === 0) return null
            const part = (y - at.y) / cell.height
            if (part < 0.3) return { mode: "above", anchor: rest[0], x: at.x, y: at.y, width: cell.width, height: cell.height * 0.3 }
            if (part > 0.7) return { mode: "below", anchor: rest[0], x: at.x, y: at.y + cell.height * 0.7, width: cell.width, height: cell.height * 0.3 }
            return { mode: "tab", anchor: rest[0], x: at.x, y: at.y, width: cell.width, height: cell.height }
        }
        // A side with nothing on it takes the panel at the canvas's edge.
        const area = canvasArea.mapToItem(null, 0, 0)
        if (layout.left.length === 0 && x < area.x + 110)
            return { mode: "side", side: "left", x: area.x, y: top, width: 110, height: tall }
        if (layout.right.length === 0 && x > area.x + canvasArea.width - 110)
            return { mode: "side", side: "right", x: area.x + canvasArea.width - 110, y: top, width: 110, height: tall }
        return null
    }
    function openDropped(urls) {
        // A folder is a project, a diagram opens, and anything else joins
        // the open project.
        if (urls.length === 0) return
        if (project.isFolder(urls[0])) { project.openUrl(urls[0]); showPanel("project") }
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
        showPanel("assistant")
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
        function onFolderPicked(path) { if (project.openFolder(path)) win.showPanel("project") }
        function onFilesPicked(paths) { project.addFiles(paths) }
        function onFailed(message) { doc.say(message) }
    }
    Connections {
        target: project
        function onChanged() { if (project.open) win.showPanel("project") }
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
    Shortcut { sequence: "F"; context: Qt.ApplicationShortcut; onActivated: win.togglePanel("project") }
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
    Shortcut { sequence: "P"; context: Qt.ApplicationShortcut; onActivated: win.togglePanel("shapes") }
    Shortcut {
        sequence: "I"; context: Qt.ApplicationShortcut
        onActivated: win.togglePanel("properties")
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
                        text: (doc.dirty ? "● " : "") + doc.title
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
                    BarButton { visible: doc.decisionModel; text: qsTr("Group"); tip: qsTr("Arrange the model and draw a group around each decision with its inputs"); onClicked: doc.groupDecisions() }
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
                    BarButton { text: qsTr("Project"); tip: qsTr("Project files (F), shapes (P)"); active: win.panelShown("project"); onClicked: win.togglePanel("project") }
                    BarButton {
                        text: qsTr("Assistant"); tip: qsTr("Assistant (Ctrl+K), properties (I)"); active: win.panelShown("assistant")
                        onClicked: { if (active) win.hidePanel("assistant"); else win.showChat() }
                    }
                    BarButton { text: "?"; tip: qsTr("Shortcuts"); onClicked: win.helpVisible = true }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: ui.border }
            }

            RowLayout {
                id: docks
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                Dock { id: leftDock; host: win; side: "left"; columns: win.layout.left; Layout.fillHeight: true }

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
                        // Where there is more behind a shape, a double click goes
                        // there: the table of a decision, the inside of a
                        // sub-process. F2 changes the name of those.
                        onEditRequested: (id) => {
                            if (doc.selected.isDecisionShape && doc.selected.table) tableEditor.openFor(id)
                            else if (doc.selected.isSubProcess && doc.selected.collapsed && doc.selected.insideCount > 0) doc.setCollapsed(id, false)
                            else win.startEdit(id)
                        }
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
                                    text: (tab.modelData.dirty ? "● " : "") + tab.modelData.title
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

                Dock { id: rightDock; host: win; side: "right"; columns: win.layout.right; Layout.fillHeight: true }
            }
        }

        // The panels live here and are seated into whichever frame the
        // arrangement gives them; one that is closed waits here unseen.
        Item {
            id: panelHome
            visible: false
            width: 300
            height: 400
            ProjectPanel {
                id: projectPanel
                anchors.fill: parent
                onOpenDiagram: (path) => { win.pendingPath = path; win.guard("openFile") }
                onPickProject: files.pickFolder(qsTr("Open project folder"))
                onNewProject: win.newProject()
                onPickFiles: files.pickFiles(qsTr("Add files to the project"))
                onNewDiagram: win.guard("new")
            }
            PalettePanel {
                id: palette
                anchors.fill: parent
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
            InspectorPanel { id: inspector; anchors.fill: parent; onReveal: (id) => canvas.reveal(id); onOpenTable: (id) => tableEditor.openFor(id); onFollowLink: (link) => win.followLink(link) }
            ChatPanel { id: chat; anchors.fill: parent }
        }

        // Where a dragged panel would land, and what is being dragged.
        Rectangle {
            visible: win.dragPanel !== "" && win.dropTarget !== null
            z: 40
            x: win.dropTarget ? win.dropTarget.x : 0
            y: win.dropTarget ? win.dropTarget.y : 0
            width: win.dropTarget ? win.dropTarget.width : 0
            height: win.dropTarget ? win.dropTarget.height : 0
            color: Qt.alpha(theme.accent, 0.22)
            border.color: theme.accent
            radius: Math.min(4, theme.radius)
        }
        Rectangle {
            visible: win.dragPanel !== ""
            z: 41
            x: win.dragAt.x + 14
            y: win.dragAt.y + 10
            width: dragLabel.implicitWidth + 20
            height: 28
            radius: Math.min(4, theme.radius)
            color: ui.field
            border.color: win.dropTarget ? theme.accent : ui.border
            Text { id: dragLabel; anchors.centerIn: parent; text: win.dragPanel !== "" ? win.panelTitles[win.dragPanel] : ""; color: ui.text; font.pixelSize: 13 }
        }
        Menu {
            id: panelsMenu
            Material.roundedScale: theme.radius
            Repeater {
                model: ["project", "shapes", "properties", "assistant"]
                MenuItem {
                    required property string modelData
                    text: win.panelTitles[modelData]
                    checkable: true
                    checked: win.locate(win.layout, modelData) !== null
                    onTriggered: { if (win.locate(win.layout, modelData)) win.hidePanel(modelData); else win.showPanel(modelData) }
                }
            }
            MenuSeparator {}
            MenuItem { text: qsTr("Reset the arrangement"); onTriggered: win.setLayout(win.defaultLayout()) }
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
    Component.onCompleted: {
        let stored = null
        try { stored = JSON.parse(ui.panels) } catch (e) {}
        if (soundLayout(stored)) setLayout(stored)
        else { setLayout(defaultLayout(), false); freshLayout = true }
    }
    // The first arrangement depends on the room, and the window has its real
    // size only a moment after it appears.
    property bool freshLayout: false
    Timer {
        interval: 400
        running: true
        onTriggered: {
            if (win.freshLayout) { win.freshLayout = false; win.setLayout(win.defaultLayout(), false) }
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
