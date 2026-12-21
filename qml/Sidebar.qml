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
    function showGit() { view = "git"; Qt.callLater(gitView.focusMessage) }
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
                model: [["files", "Files", Icons.folder, "Files (Ctrl+Shift+E)"], ["search", "Search", Icons.search, "Search in files (Ctrl+Shift+F)"],
                        ["git", "Git", Icons.git, "Source control (Ctrl+Shift+G)"]]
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
                            visible: modelData[0] === "git" && root.git.isRepo && root.git.stagedCount + root.git.changeCount > 0
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.max(18, badge.implicitWidth + 10)
                            height: 18
                            radius: 9
                            color: Theme.tint(Theme.orange, 0.22)
                            Text {
                                id: badge
                                anchors.centerIn: parent
                                text: root.git.stagedCount + root.git.changeCount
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
        spacing: 10
        Rectangle {
            Layout.preferredWidth: 36; Layout.preferredHeight: 36
            radius: 12
            color: Theme.tint(Theme.blue, 0.16)
            SvgIcon { anchors.centerIn: parent; width: 18; height: 18; path: Icons.folderOpen; color: Theme.blue }
        }
        Text {
            Layout.fillWidth: true
            text: Workspace.rootName
            color: Theme.fg
            elide: Text.ElideRight
            font.family: Theme.uiFont
            font.pixelSize: 15
            font.weight: Font.DemiBold
        }
        IconButton { icon: Icons.collapse; tooltip: "Collapse all folders"; size: 32; onClicked: Workspace.fileTree.collapseAll() }
        IconButton { icon: Icons.folder; tooltip: "Open folder (Ctrl+O)"; size: 32; onClicked: root.openFolderRequested() }
    }

    ListView {
        id: list
        visible: root.hasFolder && root.view === "files"
        anchors { left: parent.left; right: parent.right; top: folderHeader.bottom; bottom: parent.bottom; topMargin: 8; bottomMargin: 10 }
        model: Workspace.fileTree
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        reuseItems: true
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
            readonly property bool current: !!Workspace.currentFile && path === Workspace.currentFile.path
            readonly property string gitStatus: {
                root.git.statusRevision  // re-evaluate when statuses change
                const rel = root.git.relativePath(path)
                return rel === "" ? "" : isDir ? root.git.folderStatus(rel) : root.git.fileStatus(rel)
            }
            width: ListView.view.width
            height: 30

            Rectangle {
                anchors { fill: parent; leftMargin: 8; rightMargin: 8; topMargin: 1; bottomMargin: 1 }
                radius: height / 2
                color: row.current ? Theme.tint(Theme.blue, 0.16)
                     : rowMouse.containsMouse ? Theme.surface : "transparent"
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
            Text {
                visible: row.gitStatus !== "" && !row.isDir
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
            MouseArea {
                id: rowMouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: row.isDir ? Workspace.fileTree.toggle(row.index) : root.openRequested(row.path, true)
                onDoubleClicked: if (!row.isDir) root.openRequested(row.path, false)
            }
        }

        // Fast wheel scrolling (6 rows per notch).
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.NoButton
            onWheel: (w) => {
                const dy = w.pixelDelta.y !== 0 ? w.pixelDelta.y * 2.4 : w.angleDelta.y / 120 * 180
                list.contentY = Math.max(0, Math.min(list.contentHeight - list.height, list.contentY - dy))
            }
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
            text: "Ctrl+O"
            color: Theme.comment
            font.family: Theme.uiFont
            font.pixelSize: 12
        }
    }
}
