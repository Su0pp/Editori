import QtQuick
import QtQuick.Dialogs
import Editori.Core

// Qt's own file dialogs, for when the desktop has none to offer.
Item {
    id: root
    signal picked(string kind, string path)
    signal cancelled(string kind)
    property string folderKind: "folder"
    readonly property url start: Workspace.rootPath !== "" ? "file://" + Workspace.rootPath : ""

    function show(kind, path) {
        if (kind === "file") openDialog.open()
        else if (kind === "save") {
            saveDialog.currentFile = path !== "" ? "file://" + path : ""
            saveDialog.open()
        } else {
            folderKind = kind
            folderDialog.open()
        }
    }

    FileDialog {
        id: openDialog
        title: "Open file"
        currentFolder: root.start
        onAccepted: root.picked("file", selectedFile.toString())
    }
    FolderDialog {
        id: folderDialog
        title: root.folderKind === "clone" ? "Clone into" : "Open folder"
        onAccepted: root.picked(root.folderKind, selectedFolder.toString())
    }
    FileDialog {
        id: saveDialog
        title: "Save as"
        fileMode: FileDialog.SaveFile
        currentFolder: root.start
        onAccepted: root.picked("save", selectedFile.toString())
        onRejected: root.cancelled("save")
    }
}
