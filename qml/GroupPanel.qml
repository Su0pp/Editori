import QtQuick
import QtQuick.Layouts
import Editori.Core

// One editor group: tab strip, breadcrumb and a CodeView per tab.
Rectangle {
    id: panel
    required property var group
    property int groupIndex
    readonly property bool isActive: Workspace.activeGroupIndex === groupIndex
    readonly property var currentFile: group ? group.currentFile : null
    readonly property var currentView: {
        editors.count  // re-evaluate when tab editors are created/destroyed
        if (!group || group.currentIndex < 0) return null
        const it = editors.itemAt(group.currentIndex)
        return it ? it.view : null
    }
    signal closeRequested(int groupIndex, int index)
    signal splitRequested()
    ConfirmDialog { id: partConfirm }

    radius: Theme.radiusPanel
    color: Theme.panel
    clip: true
    border.width: 1
    border.color: isActive && Workspace.groupCount > 1 ? Theme.tint(Theme.blue, 0.28) : "transparent"
    Behavior on border.color { ColorAnimation { duration: Theme.durMed } }

    function openFind(withReplace) { findBar.show(withReplace) }
    function renameSymbol() {
        const it = group ? editors.itemAt(group.currentIndex) : null
        if (it) it.beginRename()
    }
    // Where each tab is, for the saved session.
    function viewStates() {
        const out = []
        for (let i = 0; i < editors.count; ++i) {
            const v = editors.itemAt(i) ? editors.itemAt(i).view : null
            out.push(v ? { line: v.caretLine(), col: v.caretColumn(), y: Math.round(v.contentY) } : {})
        }
        return out
    }
    function findNext() { if (findCtl.pattern !== "") findCtl.next(); else findBar.show(false) }
    function findPrevious() { if (findCtl.pattern !== "") findCtl.previous(); else findBar.show(false) }

    FindController {
        id: findCtl
        document: panel.currentFile ? panel.currentFile.document : null
        active: findBar.shown
    }
    Shortcut {
        sequence: "Escape"
        enabled: findBar.shown && (findBar.hasFocus || (panel.currentView !== null && panel.currentView.activeFocus))
        onActivated: { findBar.hide(); panel.focusEditor() }
    }

    function focusEditor() {
        if (!isActive || !group) return
        const it = editors.itemAt(group.currentIndex)
        const target = it ? it.view || it.picture : null
        if (target && !target.activeFocus) target.forceActiveFocus()
    }

    Connections {
        target: panel.group
        function onCurrentChanged() { if (panel.isActive) Qt.callLater(panel.focusEditor) }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        visible: panel.group && panel.group.count > 0

        RowLayout {
            Layout.fillWidth: true
            spacing: 0
            TabStrip {
                Layout.fillWidth: true
                group: panel.group
                groupIndex: panel.groupIndex
                groupActive: panel.isActive
                onCloseRequested: (i) => panel.closeRequested(panel.groupIndex, i)
            }
            IconButton {
                Layout.rightMargin: 10
                visible: Workspace.groupCount < 3
                icon: Icons.split
                tooltip: "Split editor" + (KeyMap.hints["view.split-editor-right"] || "")
                size: 34
                onClicked: { Workspace.focusGroup(panel.groupIndex); panel.splitRequested() }
            }
        }

        // Breadcrumb
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 26
            Layout.rightMargin: 16
            Layout.bottomMargin: 6
            readonly property string rel: panel.currentFile ? (panel.currentFile.isUntitled ? panel.currentFile.name
                                                                : Workspace.relativePath(panel.currentFile.path)) : ""
            text: rel.split("/").join("  ›  ")
            elide: Text.ElideMiddle
            color: Theme.comment
            font.family: Theme.uiFont
            font.pixelSize: 12
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            FindBar {
                id: findBar
                z: 10
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.rightMargin: 22
                finder: findCtl
                view: panel.currentView
            }
            Repeater {
                id: editors
                model: panel.group
                delegate: Item {
                    id: ed
                    required property int index
                    required property var file
                    readonly property var view: file.isImage ? null : code
                    function beginRename() { renameBox.begin() }
                    anchors.fill: parent
                    visible: index === panel.group.currentIndex
                    Component.onCompleted: {
                        const v = Workspace.takeView(panel.groupIndex, file)
                        if (v.path !== undefined || v.untitled !== undefined) code.restoreView(v.line || 0, v.col || 0, v.y || 0)
                    }
                    readonly property var picture: pictureLoader.item
                    Loader {
                        id: pictureLoader
                        anchors.fill: parent
                        active: ed.file.isImage
                        sourceComponent: ImageView { file: ed.file }
                    }
                    CodeView {
                        id: code
                        visible: !ed.file.isImage
                        enabled: !ed.file.isImage && ed.index === panel.group.currentIndex   // a tab that isn't showing never takes keys
                        anchors.fill: parent
                        anchors.rightMargin: mini.visible ? mini.width + 4 : 4
                        baseFontSize: Prefs.fontSize
                        fontFamily: Prefs.editorFont
                        lineSpacing: Prefs.lineSpacing
                        scrollSpeed: Prefs.scrollSpeed
                        document: ed.file.document
                        highlighter: ed.file.highlighter
                        textColor: Theme.fg
                        lineNumberColor: Theme.outline
                        currentLineNumberColor: Theme.fgDim
                        currentLineColor: Theme.surface
                        selectionColor: Theme.selection
                        caretColor: Theme.blue
                        indentGuideColor: Theme.guide
                        findController: findCtl
                        gitGutter: ed.file.gitGutter
                        diagnostics: ed.file.isDiff ? null : ed.file.diagnostics
                        commandKeys: false
                        popupOpen: completionPopup.shown || fixPopup.visible
                        onTyped: (text) => Workspace.lang.typed(ed.file, text)
                        onCompletionRequested: Workspace.lang.triggerCompletion(ed.file)
                        onPopupKey: (key) => fixPopup.visible ? fixPopup.key(key) : completionPopup.key(key)
                        onEscapePressed: Workspace.lang.closeSignature()
                        onDefinitionRequested: Workspace.lang.goToDefinition(ed.file)
                        conflicts: ed.file.isDiff ? null : ed.file.conflicts
                        onChangeBarClicked: (line, x, y) => changeMenu.offer(line, x, y)
                        onHoverAt: (line, col, r) => { if (!ed.file.isDiff) hoverCard.begin(line, col, r) }
                        diffInfo: ed.file.isDiff ? ed.file.diffInfo : null
                        onActiveFocusChanged: {
                            if (activeFocus) Workspace.activeGroupIndex = panel.groupIndex
                            else { Workspace.lang.dismissCompletion(); Workspace.lang.closeFixes(); hoverCard.close() }
                        }
                    }
                    MiniMap {
                        id: mini
                        visible: Prefs.minimap && ed.width > 460 && !ed.file.isImage
                        anchors { top: parent.top; bottom: parent.bottom; right: parent.right; rightMargin: 6 }
                        width: 100
                        view: code
                        sliderColor: Theme.outline
                    }
                    Rectangle {   // lightbulb: the problem on this line can be fixed
                        readonly property bool shown: Workspace.lang.bulbFile === ed.file && code.activeFocus
                        readonly property rect at: { code.contentY; code.lineHeight; return shown ? code.rectAt(Workspace.lang.bulbLine, 0) : Qt.rect(0, 0, 0, 0) }
                        visible: shown && at.y > -at.height / 2 && at.y < code.height - at.height / 2
                        x: 5
                        y: at.y + (at.height - height) / 2
                        width: 20; height: 20; radius: 7
                        color: bulbMouse.containsMouse ? Theme.surfaceHigh : Theme.panel
                        SvgIcon { anchors.centerIn: parent; width: 14; height: 14; path: Icons.bulb; color: Theme.yellow }
                        MouseArea { id: bulbMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { code.forceActiveFocus(); Workspace.lang.requestFixes(ed.file) } }
                        Tip { text: "Quick fix" + (KeyMap.hints["quick-fix"] || ""); shown: bulbMouse.containsMouse }
                    }
                    HoverCard {
                        id: hoverCard
                        view: code
                        file: ed.file
                        onFixRequested: (line, col) => { code.forceActiveFocus(); Workspace.lang.fixesAt(ed.file, line, col) }
                    }
                    Loader { active: ed.file.isDiff; sourceComponent: HunkBar { view: code; file: ed.file; parent: ed; onDiscardRequested: (part, whole) => partConfirm.ask("Discard " + (whole ? "this change?" : "these lines?"), (whole ? "It goes" : "They go") + " back to the staged version in " + ed.file.name.replace(" (changes)", "") + ". If the file is open you can undo it there.", "Discard", () => Workspace.changePart("discard", part)) } }
                    Repeater {
                        model: ed.file.isDiff ? 0 : Math.min(200, ed.file.conflicts.count)
                        delegate: ConflictBar { view: code; conflicts: ed.file.conflicts }
                    }
                    Text {   // who last changed the caret's line
                        id: blameNote
                        readonly property var info: { Workspace.blame.revision; return Prefs.blame && Workspace.blame.file === ed.file && code.activeFocus && code.cursorCount === 1 && code.selectedChars === 0 ? Workspace.blame.at(code.cursorLine - 1) : ({}) }
                        readonly property rect at: { code.contentY; code.contentX; code.lineHeight; code.cursorColumn; return info.text ? code.rectAt(code.cursorLine - 1, 100000) : Qt.rect(0, 0, 0, 0) }
                        visible: !!info.text && width > 90 && at.y > -at.height && at.y < code.height && at.x > code.width - code.textAreaWidth - 1
                        x: at.x + 34
                        y: at.y + (at.height - height) / 2
                        width: Math.min(implicitWidth, code.width - x - 12)
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: info.text || ""
                        color: Theme.comment
                        font.family: Theme.uiFont
                        font.pixelSize: 12
                        font.italic: true
                    }
                    ActionMenu {
                        id: changeMenu
                        function offer(line, px, py) {
                            const f = ed.file, part = Workspace.pickPart(f, line, line, true)
                            if (part === undefined) return
                            show(px + 6, py + 6, [
                                { text: "Stage this change", icon: Icons.plus, run: () => Workspace.changePart("stage", part) },
                                { text: "Discard this change", icon: Icons.undo, danger: true, run: () => Workspace.changePart("discard", part) },
                                null,
                                { text: "Show all changes", icon: Icons.git, run: () => Workspace.openDiff(f.path, false) }])
                        }
                    }
                    SignaturePopup { view: code; file: ed.file }
                    CompletionPopup { id: completionPopup; view: code; file: ed.file }
                    FixPopup { id: fixPopup; view: code; file: ed.file }
                    RenameBox { id: renameBox; view: code; file: ed.file }
                    ScrollPill { view: code; visible: needed && !mini.visible; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.right: parent.right; anchors.bottomMargin: 14; width: 14 }
                    ScrollPill { view: code; horizontal: true; anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.leftMargin: code.width - code.textAreaWidth; anchors.rightMargin: mini.visible ? mini.width + 10 : 16; height: 14 }
                }
            }
        }
        Item { Layout.preferredHeight: 8 }
    }

    // Empty state (only the first group can be empty: splitting needs an open file)
    Column {
        visible: !panel.group || panel.group.count === 0
        anchors.centerIn: parent
        spacing: 18
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 88; height: 88
            radius: 30
            color: Theme.tint(Theme.magenta, 0.12)
            SvgIcon { anchors.centerIn: parent; width: 40; height: 40; path: Icons.code; color: Theme.magenta }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: Workspace.rootPath !== "" ? "Pick a file, or press Ctrl+P" : "Open a folder to start"
            color: Theme.fg
            font.family: Theme.uiFont
            font.pixelSize: 18
            font.weight: Font.DemiBold
        }
        Grid {
            anchors.horizontalCenter: parent.horizontalCenter
            columns: 2
            columnSpacing: 18
            rowSpacing: 8
            Repeater {
                model: [["Go to file", "go-to-file"], ["Command palette", "command-palette"], ["New file", "file.new-file"],
                        ["Open folder", "file.open-folder"], ["Split editor", "view.split-editor-right"], ["Toggle sidebar", "view.toggle-sidebar"]]
                delegate: Row {
                    required property var modelData
                    spacing: 10
                    Text { width: 130; text: modelData[0]; color: Theme.muted; font.family: Theme.uiFont; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter }
                    StatusChip { visible: text !== ""; text: (KeyMap.labels[modelData[1]] || "").split(" / ")[0]; textColor: Theme.fgDim }
                }
            }
        }
    }
}
