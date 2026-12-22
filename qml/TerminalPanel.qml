import QtQuick
import QtQuick.Layouts
import Editori.Core

// Bottom panel with terminal tabs, each with one or more panes side by side. Every pane keeps its own TerminalView.
Rectangle {
    id: panel
    readonly property var terms: Workspace.terminals
    readonly property var currentView: {
        views.count  // re-evaluate when views are created/destroyed
        const it = terms.currentIndex >= 0 ? views.itemAt(terms.currentIndex) : null
        return it ? it.view : null
    }
    readonly property bool terminalFocused: currentView !== null && currentView.activeFocus
    property bool settled: true   // false while the panel animates or is hidden: no pty resizing
    signal hideRequested()
    signal viewSelected(string view)
    signal taskRequested()
    signal fileRequested(string path, int line, int col)   // 1-based, 0 when not known
    property bool draggingEdge: false
    property bool hadFocus: false   // the pane being closed had the keyboard

    function focusTerminal() { if (currentView) currentView.forceActiveFocus() }
    function newTerminal() { Workspace.newTerminal(); Qt.callLater(focusTerminal) }

    readonly property bool split: terms.currentPanes > 1
    function movePane(step) { terms.movePane(step); Qt.callLater(focusTerminal) }
    function splitTerminal() {
        if (terms.count === 0) Workspace.newTerminal()
        else terms.split(terms.currentIndex)
        Qt.callLater(focusTerminal)
    }

    radius: Theme.radiusPanel
    color: Theme.panel
    clip: true
    border.width: 1
    border.color: terminalFocused ? Theme.tint(Theme.blue, 0.28) : "transparent"
    Behavior on border.color { ColorAnimation { duration: Theme.durMed } }

    Connections {
        target: panel.terms
        // Follow a tab change with focus only if the focus was already in the panel (or was lost
        // because the focused tab closed); never steal it from the editor.
        function onRowsAboutToBeRemoved() { panel.hadFocus = panel.hadFocus || panel.terminalFocused }
        function onCurrentChanged() {
            if (panel.hadFocus) {
                panel.hadFocus = false
                if (panel.visible) Qt.callLater(panel.focusTerminal)
                return
            }
            const f = panel.Window.activeFocusItem
            let inside = !f || f === panel.Window.contentItem
            for (let p = f; p && !inside; p = p.parent) if (p === panel) inside = true
            if (inside && panel.visible) Qt.callLater(panel.focusTerminal)
        }
    }

    RowLayout {
        id: header
        anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 12; rightMargin: 10; topMargin: 6 }
        height: 40
        spacing: 6

        BottomTabs { current: "terminal"; onSelected: (v) => panel.viewSelected(v) }
        Flickable {
            id: tabs
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            contentWidth: tabRow.width
            contentHeight: height
            boundsBehavior: Flickable.StopAtBounds
            interactive: false
            clip: true
            // Keeps the tab in use in sight.
            function show(item) {
                if (item.x < contentX) contentX = item.x
                else if (item.x + item.width > contentX + width) contentX = Math.max(0, item.x + item.width - width)
            }
            onContentWidthChanged: contentX = Math.max(0, Math.min(contentX, contentWidth - width))
            WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (e) => tabs.contentX = Math.max(0, Math.min(tabs.contentX - e.angleDelta.y / 2 - e.angleDelta.x / 2, tabs.contentWidth - tabs.width))
            }
            Row {
                id: tabRow
                spacing: 4
                Repeater {
                    model: panel.terms
                    delegate: TerminalTab {
                        required property bool first   // the tab's first pane stands for it
                        visible: first
                        y: 1
                        terms: panel.terms
                        focused: panel.terminalFocused
                        onChosen: { panel.terms.showTab(tab); Qt.callLater(panel.focusTerminal) }
                        onCurrentChanged: if (current && first) Qt.callLater(tabs.show, this)
                        onWidthChanged: if (current && first) Qt.callLater(tabs.show, this)
                    }
                }
            }
        }
        IconButton { icon: Icons.play; tooltip: "Run a task" + (KeyMap.hints["tasks.run-task"] || ""); size: 30; onClicked: panel.taskRequested() }
        IconButton { visible: panel.terms.canSplit; icon: Icons.split; tooltip: "Split terminal" + (KeyMap.hints["terminal.split-terminal"] || ""); size: 30; onClicked: panel.splitTerminal() }
        IconButton { icon: Icons.plus; tooltip: "New terminal" + (KeyMap.hints["terminal.new-terminal"] || ""); size: 30; onClicked: panel.newTerminal() }
        IconButton { icon: Icons.chevron; iconRotation: 90; tooltip: "Hide terminal" + (KeyMap.hints["terminal.toggle-terminal"] || ""); size: 30; onClicked: panel.hideRequested() }
    }

    Item {
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom; leftMargin: 4; rightMargin: 4; bottomMargin: 6 }
        Repeater {
            id: views
            model: panel.terms
            delegate: Item {
                id: holder
                required property int index
                required property var session
                required property int tab
                required property int panes
                required property real offset
                required property real share
                readonly property bool last: offset + share > 0.999
                property alias view: tv
                x: Math.round(parent.width * offset)
                width: Math.round(parent.width * (offset + share)) - x
                height: parent.height
                visible: tab === panel.terms.currentTab
                clip: true
                TerminalView {
                    id: tv
                    anchors.fill: parent
                    anchors.rightMargin: 12
                    session: holder.session
                    autoResize: panel.settled && !panel.draggingEdge
                    baseFontSize: Prefs.terminalFontSize
                    scrollSpeed: Prefs.scrollSpeed
                    cursorColor: Theme.blue
                    selectionColor: Theme.selection
                    linkColor: Theme.cyan
                    opacity: holder.panes > 1 && holder.index !== panel.terms.currentIndex ? 0.62 : 1
                    Behavior on opacity { NumberAnimation { duration: Theme.durFast } }
                    onActiveFocusChanged: if (activeFocus) panel.terms.currentIndex = holder.index
                    onFileRequested: (path, line, col) => panel.fileRequested(path, line, col)
                    onUrlRequested: (url) => Qt.openUrlExternally(url)
                }
                Item {   // the tooltip hangs from the link itself
                    x: tv.linkRect.x; y: tv.linkRect.y
                    width: tv.linkRect.width; height: tv.linkRect.height
                    Tip { text: tv.linkHint; shown: tv.linkHint !== ""; delay: 700; y: -height - 4 }
                }
                IconButton {
                    visible: holder.panes > 1 && paneHover.hovered
                    anchors { right: parent.right; top: parent.top; rightMargin: 14; topMargin: 2 }
                    size: 24
                    icon: Icons.close
                    tooltip: "Close this pane" + (KeyMap.hints["terminal.close-terminal"] || "")
                    onClicked: panel.terms.close(holder.index)
                }
                HoverHandler { id: paneHover }
                // Scrollback indicator
                Rectangle {
                    visible: tv.scrollbackLines > 0
                    anchors.right: parent.right
                    anchors.rightMargin: 3
                    width: 5
                    radius: 2.5
                    color: Theme.tint(Theme.outline, tv.scrollOffset > 0 ? 1 : 0.5)
                    readonly property real total: tv.scrollbackLines + 1
                    height: Math.max(24, parent.height / Math.max(1, total / 6))
                    y: (parent.height - height) * (1 - tv.scrollOffset / Math.max(1, tv.scrollbackLines))
                }
            }
        }
        // Drag handles between panes
        Repeater {
            model: panel.terms
            delegate: MouseArea {
                id: edge
                required property int index
                required property int tab
                required property real offset
                required property real share
                visible: tab === panel.terms.currentTab && offset + share < 0.999
                x: Math.round(parent.width * (offset + share)) - 5
                width: 10
                height: parent.height
                hoverEnabled: true
                cursorShape: Qt.SplitHCursor
                property real startX
                property real startShare
                onPressed: (m) => { startX = mapToItem(null, m.x, 0).x; startShare = share; panel.draggingEdge = true }
                onPositionChanged: (m) => {
                    if (pressed) panel.terms.moveEdge(index, startShare + (mapToItem(null, m.x, 0).x - startX) / parent.width - share)
                }
                onReleased: panel.draggingEdge = false
                onCanceled: panel.draggingEdge = false
                Component.onDestruction: if (pressed) panel.draggingEdge = false
                Rectangle {
                    anchors.centerIn: parent
                    width: edge.containsMouse || edge.pressed ? 3 : 1
                    height: parent.height - 12
                    radius: 1.5
                    color: edge.containsMouse || edge.pressed ? Theme.blue : Theme.surfaceHigh
                }
            }
        }
        Text {
            visible: panel.terms.count === 0
            anchors.centerIn: parent
            text: "No terminals. Press + to open one."
            color: Theme.comment
            font.family: Theme.uiFont
            font.pixelSize: 13
        }
    }
}
