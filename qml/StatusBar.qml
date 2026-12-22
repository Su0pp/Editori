import QtQuick
import QtQuick.Layouts
import Editori.Core

RowLayout {
    id: root
    property var view
    property var file
    readonly property bool textFile: !!file && !file.isImage
    signal goToLineRequested()
    signal languageRequested()
    signal branchRequested()
    signal problemsRequested()
    signal indentRequested()
    signal settingsRequested()
    readonly property var lang: Workspace.lang
    readonly property var server: { lang.revision; return lang.status(root.file) }
    spacing: 6

    component ClickChip: StatusChip {
        id: chip
        property string tooltip
        signal clicked()
        color: chipMouse.containsMouse ? Theme.surfaceHigh : Theme.surface
        MouseArea { id: chipMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: chip.clicked() }
        Tip { text: chip.tooltip; shown: chipMouse.containsMouse; y: -height - 6 }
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
        tooltip: "Switch or create a branch"
        onClicked: root.branchRequested()
    }
    ClickChip {
        visible: root.lang.errorCount + root.lang.warningCount > 0
        text: "✕ " + root.lang.errorCount + "   ⚠ " + root.lang.warningCount
        textColor: root.lang.errorCount > 0 ? Theme.red : Theme.yellow
        tooltip: root.lang.errorCount + (root.lang.errorCount === 1 ? " error, " : " errors, ")
                 + root.lang.warningCount + (root.lang.warningCount === 1 ? " warning" : " warnings") + "\nShow or hide the problems" + (KeyMap.hints["view.show-problems"] || "")
        onClicked: root.problemsRequested()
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
        tooltip: "Go to line" + (KeyMap.hints["go-to-line"] || "")
        onClicked: root.goToLineRequested()
    }
    ClickChip { visible: root.textFile && !root.file.isDiff; text: root.file ? root.file.indentName : ""; tooltip: "Change this file's indentation"; onClicked: root.indentRequested() }
    StatusChip { visible: root.textFile; text: "UTF-8" }
    StatusChip { visible: root.textFile; text: root.file ? root.file.eolName : "" }
    ClickChip {   // language server
        readonly property string state_: root.server.state
        visible: state_ !== "none"
        text: (state_ === "ready" ? "● " : state_ === "starting" ? "◌ " : "○ ") + root.server.name
        textColor: state_ === "failed" ? Theme.red : state_ === "missing" ? Theme.comment
                 : state_ === "starting" || root.server.detail !== "" ? Theme.yellow : Theme.green
        tooltip: state_ === "missing" ? "Install " + root.server.name + " for completion, errors and navigation,\nthen click here to start it"
               : state_ === "failed" ? "Stopped: " + root.server.detail + "\nClick to restart"
               : state_ === "starting" ? "Language server is starting"
               : (root.server.detail !== "" ? root.server.detail : "Language server is running") + "\nClick to restart"
        onClicked: root.lang.restart(root.file)
    }
    ClickChip {
        visible: root.textFile
        text: root.file ? root.file.languageName : ""
        textColor: Theme.magenta
        tooltip: "Change language mode"
        onClicked: root.languageRequested()
    }
    IconButton { size: 28; icon: Icons.gear; tooltip: "Settings" + (KeyMap.hints["preferences.open-settings"] || ""); onClicked: root.settingsRequested() }
}
