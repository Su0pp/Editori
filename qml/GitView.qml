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
    signal mergePickerRequested()
    signal stashRequested()
    readonly property var repos: Workspace.repos
    property bool history: false       // showing commits instead of changes

    function showHistory(path) {
        if (path !== "") {
            const repo = repos.repoOf(path)
            if (!repo) { Workspace.setNotice("This file isn't inside a git repository."); return }
            repos.select(repo)
            Workspace.gitLog.file = repo.relativePath(path)
        } else Workspace.gitLog.file = ""
        history = true
    }
    function amend(git) {
        if (git.amending) { git.cancelAmend(); return }
        if (!git.headIsPushed()) { git.beginAmend(); focusMessage(); return }
        confirm.ask("Amend a pushed commit?", "The last commit is already on the remote. After amending it, a normal push will be refused.", "Amend anyway",
                    () => { git.beginAmend(); focusMessage() })
    }
    function undoCommit(git) {
        confirm.ask("Undo the last commit?", (git.headIsPushed() ? "It's already on the remote, so your branch will be behind it. " : "") + "Its changes stay, ready to commit again.",
                    "Undo commit", () => git.undoCommit())
    }
    function markResolved(path, name) {
        if (!Workspace.markResolved(path, false))
            confirm.ask("Conflicts left in " + name, "The file still has conflict markers (<<<<<<<). Stage it as it is?", "Stage anyway", () => Workspace.markResolved(path, true))
    }
    function takeSide(git, rel, name, ours) {
        confirm.ask("Take one whole version of " + name + "?", "The other version is dropped, and so is anything you've resolved in the file so far, saved or not.", "Use it", () => Workspace.takeSide(git, rel, ours))
    }
    function discardFile(git, rel, name, untracked) {
        confirm.ask("Discard changes?",
                    untracked ? "Delete the untracked file " + name + "? This can't be undone." : "Discard your changes to " + name + "? This can't be undone.",
                    untracked ? "Delete file" : "Discard", () => git.discard([rel]))
    }
    ActionMenu { id: menu }

    function focusMessage() { message.forceActiveFocus() }
    function commit() {
        const git = gv.git, text = message.text   // dialogs act on what was asked about, even if the view has moved on
        if (git.canContinue) { git.continueOperation(); return }
        if (!git.amending && git.operation === "" && git.stagedCount === 0 && git.changeCount > 0) {
            // Nothing staged: stage everything, then commit (asks first).
            confirm.ask("Stage all and commit?",
                        "There are no staged changes. Stage all " + git.changeCount + " changed files and commit them?",
                        "Stage all & commit", () => { git.stageAll(); git.commit(text, false) })
            return
        }
        git.commit(text, false)
    }

    ConfirmDialog { id: confirm }
    Timer { id: flashTimer; interval: 2500; onTriggered: gv.flash = "" }
    Connections {
        target: gv.git
        function onDraftChanged() { if (message.text !== gv.git.draft) message.text = gv.git.draft }
    }
    onGitChanged: message.text = git.draft   // each repository has its own
    Connections {
        target: gv.repos
        function onOperationFinished(repo, ok, msg) {
            const where = repo !== gv.git && gv.repos.count > 1 ? repo.label + ": " : ""
            if (!ok) { Workspace.setNotice(where + msg); return }
            gv.flash = where + msg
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

        // Repositories, when there's more than one
        ListView {
            id: repoList
            visible: gv.repos.count > 1
            Layout.fillWidth: true
            Layout.leftMargin: -4
            Layout.rightMargin: -4
            Layout.preferredHeight: Math.min(count, 5) * 30
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: gv.repos.list
            delegate: Rectangle {
                id: repoRow
                required property var modelData
                readonly property bool isCurrent: modelData === gv.git
                readonly property int n: modelData ? modelData.stagedCount + modelData.changeCount : 0
                width: ListView.view.width
                height: 28
                radius: 14
                color: isCurrent ? Theme.tint(Theme.orange, 0.13) : repoMouse.containsMouse ? Theme.surface : "transparent"
                Behavior on color { ColorAnimation { duration: Theme.durFast } }
                RowLayout {
                    anchors { fill: parent; leftMargin: 11; rightMargin: 10 }
                    spacing: 7
                    SvgIcon { Layout.preferredWidth: 14; Layout.preferredHeight: 14; path: Icons.git; color: repoRow.isCurrent ? Theme.orange : Theme.muted }
                    Text {
                        Layout.fillWidth: true
                        elide: Text.ElideLeft
                        text: repoRow.modelData ? repoRow.modelData.label : ""
                        color: repoRow.isCurrent ? Theme.fg : Theme.fgDim
                        font.family: Theme.uiFont
                        font.pixelSize: 13
                        font.weight: repoRow.isCurrent ? Font.DemiBold : Font.Normal
                    }
                    Text { Layout.maximumWidth: 90; elide: Text.ElideRight; text: repoRow.modelData ? repoRow.modelData.branch : ""; color: Theme.comment; font.family: Theme.uiFont; font.pixelSize: 11 }
                    Text { visible: !!repoRow.modelData && repoRow.modelData.ahead > 0; text: "↑" + (repoRow.modelData ? repoRow.modelData.ahead : 0); color: Theme.cyan; font.family: Theme.uiFont; font.pixelSize: 11 }
                    Text { visible: repoRow.n > 0; text: repoRow.n; color: Theme.orange; font.family: Theme.uiFont; font.pixelSize: 12; font.weight: Font.DemiBold }
                }
                MouseArea { id: repoMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: gv.repos.select(repoRow.modelData) }
            }
        }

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
            IconButton {
                id: moreButton
                size: 30
                icon: Icons.more
                tooltip: menu.opened ? "" : "More git actions"
                onClicked: {
                    const p = mapToItem(gv, 0, height + 4), git = gv.git
                    menu.show(p.x, p.y, [
                        { text: "Refresh", icon: Icons.refresh, run: () => git.refresh() },
                        { text: "Fetch", icon: Icons.arrowDown, run: () => git.fetch() },
                        { text: "Merge a branch…", icon: Icons.merge, run: () => gv.mergePickerRequested() }, null,
                        { text: "Stash all changes…", icon: Icons.box, run: () => gv.stashRequested() }, null,
                        { text: git.amending ? "Stop amending" : "Amend last commit", icon: Icons.rename, run: () => gv.amend(git) },
                        { text: "Undo last commit", icon: Icons.undo, run: () => gv.undoCommit(git) }])
                }
            }
        }

        // In the middle of a merge or rebase
        Rectangle {
            visible: gv.git.operation !== ""
            Layout.fillWidth: true
            Layout.preferredHeight: opCol.implicitHeight + 18
            radius: Theme.radiusCard
            color: Theme.tint(gv.git.conflictCount > 0 ? Theme.red : Theme.green, 0.1)
            Column {
                id: opCol
                anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: 12 }
                spacing: 7
                Text {
                    width: parent.width
                    wrapMode: Text.WordWrap
                    readonly property string what: gv.git.operation === "merge" ? "Merging" : gv.git.operation === "rebase" ? "Rebasing" : gv.git.operation === "revert" ? "Reverting" : gv.git.operation === "am" ? "Applying patches" : "Cherry-picking"
                    text: what + (gv.git.conflictCount > 0 ? ": " + gv.git.conflictCount + (gv.git.conflictCount === 1 ? " file has" : " files have") + " conflicts to resolve" : gv.git.canContinue ? ": ready to continue" : ": ready to commit")
                    color: Theme.fg
                    font.family: Theme.uiFont
                    font.pixelSize: 13
                }
                MiniButton {
                    accent: Theme.red
                    readonly property string name: gv.git.operation === "am" ? "patches" : gv.git.operation
                    text: "Stop the " + name
                    tooltip: "Go back to how things were before it"
                    onClicked: { const git = gv.git; confirm.ask("Stop the " + name + "?", "Everything goes back to how it was before. Conflicts you've resolved, and other uncommitted edits made since, are lost.", "Stop it", () => git.abortOperation()) }
                }
            }
        }

        // Commit message
        Rectangle {
            visible: !gv.git.canContinue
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
                onHeightChanged: Qt.callLater(message.follow)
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
                    onTextChanged: gv.git.draft = text
                    Component.onCompleted: text = gv.git.draft
                    // Keep the caret in view once the text is taller than the box.
                    function follow() {
                        const c = cursorRectangle
                        if (c.y < msgFlick.contentY) msgFlick.contentY = Math.max(0, c.y)
                        else if (c.y + c.height > msgFlick.contentY + msgFlick.height) msgFlick.contentY = c.y + c.height - msgFlick.height
                    }
                    onCursorRectangleChanged: Qt.callLater(follow)
                    onContentHeightChanged: Qt.callLater(follow)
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
                text: gv.git.canContinue ? "Continue" + (gv.git.operation === "am" ? "" : " " + gv.git.operation) : gv.git.amending ? "Amend commit" : gv.git.operation !== "" ? "Commit " + gv.git.operation
                    : gv.git.stagedCount === 0 && gv.git.changeCount > 0 ? "Commit all" : "Commit"
                kind: gv.git.stagedCount + gv.git.changeCount > 0 || gv.git.amending || gv.git.operation !== "" ? "filled" : "tonal"
                onClicked: gv.commit()
            }
            IconButton {
                visible: gv.git.amending
                size: 32
                icon: Icons.close
                tooltip: "Stop amending"
                onClicked: gv.git.cancelAmend()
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

        // Changes or history
        Row {
            Layout.fillWidth: true
            spacing: 4
            Repeater {
                model: [["Changes", false], ["History", true]]
                delegate: Rectangle {
                    id: tab
                    required property var modelData
                    readonly property bool on: gv.history === modelData[1]
                    width: tabText.implicitWidth + 22
                    height: 26
                    radius: 13
                    color: on ? Theme.tint(Theme.blue, 0.16) : tabMouse.containsMouse ? Theme.surface : "transparent"
                    Behavior on color { ColorAnimation { duration: Theme.durFast } }
                    Text { id: tabText; anchors.centerIn: parent; text: tab.modelData[0]; color: tab.on ? Theme.blue : Theme.muted; font.family: Theme.uiFont; font.pixelSize: 12; font.weight: Font.DemiBold }
                    MouseArea { id: tabMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: gv.history = tab.modelData[1] }
                }
            }
        }
    }

    HistoryView {
        visible: gv.git.isRepo && gv.history
        active: visible && gv.visible
        anchors { left: parent.left; right: parent.right; top: controlsCol.bottom; bottom: parent.bottom; topMargin: 8 }
    }

    property string wantedStash: ""
    signal filesRequested(string title, var files)   // [{label, run}]
    Connections {
        target: gv.git
        function onCommitFilesReady(oid, files) {
            if (oid !== gv.wantedStash) return
            gv.wantedStash = ""
            const git = gv.git
            gv.filesRequested("Files in this stash", files.map(f => ({ label: f.rel, run: () => Workspace.openCommitDiff(git, f.oid, f.rel, f.orig) })))
        }
    }

    ListView {
        id: changes
        visible: gv.git.isRepo && !gv.history
        footer: Column {   // stashes
            id: stashCol
            property bool open: true
            width: ListView.view ? ListView.view.width : 0
            visible: gv.git.stashes.length > 0
            height: visible ? implicitHeight : 0
            Item {
                width: parent.width
                height: 34
                Text { x: 18; anchors.verticalCenter: parent.verticalCenter; text: "STASHES   " + gv.git.stashes.length; color: Theme.muted; font.family: Theme.uiFont; font.pixelSize: 11; font.weight: Font.DemiBold; font.letterSpacing: 0.6 }
                IconButton { anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter } size: 26; icon: Icons.chevron; iconRotation: stashCol.open ? 90 : 0; tooltip: stashCol.open ? "Fold" : "Unfold"; onClicked: stashCol.open = !stashCol.open }
            }
            Repeater {
                model: stashCol.open ? gv.git.stashes : []
                delegate: Item {
                    id: stashRow
                    required property var modelData
                    width: stashCol.width
                    height: 30
                    HoverHandler { id: stashHover }
                    function use(action) { gv.git.useStash(modelData.ref, modelData.oid, action) }
                    Rectangle { anchors { fill: parent; leftMargin: 8; rightMargin: 8; topMargin: 1; bottomMargin: 1 } radius: height / 2; color: stashHover.hovered ? Theme.surface : "transparent" }
                    SvgIcon { x: 22; width: 14; height: 14; anchors.verticalCenter: parent.verticalCenter; path: Icons.box; color: Theme.magenta }
                    Text {
                        id: stashText
                        anchors { left: parent.left; leftMargin: 43; right: parent.right; rightMargin: stashHover.hovered ? 92 : 18; verticalCenter: parent.verticalCenter }
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: stashRow.modelData.text.replace(/^(WIP on|On) ([^:]+): /, "")
                        color: Theme.fgDim
                        font.family: Theme.uiFont
                        font.pixelSize: 13
                    }
                    MouseArea { id: stashMouse; anchors.fill: parent; hoverEnabled: true; onClicked: { gv.wantedStash = stashRow.modelData.oid; gv.git.listStashFiles(stashRow.modelData.oid) } Tip { text: stashRow.modelData.text + "\nClick to see its files"; shown: stashMouse.containsMouse; delay: 700 } }
                    Row {
                        anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                        visible: stashHover.hovered
                        IconButton { size: 24; icon: Icons.check; tooltip: "Apply and remove from the list"; onClicked: stashRow.use("pop") }
                        IconButton { size: 24; icon: Icons.copy; tooltip: "Apply, but keep it here"; onClicked: stashRow.use("apply") }
                        IconButton { size: 24; icon: Icons.trash; tooltip: "Delete"; onClicked: { const row = stashRow.modelData, git = gv.git; confirm.ask("Delete this stash?", "“" + stashText.text + "” will be gone for good.", "Delete", () => git.useStash(row.ref, row.oid, "drop")) } }
                    }
                }
            }
        }
        anchors { left: parent.left; right: parent.right; top: controlsCol.bottom; bottom: parent.bottom; topMargin: 8 }
        clip: true
        model: gv.git.changesModel
        boundsBehavior: Flickable.StopAtBounds
        section.property: "section"
        section.delegate: Item {
            id: sec
            required property string section
            readonly property bool stagedSection: section === "Staged Changes"
            readonly property bool conflictSection: section === "Merge Conflicts"
            width: ListView.view.width
            height: 34
            Text {
                x: 18
                anchors.verticalCenter: parent.verticalCenter
                text: sec.section.toUpperCase() + "   " + (sec.stagedSection ? gv.git.stagedCount : sec.conflictSection ? gv.git.conflictCount : gv.git.changeCount - gv.git.conflictCount)
                color: sec.conflictSection ? Theme.red : Theme.muted
                font.family: Theme.uiFont
                font.pixelSize: 11
                font.weight: Font.DemiBold
                font.letterSpacing: 0.6
            }
            IconButton {
                visible: !sec.conflictSection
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
            readonly property bool conflict: status === "C"
            function openMenu(m) {
                const rel = row.rel, path = row.path, name = row.name, staged = row.staged, status = row.status, git = gv.git
                const acts = row.conflict ? [
                    { text: "Open", icon: Icons.file, run: () => gv.openFile(path) },
                    { text: "Mark as resolved", icon: Icons.check, run: () => gv.markResolved(path, name) }, null,
                    { text: git.operation === "rebase" ? "Use the version from below" : "Use our version", icon: Icons.arrowUp, run: () => gv.takeSide(git, rel, name, true) },
                    { text: git.operation === "rebase" ? "Use the commit's version" : "Use their version", icon: Icons.arrowDown, run: () => gv.takeSide(git, rel, name, false) }
                ] : [
                    { text: "Show changes", icon: Icons.git, run: () => gv.openDiff(path, staged) },
                    { text: "Open file", icon: Icons.file, run: () => gv.openFile(path) }, null,
                    staged ? { text: "Unstage", icon: Icons.minus, run: () => git.unstage([rel]) } : { text: "Stage", icon: Icons.plus, run: () => git.stage([rel]) }]
                if (!row.conflict && !staged) acts.push({ text: status === "U" ? "Delete file" : "Discard changes", icon: Icons.undo, danger: true, run: () => gv.discardFile(git, rel, name, status === "U") })
                acts.push(null)
                if (status !== "U") acts.push({ text: "File history", icon: Icons.clock, run: () => gv.showHistory(path) })
                acts.push({ text: "Copy path", icon: Icons.copy, run: () => Workspace.copyText(path) })
                const p = rowMouse.mapToItem(gv, m.x, m.y)
                menu.show(p.x, p.y, acts)
            }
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
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: (m) => { if (m.button === Qt.RightButton) row.openMenu(m); else if (row.conflict) gv.openFile(row.path); else gv.openDiff(row.path, row.staged) }
                onDoubleClicked: (m) => { if (m.button === Qt.LeftButton) gv.openFile(row.path) }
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
                    visible: !row.staged && !row.conflict
                    size: 24
                    icon: Icons.undo
                    tooltip: row.status === "U" ? "Delete file" : "Discard changes"
                    onClicked: gv.discardFile(gv.git, row.rel, row.name, row.status === "U")
                }
                IconButton {
                    size: 24
                    icon: row.conflict ? Icons.check : row.staged ? Icons.minus : Icons.plus
                    tooltip: row.conflict ? "Mark as resolved" : row.staged ? "Unstage" : "Stage"
                    onClicked: row.conflict ? gv.markResolved(row.path, row.name) : row.staged ? gv.git.unstage([row.rel]) : gv.git.stage([row.rel])
                }
            }
        }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.NoButton
            onWheel: (w) => {
                const dy = w.pixelDelta.y !== 0 ? w.pixelDelta.y * 2.4 : w.angleDelta.y / 120 * 180
                changes.contentY = Math.max(changes.originY, Math.min(changes.originY + Math.max(0, changes.contentHeight - changes.height), changes.contentY - dy))
            }
        }
    }
    Text {
        visible: gv.git.isRepo && !gv.history && changes.count === 0 && gv.git.stashes.length === 0
        anchors.top: controlsCol.bottom
        anchors.topMargin: 30
        anchors.horizontalCenter: parent.horizontalCenter
        text: "No changes"
        color: Theme.comment
        font.family: Theme.uiFont
        font.pixelSize: 13
    }
}
