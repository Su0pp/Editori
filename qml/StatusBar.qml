import QtQuick
import QtQuick.Layouts
import Editori.Core

RowLayout {
    id: root
    property var view
    property var file
    signal goToLineRequested()
    signal languageRequested()
    signal branchRequested()
    spacing: 6

    component ClickChip: StatusChip {
        id: chip
        signal clicked()
        color: chipMouse.containsMouse ? Theme.surfaceHigh : Theme.surface
        MouseArea { id: chipMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: chip.clicked() }
    }

    StatusChip {
        visible: Workspace.rootName !== ""
        text: Workspace.rootName
        textColor: Theme.muted
    }
    ClickChip {
        visible: Workspace.git.isRepo
        text: "⎇ " + Workspace.git.branch
              + (Workspace.git.behind > 0 ? "  ↓" + Workspace.git.behind : "")
              + (Workspace.git.ahead > 0 ? "  ↑" + Workspace.git.ahead : "")
              + (Workspace.git.stagedCount + Workspace.git.changeCount > 0 ? "  •" : "")
        textColor: Theme.magenta
        onClicked: root.branchRequested()
    }
    Item { Layout.fillWidth: true }
    StatusChip {
        visible: !!root.view && (root.view.cursorCount > 1 || root.view.selectedChars > 0)
        text: !root.view ? "" : (root.view.cursorCount > 1 ? root.view.cursorCount + " cursors" : "")
              + (root.view.cursorCount > 1 && root.view.selectedChars > 0 ? " · " : "")
              + (root.view.selectedChars > 0 ? root.view.selectedChars + " selected" : "")
    }
    ClickChip {
        visible: !!root.view
        text: root.view ? "Ln " + root.view.cursorLine + ", Col " + root.view.cursorColumn : ""
        textColor: Theme.blue
        onClicked: root.goToLineRequested()
    }
    StatusChip { visible: !!root.file; text: "Spaces: 4" }
    StatusChip { visible: !!root.file; text: "UTF-8" }
    StatusChip { visible: !!root.file; text: root.file ? root.file.eolName : "" }
    ClickChip {
        visible: !!root.file
        text: root.file ? root.file.languageName : ""
        textColor: Theme.magenta
        onClicked: root.languageRequested()
    }
}
