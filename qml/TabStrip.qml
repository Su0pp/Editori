import QtQuick
import Editori.Core

// Pill tabs for one editor group: click to switch, middle-click or × to close,
// double-click to keep a preview tab, drag to reorder, wheel to scroll.
Item {
    id: root
    property var group
    property int groupIndex
    property bool groupActive
    signal closeRequested(int index)
    implicitHeight: 52

    ListView {
        id: tabs
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        orientation: ListView.Horizontal
        spacing: 4
        clip: true
        model: root.group
        boundsBehavior: Flickable.StopAtBounds
        interactive: false
        currentIndex: root.group ? root.group.currentIndex : -1
        highlightFollowsCurrentItem: false
        onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)

        displaced: Transition { NumberAnimation { properties: "x"; duration: Theme.durMed; easing.type: Easing.OutBack; easing.overshoot: 1.2 } }

        delegate: Item {
            id: tab
            required property int index
            required property var file
            required property string name
            required property string suffix
            required property bool modified
            required property bool preview
            readonly property bool current: index === tabs.currentIndex
            readonly property bool hovered: tabMouse.containsMouse || closeMouse.containsMouse
            width: row.implicitWidth + 28
            height: 36
            y: (tabs.height - height) / 2

            Rectangle {
                anchors.fill: parent
                radius: tabMouse.pressed ? 12 : height / 2
                color: tab.current ? (root.groupActive ? Theme.tint(Theme.blue, 0.16) : Theme.surfaceHigh)
                     : tab.hovered ? Theme.surface : "transparent"
                Behavior on color { ColorAnimation { duration: Theme.durFast } }
                Behavior on radius { NumberAnimation { duration: Theme.durFast; easing.type: Easing.OutBack } }
            }
            Row {
                id: row
                anchors.verticalCenter: parent.verticalCenter
                x: 14
                spacing: 8
                SvgIcon {
                    width: 14; height: 14
                    anchors.verticalCenter: parent.verticalCenter
                    path: Icons.file
                    color: Theme.fileColor(tab.suffix, tab.name)
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: tab.name
                    color: tab.current ? (root.groupActive ? Theme.blue : Theme.fg) : Theme.muted
                    font.family: Theme.uiFont
                    font.pixelSize: 13
                    font.italic: tab.preview
                    font.weight: tab.current ? Font.DemiBold : Font.Medium
                }
                Item {
                    width: 18; height: 18
                    anchors.verticalCenter: parent.verticalCenter
                    Rectangle {
                        anchors.centerIn: parent
                        width: 8; height: 8; radius: 4
                        color: Theme.orange
                        visible: tab.modified && !tab.hovered
                    }
                    Rectangle {
                        anchors.fill: parent
                        radius: 9
                        visible: tab.hovered || (tab.current && !tab.modified)
                        color: closeMouse.containsMouse ? Theme.surfaceHigh : "transparent"
                        SvgIcon {
                            anchors.centerIn: parent
                            width: 14; height: 14
                            path: Icons.close
                            color: closeMouse.containsMouse ? Theme.fg : Theme.muted
                        }
                    }
                    MouseArea {
                        id: closeMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: root.closeRequested(tab.index)
                    }
                    Tip { text: "Close" + (KeyMap.hints["view.close-editor"] || ""); shown: closeMouse.containsMouse }
                }
            }
            Tip {
                delay: 800
                text: tab.file.isUntitled || tab.file.isDiff ? "" : Workspace.relativePath(tab.file.path)
                shown: tabMouse.containsMouse && !tabMouse.pressed
            }
            MouseArea {
                id: tabMouse
                anchors.fill: parent
                anchors.rightMargin: 34
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                property real pressX
                property bool dragging: false
                onPressed: (m) => {
                    if (m.button === Qt.MiddleButton) return
                    pressX = m.x
                    dragging = false
                    Workspace.activateTab(root.groupIndex, tab.index)
                }
                onPositionChanged: (m) => {
                    if (!pressed || !(m.buttons & Qt.LeftButton)) return
                    if (!dragging && Math.abs(m.x - pressX) > 8) dragging = true
                    if (!dragging) return
                    const p = mapToItem(tabs.contentItem, m.x, height / 2)
                    const target = tabs.indexAt(p.x, p.y)
                    if (target >= 0 && target !== tab.index) root.group.moveTab(tab.index, target)
                }
                onReleased: dragging = false
                onClicked: (m) => { if (m.button === Qt.MiddleButton) root.closeRequested(tab.index) }
                onDoubleClicked: Workspace.pinTab(root.groupIndex, tab.index)
            }
        }

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.NoButton
            onWheel: (w) => {
                const px = w.pixelDelta.y || w.pixelDelta.x
                const d = px !== 0 ? px * 2 : (w.angleDelta.y || w.angleDelta.x) / 120 * 120
                tabs.contentX = Math.max(0, Math.min(tabs.contentWidth - tabs.width, tabs.contentX - d))
            }
        }
    }
}
