import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import Editori.Core

ApplicationWindow {
    id: win
    width: 1320
    height: 840
    minimumWidth: 640
    minimumHeight: 400
    visible: true
    color: Theme.window
    title: (Workspace.hasFile ? (Workspace.modified ? "● " : "") + Workspace.currentName + " — " : "")
           + (Workspace.rootName !== "" ? Workspace.rootName + " — " : "") + "Editori"
    font.family: Theme.uiFont

    property bool sidebarShown: true
    property real sidebarWidth: 270
    property string pendingOpen: ""
    property bool closeAfterPrompt: false
    property bool closeConfirmed: false

    function requestOpen(path) {
        if (path === Workspace.currentPath) { editor.focusEditor(); return }
        if (Workspace.modified) { pendingOpen = path; unsaved.open(); return }
        if (Workspace.openFile(path)) editor.focusEditor()
    }

    onClosing: (close) => {
        if (Workspace.modified && !closeConfirmed) {
            close.accepted = false
            closeAfterPrompt = true
            unsaved.open()
        }
    }

    Shortcut { sequence: "Ctrl+O"; onActivated: folderDialog.open() }
    Shortcut { sequence: "Ctrl+S"; onActivated: Workspace.save() }
    Shortcut { sequence: "Ctrl+B"; onActivated: win.sidebarShown = !win.sidebarShown }

    FolderDialog {
        id: folderDialog
        title: "Open folder"
        onAccepted: Workspace.openFolder(selectedFolder.toString())
    }

    UnsavedDialog {
        id: unsaved
        fileName: Workspace.currentName
        function proceed() {
            if (win.closeAfterPrompt) { win.closeConfirmed = true; win.close(); return }
            if (win.pendingOpen !== "" && Workspace.openFile(win.pendingOpen)) editor.focusEditor()
            win.pendingOpen = ""
        }
        onSaveRequested: { if (Workspace.save()) proceed(); else { win.closeAfterPrompt = false; win.pendingOpen = "" } }
        onDiscardRequested: proceed()
        onCancelled: { win.closeAfterPrompt = false; win.pendingOpen = ""; editor.focusEditor() }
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
            onOpenRequested: (path) => win.requestOpen(path)
            onOpenFolderRequested: folderDialog.open()
        }

        // Drag handle to resize the sidebar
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
                const x = mapToItem(null, m.x, 0).x
                win.sidebarWidth = Math.max(180, Math.min(520, startW + x - startX))
            }
        }

        EditorArea {
            id: editor
            anchors { left: sidebar.right; right: parent.right; top: parent.top; bottom: parent.bottom
                      leftMargin: win.sidebarShown ? Theme.gap : 0 }
        }
    }

    Component.onCompleted: if (Workspace.hasFile) editor.focusEditor()
}
