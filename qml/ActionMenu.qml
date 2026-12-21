import QtQuick
import QtQuick.Controls
import Editori.Core

// Right-click menu. show(x, y, [{ text, icon, danger, run } or null for a divider]) in the parent's coordinates.
Popup {
    id: root
    property var actions: []
    property int current: -1
    function show(px, py, list) {
        actions = list
        current = -1
        x = px; y = py
        open()
    }
    function run(i) { const a = actions[i]; if (a) { close(); a.run() } }
    function step(d) {
        let i = current
        do { i = (i + d + actions.length) % actions.length } while (!actions[i])
        current = i
    }
    width: 236
    padding: 7
    margins: 8
    focus: true
    background: Rectangle { radius: 18; color: Theme.surface; border.color: Theme.outline }
    enter: Transition {
        NumberAnimation { property: "scale"; from: 0.92; to: 1; duration: Theme.durFast; easing.type: Easing.OutBack }
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 100 }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 90 } }
    contentItem: Column {
        focus: true
        Keys.onUpPressed: root.step(-1)
        Keys.onDownPressed: root.step(1)
        Keys.onReturnPressed: root.run(root.current)
        Keys.onEnterPressed: root.run(root.current)
        Repeater {
            model: root.actions
            delegate: Item {
                id: item
                required property int index
                required property var modelData
                width: root.availableWidth
                height: modelData ? 32 : 9
                Rectangle { visible: !item.modelData; anchors.centerIn: parent; width: parent.width - 16; height: 1; color: Theme.surfaceHigh }
                Rectangle {
                    visible: !!item.modelData
                    anchors.fill: parent
                    radius: 11
                    color: root.current === item.index ? Theme.tint(item.modelData && item.modelData.danger ? Theme.red : Theme.blue, 0.16) : "transparent"
                }
                SvgIcon {
                    visible: !!item.modelData
                    x: 10; width: 16; height: 16
                    anchors.verticalCenter: parent.verticalCenter
                    path: item.modelData ? item.modelData.icon : ""
                    color: item.modelData && item.modelData.danger ? Theme.red : Theme.muted
                }
                Text {
                    x: 36
                    anchors.verticalCenter: parent.verticalCenter
                    text: item.modelData ? item.modelData.text : ""
                    color: item.modelData && item.modelData.danger ? Theme.red : Theme.fg
                    font.family: Theme.uiFont
                    font.pixelSize: 13
                }
                MouseArea { anchors.fill: parent; enabled: !!item.modelData; hoverEnabled: true; onEntered: root.current = item.index; onClicked: root.run(item.index) }
            }
        }
    }
}
