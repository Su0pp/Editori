import QtQuick
import QtQuick.Layouts
import Editori.Core

// Bottom panel with terminal tabs. Each tab keeps its own TerminalView.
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

    function focusTerminal() { if (currentView) currentView.forceActiveFocus() }
    function newTerminal() { Workspace.newTerminal(); Qt.callLater(focusTerminal) }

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
        function onCurrentChanged() {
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

        Rectangle {
            Layout.preferredWidth: 30; Layout.preferredHeight: 30
            radius: 10
            color: Theme.tint(Theme.green, 0.14)
            SvgIcon { anchors.centerIn: parent; width: 16; height: 16; path: Icons.terminal; color: Theme.green }
        }
        ListView {
            id: tabs
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            orientation: ListView.Horizontal
            spacing: 4
            clip: true
            interactive: false
            model: panel.terms
            delegate: Item {
                id: tab
                required property int index
                required property string title
                readonly property bool current: index === panel.terms.currentIndex
                readonly property bool hovered: tabMouse.containsMouse || closeMouse.containsMouse
                width: tabRow.implicitWidth + 24
                height: 32
                y: 1
                Rectangle {
                    anchors.fill: parent
                    radius: height / 2
                    color: tab.current ? Theme.tint(Theme.green, panel.terminalFocused ? 0.16 : 0.09)
                         : tab.hovered ? Theme.surface : "transparent"
                    Behavior on color { ColorAnimation { duration: Theme.durFast } }
                }
                Row {
                    id: tabRow
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: tab.title !== "" ? tab.title : "terminal"
                        color: tab.current ? Theme.green : Theme.muted
                        font.family: Theme.uiFont
                        font.pixelSize: 12
                        font.weight: tab.current ? Font.DemiBold : Font.Medium
                        elide: Text.ElideRight
                        width: Math.min(implicitWidth, 200)
                    }
                    Rectangle {
                        width: 18; height: 18
                        radius: 9
                        anchors.verticalCenter: parent.verticalCenter
                        opacity: tab.hovered || tab.current ? 1 : 0
                        color: closeMouse.containsMouse ? Theme.surfaceHigh : "transparent"
                        SvgIcon { anchors.centerIn: parent; width: 13; height: 13; path: Icons.close; color: closeMouse.containsMouse ? Theme.fg : Theme.muted }
                        MouseArea { id: closeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: panel.terms.close(tab.index) }
                        Tip { text: "Close terminal"; shown: closeMouse.containsMouse }
                    }
                }
                MouseArea {
                    id: tabMouse
                    anchors.fill: parent
                    anchors.rightMargin: 28
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                    onClicked: (m) => {
                        if (m.button === Qt.MiddleButton) panel.terms.close(tab.index)
                        else { panel.terms.currentIndex = tab.index; panel.focusTerminal() }
                    }
                }
            }
        }
        IconButton { icon: Icons.plus; tooltip: "New terminal (Ctrl+Shift+`)"; size: 30; onClicked: panel.newTerminal() }
        IconButton { icon: Icons.chevron; iconRotation: 90; tooltip: "Hide terminal (Ctrl+`)"; size: 30; onClicked: panel.hideRequested() }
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
                property alias view: tv
                anchors.fill: parent
                visible: index === panel.terms.currentIndex
                TerminalView {
                    id: tv
                    anchors.fill: parent
                    anchors.rightMargin: 12
                    session: holder.session
                    autoResize: panel.settled
                    baseFontSize: Prefs.terminalFontSize
                    scrollSpeed: Prefs.scrollSpeed
                    cursorColor: Theme.blue
                    selectionColor: Theme.selection
                }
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
