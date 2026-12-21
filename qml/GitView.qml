import QtQuick
import QtQuick.Layouts
import Editori.Core

// Sidebar "Git" view: branch, commit box and the staged / unstaged change lists.
Item {
    id: gv
    readonly property var git: Workspace.git
    property string flash: ""          // short success message under the commit box
    signal openDiff(string path, bool staged)
    signal openFile(string path)
    signal branchPickerRequested()

    function focusMessage() { message.forceActiveFocus() }
    function commit() {
        if (git.stagedCount === 0 && git.changeCount > 0) {
            // Nothing staged: stage everything, then commit (asks first).
            confirm.ask("Stage all and commit?",
                        "There are no staged changes. Stage all " + git.changeCount + " changed files and commit them?",
                        "Stage all & commit", () => { git.stageAll(); git.commit(message.text, false) })
            return
        }
        git.commit(message.text, false)
    }

    ConfirmDialog { id: confirm }
    Timer { id: flashTimer; interval: 2500; onTriggered: gv.flash = "" }
    Connections {
        target: gv.git
        function onOperationFinished(ok, msg) {
            if (!ok) { Workspace.setNotice(msg); return }
            if (msg === "Committed") message.text = ""
            gv.flash = msg
            flashTimer.restart()
        }
    }

    // Not a repository
    ColumnLayout {
        visible: !gv.git.isRepo
        anchors.centerIn: parent
        width: parent.width - 40
        spacing: 14
        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 64; Layout.preferredHeight: 64
            radius: 22
            color: Theme.tint(Theme.orange, 0.14)
            SvgIcon { anchors.centerIn: parent; width: 30; height: 30; path: Icons.git; color: Theme.orange }
        }
        Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: !gv.git.available ? "Git isn't installed"
                : Workspace.rootPath === "" ? "Open a folder to use git"
                : "This folder isn't a git repository"
            color: Theme.fg
            font.family: Theme.uiFont
            font.pixelSize: 15
            font.weight: Font.DemiBold
        }
        PillButton {
            visible: gv.git.available && Workspace.rootPath !== "" && gv.git.ready
            Layout.alignment: Qt.AlignHCenter
            text: "Initialize repository"
            onClicked: gv.git.initRepo()
        }
    }

    ColumnLayout {
        id: controlsCol
        visible: gv.git.isRepo
        anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 12; rightMargin: 12 }
        spacing: 8

        // Branch row
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 34
                radius: 17
                color: branchMouse.containsMouse ? Theme.surfaceHigh : Theme.surface
                Behavior on color { ColorAnimation { duration: Theme.durFast } }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 7
                    SvgIcon { Layout.preferredWidth: 15; Layout.preferredHeight: 15; path: Icons.branch; color: Theme.magenta }
                    Text {
                        Layout.fillWidth: true
                        text: gv.git.branch
                        color: Theme.fg
                        elide: Text.ElideRight
                        font.family: Theme.uiFont
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                    }
                    Text {
                        visible: gv.git.ahead > 0 || gv.git.behind > 0
                        text: (gv.git.behind > 0 ? "↓" + gv.git.behind + " " : "") + (gv.git.ahead > 0 ? "↑" + gv.git.ahead : "")
                        color: Theme.cyan
                        font.family: Theme.uiFont
                        font.pixelSize: 12
                    }
                }
                MouseArea { id: branchMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: gv.branchPickerRequested() }
                Tip { text: gv.git.branch + "\nClick to switch or create a branch"; shown: branchMouse.containsMouse }
            }
            IconButton { size: 30; icon: Icons.arrowDown; tooltip: "Pull" + (gv.git.behind > 0 ? " (" + gv.git.behind + " behind)" : ""); onClicked: gv.git.pull() }
            IconButton { size: 30; icon: Icons.arrowUp; tooltip: "Push" + (gv.git.ahead > 0 ? " (" + gv.git.ahead + " ahead)" : ""); iconColor: gv.git.ahead > 0 ? Theme.cyan : Theme.fgDim; onClicked: gv.git.push() }
            IconButton { size: 30; icon: Icons.refresh; tooltip: "Refresh the list of changes"; onClicked: gv.git.refresh() }
        }

        // Commit message
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(140, Math.max(64, message.contentHeight + 22))
            radius: Theme.radiusCard
            color: Theme.panel
            border.width: 1
            border.color: message.activeFocus ? Theme.tint(Theme.blue, 0.55) : Theme.surfaceHigh
            Behavior on border.color { ColorAnimation { duration: Theme.durFast } }
            MouseArea {  // the whole box focuses the message, not only its first line
                anchors.fill: parent
                cursorShape: Qt.IBeamCursor
                onClicked: message.forceActiveFocus()
            }
            Flickable {
                id: msgFlick
                anchors.fill: parent
                anchors.margins: 11
                contentHeight: message.contentHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                TextEdit {
                    id: message
                    width: msgFlick.width
                    height: Math.max(contentHeight, msgFlick.height)
                    wrapMode: TextEdit.Wrap
                    color: Theme.fg
                    selectionColor: Theme.selection
                    selectedTextColor: Theme.fg
                    selectByMouse: true
                    font.family: Theme.uiFont
                    font.pixelSize: 13
                    Keys.onPressed: (e) => {
                        if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && (e.modifiers & Qt.ControlModifier)) {
                            gv.commit()
                            e.accepted = true
                        }
                    }
                    Text {
                        visible: !message.text && !message.preeditText
                        text: "Commit message (Ctrl+Enter)"
                        color: Theme.comment
                        font: message.font
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            PillButton {
                Layout.fillWidth: true
                implicitHeight: 36
                icon: Icons.check
                text: gv.git.stagedCount === 0 && gv.git.changeCount > 0 ? "Commit all" : "Commit"
                kind: gv.git.stagedCount + gv.git.changeCount > 0 ? "filled" : "tonal"
                onClicked: gv.commit()
            }
        }
        Text {
            visible: gv.flash !== "" || gv.git.busy
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: gv.flash !== "" ? "✓ " + gv.flash : "Working…"
            color: gv.flash !== "" ? Theme.green : Theme.muted
            font.family: Theme.uiFont
            font.pixelSize: 12
        }
    }

    ListView {
        id: changes
        visible: gv.git.isRepo
        anchors { left: parent.left; right: parent.right; top: controlsCol.bottom; bottom: parent.bottom; topMargin: 8 }
        clip: true
        model: gv.git.changesModel
        boundsBehavior: Flickable.StopAtBounds
        section.property: "section"
        section.delegate: Item {
            id: sec
            required property string section
            readonly property bool stagedSection: section === "Staged Changes"
            width: ListView.view.width
            height: 34
            Text {
                x: 18
                anchors.verticalCenter: parent.verticalCenter
                text: sec.section.toUpperCase() + "   " + (sec.stagedSection ? gv.git.stagedCount : gv.git.changeCount)
                color: Theme.muted
                font.family: Theme.uiFont
                font.pixelSize: 11
                font.weight: Font.DemiBold
                font.letterSpacing: 0.6
            }
            IconButton {
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                size: 26
                icon: sec.stagedSection ? Icons.minus : Icons.plus
                tooltip: sec.stagedSection ? "Unstage all" : "Stage all"
                onClicked: sec.stagedSection ? gv.git.unstageAll() : gv.git.stageAll()
            }
        }
        delegate: Item {
            id: row
            required property string rel
            required property string path
            required property string name
            required property string dir
            required property string status
            required property bool staged
            required property string suffix
            width: ListView.view.width
            height: 30
            readonly property bool hovered: rowHover.hovered
            HoverHandler { id: rowHover }

            Rectangle {
                anchors { fill: parent; leftMargin: 8; rightMargin: 8; topMargin: 1; bottomMargin: 1 }
                radius: height / 2
                color: row.hovered ? Theme.surface : "transparent"
                Behavior on color { ColorAnimation { duration: Theme.durFast } }
            }
            MouseArea {
                id: rowMouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: gv.openDiff(row.path, row.staged)
                onDoubleClicked: gv.openFile(row.path)
            }
            RowLayout {
                anchors { fill: parent; leftMargin: 22; rightMargin: 18 }
                spacing: 6
                SvgIcon { Layout.preferredWidth: 15; Layout.preferredHeight: 15; path: Icons.file; color: Theme.fileColor(row.suffix, row.name) }
                Text {
                    Layout.maximumWidth: row.width - 96
                    elide: Text.ElideRight
                    text: row.name
                    color: row.status === "D" ? Theme.muted : Theme.fg
                    font.strikeout: row.status === "D"
                    font.family: Theme.uiFont
                    font.pixelSize: 13
                }
                Text {
                    Layout.fillWidth: true
                    Layout.rightMargin: row.hovered ? actions.width : 0   // make room for the buttons
                    text: row.dir
                    color: Theme.comment
                    elide: Text.ElideMiddle
                    font.family: Theme.uiFont
                    font.pixelSize: 11
                }
                Text {
                    Layout.preferredWidth: 14
                    horizontalAlignment: Text.AlignHCenter
                    text: row.status
                    HoverHandler { id: statusHover }
                    Tip { text: Theme.gitStatusName(row.status); shown: statusHover.hovered }
                    color: Theme.gitColor(row.status)
                    font.family: "JetBrains Mono"
                    font.pixelSize: 12
                    font.weight: Font.Bold
                }
            }
            Row {
                id: actions
                anchors { right: parent.right; rightMargin: 38; verticalCenter: parent.verticalCenter }
                // Always laid out so a click lands on the button the pointer is over;
                // only shown while the row is hovered.
                opacity: row.hovered ? 1 : 0
                spacing: 0
                IconButton {
                    visible: !row.staged
                    size: 24
                    icon: Icons.undo
                    tooltip: row.status === "U" ? "Delete file" : "Discard changes"
                    onClicked: {
                        const rel = row.rel   // captured now: a refresh may recreate this row while the dialog is open
                        const untracked = row.status === "U"
                        confirm.ask("Discard changes?",
                                    untracked ? "Delete the untracked file " + row.name + "? This can't be undone."
                                              : "Discard your changes to " + row.name + "? This can't be undone.",
                                    untracked ? "Delete file" : "Discard", () => gv.git.discard([rel]))
                    }
                }
                IconButton {
                    size: 24
                    icon: row.staged ? Icons.minus : Icons.plus
                    tooltip: row.staged ? "Unstage" : "Stage"
                    onClicked: row.staged ? gv.git.unstage([row.rel]) : gv.git.stage([row.rel])
                }
            }
        }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.NoButton
            onWheel: (w) => {
                const dy = w.pixelDelta.y !== 0 ? w.pixelDelta.y * 2.4 : w.angleDelta.y / 120 * 180
                changes.contentY = Math.max(0, Math.min(changes.contentHeight - changes.height, changes.contentY - dy))
            }
        }
    }
    Text {
        visible: gv.git.isRepo && changes.count === 0
        anchors.top: controlsCol.bottom
        anchors.topMargin: 30
        anchors.horizontalCenter: parent.horizontalCenter
        text: "No changes"
        color: Theme.comment
        font.family: Theme.uiFont
        font.pixelSize: 13
    }
}
