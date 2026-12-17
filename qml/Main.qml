import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import Editori.Core

ApplicationWindow {
    id: win
    width: 1400
    height: 880
    minimumWidth: 720
    minimumHeight: 420
    visible: true
    color: Theme.window
    title: (Workspace.currentFile ? (Workspace.currentFile.modified ? "● " : "") + Workspace.currentFile.name + " — " : "")
           + (Workspace.rootName !== "" ? Workspace.rootName + " — " : "") + "Editori"
    font.family: Theme.uiFont

    property bool sidebarShown: true
    property real sidebarWidth: 270
    property var groupRatios: [1, 1, 1]
    property bool closeConfirmed: false

    readonly property var activePanel: groupRepeater.count > Workspace.activeGroupIndex ? groupRepeater.itemAt(Workspace.activeGroupIndex) : null
    readonly property var activeView: activePanel ? activePanel.currentView : null

    function focusActive() { if (activePanel) activePanel.focusEditor() }

    // ----- file actions -----
    property var pendingAfterSave: null   // function to run after a Save As completes
    property var saveAsTarget: null

    function save(file, then) {
        if (!file) return
        if (file.isUntitled) { saveAs(file, then); return }
        if (Workspace.saveFile(file) && then) then()
    }
    function saveAs(file, then) {
        if (!file) return
        saveAsTarget = file
        pendingAfterSave = then || null
        saveDialog.currentFile = file.isUntitled ? "" : "file://" + file.path
        saveDialog.open()
    }
    function closeTab(g, i) {
        if (!Workspace.tabNeedsPrompt(g, i)) { Workspace.closeTab(g, i); Qt.callLater(focusActive); return }
        Workspace.activateTab(g, i)
        const f = Workspace.groups[g].currentFile
        unsaved.fileCount = 1
        unsaved.fileName = f.name
        unsaved.onSave = () => save(f, () => { Workspace.closeTab(g, Workspace.groups[g].indexOf(f)); Qt.callLater(focusActive) })
        unsaved.onDiscard = () => { Workspace.closeTab(g, Workspace.groups[g].indexOf(f)); Qt.callLater(focusActive) }
        unsaved.open()
    }
    function openAt(path, line, col, length) {
        if (!Workspace.openFile(path, true)) return
        Qt.callLater(() => { if (activeView) { activeView.selectRange(line, col, length); activeView.forceActiveFocus() } })
    }
    function findInFiles() {
        win.sidebarShown = true
        sidebar.showSearch(activeView ? activeView.singleLineSelection() : "")
    }

    function closeCurrentTab() {
        const g = Workspace.activeGroup
        if (g && g.currentIndex >= 0) closeTab(Workspace.activeGroupIndex, g.currentIndex)
    }

    // Saves named files, then asks for a name for each untitled one, then runs `done`.
    // Stops (window stays open) if a save fails or a Save As is cancelled.
    function saveEverythingThen(done) {
        if (!Workspace.saveAll()) return  // the failure is shown as a notice
        const untitled = Workspace.modifiedFiles().filter(f => f.isUntitled)
        if (untitled.length === 0) { done(); return }
        saveAs(untitled[0], () => saveEverythingThen(done))
    }

    onClosing: (close) => {
        if (closeConfirmed) return
        const mods = Workspace.modifiedFiles()
        if (mods.length === 0) return
        close.accepted = false
        unsaved.fileCount = mods.length
        unsaved.fileName = mods[0].name
        unsaved.onSave = () => saveEverythingThen(() => { closeConfirmed = true; win.close() })
        unsaved.onDiscard = () => { closeConfirmed = true; win.close() }
        unsaved.open()
    }

    // ----- commands (palette + shortcuts) -----
    readonly property var commands: [
        { title: "Go to File…", keys: "Ctrl+P", run: () => quickOpen.openWith("") },
        { title: "Go to Line…", keys: "Ctrl+G", run: () => quickOpen.openWith(":") },
        { title: "Find", keys: "Ctrl+F", run: () => { if (activePanel) activePanel.openFind(false) } },
        { title: "Replace", keys: "Ctrl+H", run: () => { if (activePanel) activePanel.openFind(true) } },
        { title: "Find Next", keys: "F3", run: () => { if (activePanel) activePanel.findNext() } },
        { title: "Find Previous", keys: "Shift+F3", run: () => { if (activePanel) activePanel.findPrevious() } },
        { title: "Search: Find in Files", keys: "Ctrl+Shift+F", run: () => findInFiles() },
        { title: "View: Show Files", keys: "Ctrl+Shift+E", run: () => { win.sidebarShown = true; sidebar.showFiles() } },
        { title: "File: New File", keys: "Ctrl+N", run: () => Workspace.newFile() },
        { title: "File: Open Folder…", keys: "Ctrl+O", run: () => folderDialog.open() },
        { title: "File: Save", keys: "Ctrl+S", run: () => save(Workspace.currentFile) },
        { title: "File: Save As…", keys: "Ctrl+Shift+S", run: () => saveAs(Workspace.currentFile) },
        { title: "File: Save All", keys: "Ctrl+Alt+S", run: () => Workspace.saveAll() },
        { title: "View: Close Editor", keys: "Ctrl+W", run: () => closeCurrentTab() },
        { title: "View: Split Editor Right", keys: "Ctrl+\\", run: () => Workspace.splitRight() },
        { title: "View: Move Editor into Next Group", keys: "Ctrl+Alt+→", run: () => Workspace.moveTab(1) },
        { title: "View: Move Editor into Previous Group", keys: "Ctrl+Alt+←", run: () => Workspace.moveTab(-1) },
        { title: "View: Focus First Editor Group", keys: "Ctrl+1", run: () => Workspace.focusGroup(0) },
        { title: "View: Focus Second Editor Group", keys: "Ctrl+2", run: () => Workspace.focusGroup(1) },
        { title: "View: Focus Third Editor Group", keys: "Ctrl+3", run: () => Workspace.focusGroup(2) },
        { title: "View: Next Editor", keys: "Ctrl+Tab", run: () => Workspace.cycleTab(1) },
        { title: "View: Previous Editor", keys: "Ctrl+Shift+Tab", run: () => Workspace.cycleTab(-1) },
        { title: "View: Toggle Sidebar", keys: "Ctrl+B", run: () => win.sidebarShown = !win.sidebarShown },
        { title: "Quit", keys: "Ctrl+Q", run: () => win.close() },
        { title: "File Tree: Collapse All", keys: "", run: () => Workspace.fileTree.collapseAll() },
        { title: "Change Language Mode", keys: "", run: () => quickOpen.openLanguages() },
        { title: "Editor: Toggle Line Comment", keys: "Ctrl+/", run: () => editorAction("toggleComment") },
        { title: "Editor: Duplicate Line", keys: "Shift+Alt+↓", run: () => editorAction("duplicateLineDown") },
        { title: "Editor: Move Line Up", keys: "Alt+↑", run: () => editorAction("moveLineUp") },
        { title: "Editor: Move Line Down", keys: "Alt+↓", run: () => editorAction("moveLineDown") },
        { title: "Editor: Delete Line", keys: "Ctrl+Shift+K", run: () => editorAction("deleteLine") },
        { title: "Editor: Add Selection To Next Find Match", keys: "Ctrl+D", run: () => editorAction("addNextOccurrence") },
        { title: "Editor: Select All", keys: "Ctrl+A", run: () => editorAction("selectAll") },
        { title: "Editor: Undo", keys: "Ctrl+Z", run: () => editorAction("undo") },
        { title: "Editor: Redo", keys: "Ctrl+Shift+Z", run: () => editorAction("redo") },
        { title: "Editor: Indent Line", keys: "Ctrl+]", run: () => editorAction("indent") },
        { title: "Editor: Outdent Line", keys: "Ctrl+[", run: () => editorAction("outdent") },
        { title: "View: Zoom In", keys: "Ctrl+=", run: () => editorAction("zoomIn") },
        { title: "View: Zoom Out", keys: "Ctrl+-", run: () => editorAction("zoomOut") },
        { title: "View: Reset Zoom", keys: "Ctrl+0", run: () => editorAction("zoomReset") },
    ]
    function editorAction(name) { if (activeView) { activeView.runAction(name); activeView.forceActiveFocus() } }

    Shortcut { sequence: "Ctrl+P"; onActivated: quickOpen.openWith("") }
    Shortcut { sequence: "Ctrl+Shift+P"; onActivated: quickOpen.openWith(">") }
    Shortcut { sequence: "F1"; onActivated: quickOpen.openWith(">") }
    Shortcut { sequence: "Ctrl+G"; onActivated: quickOpen.openWith(":") }
    Shortcut { sequence: "Ctrl+O"; onActivated: folderDialog.open() }
    Shortcut { sequence: "Ctrl+F"; onActivated: if (activePanel) activePanel.openFind(false) }
    Shortcut { sequence: "Ctrl+H"; onActivated: if (activePanel) activePanel.openFind(true) }
    Shortcut { sequence: "F3"; onActivated: if (activePanel) activePanel.findNext() }
    Shortcut { sequence: "Shift+F3"; onActivated: if (activePanel) activePanel.findPrevious() }
    Shortcut { sequence: "Ctrl+Shift+F"; onActivated: findInFiles() }
    Shortcut { sequence: "Ctrl+Shift+E"; onActivated: { win.sidebarShown = true; sidebar.showFiles() } }
    Shortcut { sequence: "Ctrl+N"; onActivated: Workspace.newFile() }
    Shortcut { sequence: "Ctrl+S"; onActivated: save(Workspace.currentFile) }
    Shortcut { sequence: "Ctrl+Shift+S"; onActivated: saveAs(Workspace.currentFile) }
    Shortcut { sequence: "Ctrl+Alt+S"; onActivated: Workspace.saveAll() }
    Shortcut { sequence: "Ctrl+W"; onActivated: closeCurrentTab() }
    Shortcut { sequence: "Ctrl+B"; onActivated: win.sidebarShown = !win.sidebarShown }
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+\\"; onActivated: Workspace.splitRight() }
    Shortcut { sequence: "Ctrl+Tab"; onActivated: Workspace.cycleTab(1) }
    Shortcut { sequence: "Ctrl+Shift+Tab"; onActivated: Workspace.cycleTab(-1) }
    Shortcut { sequence: "Ctrl+PgDown"; onActivated: Workspace.cycleTab(1) }
    Shortcut { sequence: "Ctrl+PgUp"; onActivated: Workspace.cycleTab(-1) }
    Shortcut { sequence: "Ctrl+Alt+Right"; onActivated: Workspace.moveTab(1) }
    Shortcut { sequence: "Ctrl+Alt+Left"; onActivated: Workspace.moveTab(-1) }
    Shortcut { sequence: "Ctrl+1"; onActivated: Workspace.focusGroup(0) }
    Shortcut { sequence: "Ctrl+2"; onActivated: Workspace.focusGroup(1) }
    Shortcut { sequence: "Ctrl+3"; onActivated: Workspace.focusGroup(2) }

    Connections {
        target: Workspace
        function onActiveChanged() { Qt.callLater(win.focusActive) }
        function onGroupsChanged() { win.groupRatios = [1, 1, 1] }
    }

    FolderDialog {
        id: folderDialog
        title: "Open folder"
        onAccepted: Workspace.openFolder(selectedFolder.toString())
    }
    FileDialog {
        id: saveDialog
        title: "Save as"
        fileMode: FileDialog.SaveFile
        currentFolder: Workspace.rootPath !== "" ? "file://" + Workspace.rootPath : ""
        onAccepted: {
            if (win.saveAsTarget && Workspace.saveFileAs(win.saveAsTarget, selectedFile.toString()) && win.pendingAfterSave)
                win.pendingAfterSave()
            win.pendingAfterSave = null
            win.saveAsTarget = null
        }
        onRejected: { win.pendingAfterSave = null; win.saveAsTarget = null }
    }

    UnsavedDialog {
        id: unsaved
        property var onSave: null
        property var onDiscard: null
        onSaveRequested: if (onSave) onSave()
        onDiscardRequested: if (onDiscard) onDiscard()
        onCancelled: Qt.callLater(win.focusActive)
    }

    QuickOpen {
        id: quickOpen
        commands: win.commands
        onFileChosen: (path) => Workspace.openFile(path, false)
        onLineChosen: (line, col) => { if (win.activeView) win.activeView.goToPosition(line - 1, col - 1); Qt.callLater(win.focusActive) }
        onLanguageChosen: (name) => { if (Workspace.currentFile) Workspace.currentFile.setLanguage(name); Qt.callLater(win.focusActive) }
        onClosed: Qt.callLater(win.focusActive)
    }

    Item {
        anchors.fill: parent
        anchors.margins: Theme.gap

        Sidebar {
            id: sidebar
            anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
            width: win.sidebarShown ? win.sidebarWidth : 0
            opacity: win.sidebarShown ? 1 : 0
            visible: width > 1
            Behavior on width { enabled: !resizeHandle.pressed; NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutCubic } }
            Behavior on opacity { NumberAnimation { duration: Theme.durFast } }
            onOpenRequested: (path, preview) => Workspace.openFile(path, preview)
            onOpenMatch: (path, line, col, length) => win.openAt(path, line, col, length)
            onOpenFolderRequested: folderDialog.open()
        }
        MouseArea {
            id: resizeHandle
            visible: win.sidebarShown
            anchors { left: sidebar.right; top: parent.top; bottom: parent.bottom }
            width: Theme.gap
            cursorShape: Qt.SplitHCursor
            property real startX
            property real startW
            onPressed: (m) => { startX = mapToItem(null, m.x, 0).x; startW = win.sidebarWidth }
            onPositionChanged: (m) => {
                if (!pressed) return
                win.sidebarWidth = Math.max(180, Math.min(520, startW + mapToItem(null, m.x, 0).x - startX))
            }
        }

        Item {
            id: editorArea
            anchors { left: sidebar.right; right: parent.right; top: parent.top; bottom: statusBar.top
                      leftMargin: win.sidebarShown ? Theme.gap : 0; bottomMargin: 6 }
            readonly property real totalRatio: {
                let t = 0
                for (let i = 0; i < Workspace.groupCount; ++i) t += win.groupRatios[i]
                return t
            }
            readonly property real usable: width - Theme.gap * (Workspace.groupCount - 1)

            Repeater {
                id: groupRepeater
                model: Workspace.groupsModel
                delegate: GroupPanel {
                    required property int index
                    groupIndex: index
                    y: 0
                    height: editorArea.height
                    width: editorArea.usable * win.groupRatios[index] / editorArea.totalRatio
                    x: {
                        let x = 0
                        for (let i = 0; i < index; ++i) x += editorArea.usable * win.groupRatios[i] / editorArea.totalRatio + Theme.gap
                        return x
                    }
                    onCloseRequested: (g, i) => win.closeTab(g, i)
                    onSplitRequested: Workspace.splitRight()
                }
            }
            // Drag handles between groups
            Repeater {
                model: Math.max(0, Workspace.groupCount - 1)
                delegate: MouseArea {
                    required property int index
                    readonly property var leftPanel: groupRepeater.itemAt(index)
                    x: leftPanel ? leftPanel.x + leftPanel.width : 0
                    width: Theme.gap
                    height: editorArea.height
                    cursorShape: Qt.SplitHCursor
                    property real startX
                    property var startRatios
                    onPressed: (m) => { startX = mapToItem(null, m.x, 0).x; startRatios = win.groupRatios.slice() }
                    onPositionChanged: (m) => {
                        if (!pressed) return
                        const dx = mapToItem(null, m.x, 0).x - startX
                        const per = editorArea.totalRatio / editorArea.usable
                        const r = startRatios.slice()
                        const minR = 220 * per
                        const moved = Math.max(minR - r[index], Math.min(r[index + 1] - minR, dx * per))
                        r[index] += moved
                        r[index + 1] -= moved
                        win.groupRatios = r
                    }
                    onDoubleClicked: win.groupRatios = [1, 1, 1]
                }
            }
        }

        StatusBar {
            id: statusBar
            anchors { left: editorArea.left; right: parent.right; bottom: parent.bottom }
            height: 28
            view: win.activeView
            file: Workspace.currentFile
            onGoToLineRequested: quickOpen.openWith(":")
            onLanguageRequested: quickOpen.openLanguages()
        }
    }

    Snackbar {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 56
    }

    Component.onCompleted: Qt.callLater(focusActive)
}
