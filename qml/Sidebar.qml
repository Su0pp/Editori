import QtQuick
import QtQuick.Layouts
import Editori.Core

Rectangle {
    id: root
    signal openRequested(string path, bool preview)
    signal openFolderRequested()
    signal openMatch(string path, int line, int col, int length)
    signal openDiff(string path, bool staged)
    signal branchPickerRequested()
    property string view: "files"
    function showSearch(prefill) { view = "search"; Qt.callLater(() => searchView.focusQuery(prefill)) }
    function showFiles() { view = "files" }
    function showGit() { view = "git"; gitView.history = false; Qt.callLater(gitView.focusMessage) }
    function showHistory(path) { view = "git"; gitView.showHistory(path) }
    readonly property alias gitPane: gitView
    signal mergePickerRequested()
    signal stashRequested()
    signal filesRequested(string title, var files)
    readonly property var git: Workspace.git

    // Files | Search switcher (M3 segmented pill)
    Rectangle {
        id: switcher
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
        height: 38
        radius: 19
        color: Theme.surface
        Rectangle {
            id: thumb
            width: (switcher.width - 8) / 3
            height: switcher.height - 8
            y: 4
            x: 4 + width * (root.view === "files" ? 0 : root.view === "search" ? 1 : 2)
            radius: height / 2
            color: Theme.tint(Theme.blue, 0.18)
            Behavior on x { NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutBack } }
        }
        Row {
            anchors.fill: parent
            anchors.margins: 4
            Repeater {
                model: [["files", "Files", Icons.folder, "Files" + (KeyMap.hints["view.show-files"] || "")], ["search", "Search", Icons.search, "Search in files" + (KeyMap.hints["search.find-in-files"] || "")],
                        ["git", "Git", Icons.git, "Source control" + (KeyMap.hints["view.show-source-control"] || "")]]
                delegate: Item {
                    required property var modelData
                    width: (switcher.width - 8) / 3
                    height: switcher.height - 8
                    Row {
                        anchors.centerIn: parent
                        spacing: 7
                        SvgIcon {
                            width: 15; height: 15
                            anchors.verticalCenter: parent.verticalCenter
                            path: modelData[2]
                            color: root.view === modelData[0] ? Theme.blue : Theme.muted
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData[1]
                            color: root.view === modelData[0] ? Theme.blue : Theme.muted
                            font.family: Theme.uiFont
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }
                        Rectangle {  // change count badge
                            visible: modelData[0] === "git" && Workspace.repos.totalChanges > 0
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.max(18, badge.implicitWidth + 10)
                            height: 18
                            radius: 9
                            color: Theme.tint(Theme.orange, 0.22)
                            Text {
                                id: badge
                                anchors.centerIn: parent
                                text: Workspace.repos.totalChanges
                                color: Theme.orange
                                font.family: Theme.uiFont
                                font.pixelSize: 10
                                font.weight: Font.Bold
                            }
                        }
                    }
                    Tip { text: modelData[3]; shown: segMouse.containsMouse }
                    MouseArea {
                        id: segMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: modelData[0] === "search" ? root.showSearch("") : modelData[0] === "git" ? root.showGit() : root.showFiles()
                    }
                }
            }
        }
    }

    GitView {
        id: gitView
        visible: root.view === "git"
        anchors { left: parent.left; right: parent.right; top: switcher.bottom; bottom: parent.bottom; topMargin: 10; bottomMargin: 10 }
        onOpenDiff: (path, staged) => root.openDiff(path, staged)
        onOpenFile: (path) => root.openRequested(path, false)
        onBranchPickerRequested: root.branchPickerRequested()
        onMergePickerRequested: root.mergePickerRequested()
        onStashRequested: root.stashRequested()
        onFilesRequested: (title, files) => root.filesRequested(title, files)
    }

    SearchView {
        id: searchView
        visible: root.view === "search"
        anchors { left: parent.left; right: parent.right; top: switcher.bottom; bottom: parent.bottom; topMargin: 10; bottomMargin: 10 }
        onOpenMatch: (path, line, col, length) => root.openMatch(path, line, col, length)
    }
    radius: Theme.radiusPanel
    color: Theme.panel
    clip: true

    // ----- working with files -----
    property string lastDir: ""         // where the last click in the tree was
    property string renaming: ""        // path being renamed in place
    property string dropDir: ""         // folder a dragged row would land in
    signal openTerminalAt(string dir)
    Connections { target: Workspace; function onRootChanged() { root.lastDir = "" } }

    function parentDir(p) { return p.substring(0, p.lastIndexOf("/")) }
    // The last folder clicked, else the current file's, else the top.
    function targetDir() {
        if (lastDir !== "" && (lastDir === Workspace.rootPath || Workspace.fileTree.rowOf(lastDir) >= 0)) return lastDir
        const f = Workspace.currentFile
        return f && !f.isUntitled && !f.isDiff && f.path.startsWith(Workspace.rootPath + "/") ? parentDir(f.path) : Workspace.rootPath
    }
    // One name is typed at a time. Its state lives here, not in the row, which can go away.
    property bool typing: false
    property bool typingFolder: false
    property string typingDir: ""       // for a new entry
    property string typed: ""
    property string original: ""
    property var nameInput: null
    function startNew(dir, folder) {
        finishEdit(true)
        typingDir = dir; typingFolder = folder; typed = ""; original = ""
        const r = Workspace.fileTree.beginDraft(dir, folder)
        typing = r >= 0
        if (typing) list.positionViewAtIndex(r, ListView.Contain)
    }
    function startRename(path) {
        finishEdit(true)
        original = path.substring(path.lastIndexOf("/") + 1)
        typed = original
        Workspace.fileTree.hold()
        renaming = path
        typing = true
    }
    function finishEdit(accept) {
        if (!typing) return
        const from = renaming, dir = typingDir, folder = typingFolder, name = typed
        typing = false
        renaming = ""
        Workspace.fileTree.endEdit()
        if (!accept || name === original || name.trim() === "") return
        if (from !== "") { Workspace.renameEntry(from, name.trim()); return }
        const made = Workspace.createEntry(dir, name.trim(), folder)
        if (made === "") return
        if (folder) lastDir = made
        else root.openRequested(made, false)
    }
    // Clicking elsewhere keeps the name, but only within this window: with focus-follows-mouse
    // the pointer merely passing over another window isn't a decision.
    function nameBlurred(field) {
        // (`field` may belong to an edit that's already over.)
        if (typing && field && field === nameInput && !field.activeFocus && Window.active) finishEdit(true)
    }
    property string dragPath: ""
    property string dragName: ""
    function endDrag() { dragPath = ""; dropDir = ""; if (!typing) Workspace.fileTree.endEdit() }
    Connections {
        target: Workspace.fileTree
        function onInterrupted() { root.typing = false; root.renaming = ""; root.dragPath = ""; root.dropDir = "" }
    }
    function trash(path, name) {
        const n = Workspace.unsavedUnder(path)
        treeConfirm.ask("Move to Trash?", "“" + name + "” will be moved to the Trash."
                        + (n > 0 ? " Unsaved changes in " + n + (n === 1 ? " open file" : " open files") + " stay open in the editor." : ""),
                        "Move to Trash", () => Workspace.trashEntry(path))
    }
    function treeMenu(item, mx, my, path, name, isDir) {
        const dir = path === "" ? Workspace.rootPath : isDir ? path : parentDir(path)
        const p = item.mapToItem(root, mx, my)
        const acts = [{ text: "New file", icon: Icons.newFile, run: () => startNew(dir, false) },
                      { text: "New folder", icon: Icons.newFolder, run: () => startNew(dir, true) }, null]
        if (path !== "") acts.push({ text: "Rename", icon: Icons.rename, run: () => startRename(path) },
                                   { text: "Move to Trash", icon: Icons.trash, danger: true, run: () => trash(path, name) }, null,
                                   { text: "Copy path", icon: Icons.copy, run: () => Workspace.copyText(path) },
                                   { text: "Copy relative path", icon: Icons.copy, run: () => Workspace.copyText(path.substring(Workspace.rootPath.length + 1)) }, null)
        if (path !== "" && !isDir && Workspace.repos.repoOf(path)) acts.push({ text: "File history", icon: Icons.clock, run: () => showHistory(path) })
        acts.push({ text: "Open in file manager", icon: Icons.folderOpen, run: () => Workspace.showInFileManager(path === "" ? dir : path) },
                  { text: "Open in terminal", icon: Icons.terminal, run: () => root.openTerminalAt(dir) })
        menu.show(p.x, p.y, acts)
    }
    ActionMenu { id: menu }
    ConfirmDialog { id: treeConfirm }

    readonly property bool hasFolder: Workspace.rootPath !== ""

    Connections {
        target: Workspace
        function onActiveChanged() {
            const f = Workspace.currentFile
            if (!f || f.isUntitled) return
            const r = Workspace.fileTree.reveal(f.path)
            if (r >= 0) list.positionViewAtIndex(r, ListView.Contain)
        }
    }

    // Header: folder tile + name + open button
    RowLayout {
        id: folderHeader
        visible: root.hasFolder && root.view === "files"
        anchors { left: parent.left; right: parent.right; top: switcher.bottom; margins: 14; topMargin: 10 }
        height: 40
        spacing: 4
        Rectangle {
            Layout.preferredWidth: 36; Layout.preferredHeight: 36
            radius: 12
            color: Theme.tint(Theme.blue, 0.16)
            SvgIcon { anchors.centerIn: parent; width: 18; height: 18; path: Icons.folderOpen; color: Theme.blue }
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 6
            text: Workspace.rootName
            color: Theme.fg
            elide: Text.ElideRight
            font.family: Theme.uiFont
            font.pixelSize: 15
            font.weight: Font.DemiBold
        }
        IconButton { icon: Icons.newFile; tooltip: "New file"; size: 28; onClicked: root.startNew(root.targetDir(), false) }
        IconButton { icon: Icons.newFolder; tooltip: "New folder"; size: 28; onClicked: root.startNew(root.targetDir(), true) }
        IconButton { icon: Icons.collapse; tooltip: "Collapse all folders"; size: 28; onClicked: Workspace.fileTree.collapseAll() }
        IconButton { icon: Icons.folder; tooltip: "Open folder" + (KeyMap.hints["file.open-folder"] || ""); size: 28; onClicked: root.openFolderRequested() }
    }

    ListView {
        id: list
        visible: root.hasFolder && root.view === "files"
        anchors { left: parent.left; right: parent.right; top: folderHeader.bottom; bottom: parent.bottom; topMargin: 8; bottomMargin: 10 }
        model: Workspace.fileTree
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        interactive: false   // dragging a row moves the file; the wheel scrolls
        currentIndex: -1     // otherwise the list moves the keyboard focus when rows are added
        cacheBuffer: 600

        delegate: Item {
            id: row
            required property int index
            required property string name
            required property string path
            required property int depth
            required property bool isDir
            required property bool expanded
            required property string suffix
            required property bool draft
            readonly property bool editing: draft || (root.renaming !== "" && root.renaming === path)
            readonly property bool current: !!Workspace.currentFile && path === Workspace.currentFile.path
            readonly property string gitStatus: {
                Workspace.repos.statusRevision  // re-evaluate when statuses change
                return Workspace.repos.statusOf(path, isDir)
            }
            width: ListView.view.width
            height: 30

            Rectangle {
                anchors { fill: parent; leftMargin: 8; rightMargin: 8; topMargin: 1; bottomMargin: 1 }
                radius: height / 2
                color: root.dropDir !== "" && row.path === root.dropDir ? Theme.tint(Theme.green, 0.22)
                     : row.current ? Theme.tint(Theme.blue, 0.16)
                     : treeMouse.hoverIndex === row.index ? Theme.surface : "transparent"
                Behavior on color { ColorAnimation { duration: Theme.durFast } }
            }
            Row {
                x: 16 + row.depth * 14
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Item {
                    width: 16; height: 16
                    anchors.verticalCenter: parent.verticalCenter
                    SvgIcon {
                        visible: row.isDir
                        anchors.fill: parent
                        path: Icons.chevron
                        color: Theme.muted
                        rotation: row.expanded ? 90 : 0
                        Behavior on rotation { NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutBack } }
                    }
                }
                SvgIcon {
                    width: 16; height: 16
                    anchors.verticalCenter: parent.verticalCenter
                    path: row.isDir ? (row.expanded ? Icons.folderOpen : Icons.folder) : Icons.file
                    color: row.isDir ? Theme.blue : Theme.fileColor(row.suffix, row.name)
                }
                Text {
                    visible: !row.editing
                    anchors.verticalCenter: parent.verticalCenter
                    width: row.width - 88 - row.depth * 14
                    text: row.name
                    elide: Text.ElideRight
                    color: row.current ? Theme.blue : row.gitStatus !== "" ? Theme.gitColor(row.gitStatus)
                         : row.name.startsWith(".") ? Theme.muted : Theme.fgDim
                    font.family: Theme.uiFont
                    font.pixelSize: 13
                    font.weight: row.current ? Font.DemiBold : Font.Normal
                }
            }
            Loader {
                active: row.editing
                x: 54 + row.depth * 14
                width: row.width - x - 14
                height: parent.height
                sourceComponent: Rectangle {
                    radius: 9
                    anchors.fill: parent
                    anchors.margins: 2
                    color: Theme.surfaceHigh
                    border.color: Theme.blue
                    TextInput {
                        id: nameField
                        anchors { fill: parent; leftMargin: 7; rightMargin: 5 }
                        verticalAlignment: TextInput.AlignVCenter
                        clip: true
                        text: row.name
                        color: Theme.fg
                        selectionColor: Theme.selection
                        selectedTextColor: Theme.fg
                        selectByMouse: true
                        font.family: Theme.uiFont
                        font.pixelSize: 13
                        Component.onCompleted: {
                            root.nameInput = nameField
                            forceActiveFocus()
                            const dot = row.isDir ? -1 : text.lastIndexOf(".")   // leave the extension out
                            select(0, dot > 0 ? dot : text.length)
                        }
                        onTextEdited: root.typed = text
                        Keys.onReturnPressed: root.finishEdit(true)
                        Keys.onEnterPressed: root.finishEdit(true)
                        Keys.onEscapePressed: root.finishEdit(false)
                        onActiveFocusChanged: if (!activeFocus) Qt.callLater(root.nameBlurred, nameField)
                    }
                }
            }
            Text {
                visible: row.gitStatus !== "" && !row.isDir && !row.editing
                anchors.right: parent.right
                anchors.rightMargin: 20
                anchors.verticalCenter: parent.verticalCenter
                text: row.gitStatus
                color: Theme.gitColor(row.gitStatus)
                font.family: "JetBrains Mono"
                font.pixelSize: 11
                font.weight: Font.Bold
            }
            Rectangle {
                visible: row.gitStatus !== "" && row.isDir
                anchors.right: parent.right
                anchors.rightMargin: 22
                anchors.verticalCenter: parent.verticalCenter
                width: 6; height: 6; radius: 3
                color: Theme.gitColor(row.gitStatus)
            }
        }
    }
    // One mouse area for the whole tree, so a drag survives rows coming and going.
    MouseArea {
        id: treeMouse
        visible: list.visible
        anchors.fill: list
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        property int hoverIndex: -1
        property var pressedRow: null   // { path, name, isDir, index }
        property point start
        function rowAt(m) { return list.itemAt(20, m.y + list.contentY) }
        function hover(m) { const r = rowAt(m); hoverIndex = r ? r.index : -1 }
        onExited: hoverIndex = -1
        onPressed: (m) => {
            const r = rowAt(m)
            if (r && r.editing) { m.accepted = false; return }   // clicks go to the name field
            root.finishEdit(true)
            const now = rowAt(m)
            pressedRow = now ? { path: now.path, name: now.name, isDir: now.isDir, index: now.index } : null
            start = Qt.point(m.x, m.y)
        }
        onPositionChanged: (m) => {
            hover(m)
            if (!(pressedButtons & Qt.LeftButton) || !pressedRow) return
            if (root.dragPath === "") {
                if (Math.abs(m.x - start.x) + Math.abs(m.y - start.y) <= 10) return
                Workspace.fileTree.hold()
                root.dragPath = pressedRow.path
                root.dragName = pressedRow.name
            }
            if (m.y < 24) list.contentY = Math.max(0, list.contentY - 14)
            else if (m.y > height - 24) list.contentY = Math.max(0, Math.min(list.contentHeight - list.height, list.contentY + 14))
            const at = rowAt(m)
            root.dropDir = !containsMouse ? "" : !at ? Workspace.rootPath : at.isDir ? at.path : root.parentDir(at.path)
            const g = mapToItem(root, m.x, m.y)
            ghost.x = g.x + 12; ghost.y = g.y + 6
        }
        onCanceled: { pressedRow = null; root.endDrag() }
        onReleased: {
            if (root.dragPath === "") return
            const to = root.dropDir, path = root.dragPath, name = root.dragName
            pressedRow = null
            root.endDrag()
            if (to === "" || to === root.parentDir(path) || to === path) return
            treeConfirm.ask("Move “" + name + "”?", "Into " + (to === Workspace.rootPath ? Workspace.rootName : to.substring(Workspace.rootPath.length + 1)) + ".",
                            "Move", () => Workspace.moveEntry(path, to))
        }
        onClicked: (m) => {
            const r = pressedRow
            root.lastDir = !r ? Workspace.rootPath : r.isDir ? r.path : root.parentDir(r.path)
            if (m.button === Qt.RightButton) { if (r) root.treeMenu(treeMouse, m.x, m.y, r.path, r.name, r.isDir); else root.treeMenu(treeMouse, m.x, m.y, "", "", true) }
            else if (r && r.isDir) Workspace.fileTree.toggle(Workspace.fileTree.rowOf(r.path))
            else if (r) root.openRequested(r.path, true)
        }
        onDoubleClicked: (m) => { if (m.button === Qt.LeftButton && pressedRow && !pressedRow.isDir) root.openRequested(pressedRow.path, false) }
        onWheel: (w) => {
            const dy = w.pixelDelta.y !== 0 ? w.pixelDelta.y * 2.4 : w.angleDelta.y / 120 * 180
            list.contentY = Math.max(0, Math.min(list.contentHeight - list.height, list.contentY - dy))
            hover(w)
        }
    }

    Rectangle {
        // thin pill scroll indicator
        visible: list.visible && list.contentHeight > list.height
        anchors.right: parent.right
        anchors.rightMargin: 4
        y: list.y + (list.height - height) * (list.contentY / Math.max(1, list.contentHeight - list.height))
        width: 5
        height: Math.max(30, list.height * list.height / Math.max(1, list.contentHeight))
        radius: 2.5
        color: Theme.tint(Theme.outline, 0.7)
    }

    Rectangle {   // what's being dragged
        id: ghost
        visible: root.dragPath !== ""
        z: 50
        width: ghostText.implicitWidth + 24; height: 28; radius: 14
        color: Theme.surfaceHigh
        border.color: root.dropDir !== "" ? Theme.green : Theme.outline
        Text { id: ghostText; text: root.dragName; anchors.centerIn: parent; color: Theme.fg; font.family: Theme.uiFont; font.pixelSize: 12 }
    }

    // Empty state
    ColumnLayout {
        visible: !root.hasFolder && root.view === "files"
        anchors.centerIn: parent
        width: parent.width - 40
        spacing: 14
        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 64; Layout.preferredHeight: 64
            radius: 22
            color: Theme.tint(Theme.blue, 0.14)
            SvgIcon { anchors.centerIn: parent; width: 30; height: 30; path: Icons.folder; color: Theme.blue }
        }
        Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: "No folder open"
            color: Theme.fg
            font.family: Theme.uiFont
            font.pixelSize: 16
            font.weight: Font.DemiBold
        }
        PillButton {
            Layout.alignment: Qt.AlignHCenter
            text: "Open folder"
            onClicked: root.openFolderRequested()
        }
        Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: KeyMap.labels["file.open-folder"] || ""
            color: Theme.comment
            font.family: Theme.uiFont
            font.pixelSize: 12
        }
    }
}
