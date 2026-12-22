import QtQuick
import Editori.Core

// Switches the bottom panel between the terminal and the problems.
Row {
    id: root
    property string current: "terminal"
    signal selected(string view)
    spacing: 4

    component ViewButton: Rectangle {
        id: button
        property string view
        property string icon
        property color accent
        property string tooltip
        property int count: 0
        readonly property bool isCurrent: root.current === view
        width: count > 0 ? label.x + label.implicitWidth + 11 : 30
        height: 30
        radius: 10
        color: isCurrent ? Theme.tint(accent, 0.14) : mouse.containsMouse ? Theme.surface : "transparent"
        Behavior on color { ColorAnimation { duration: Theme.durFast } }
        SvgIcon { x: 7; anchors.verticalCenter: parent.verticalCenter; width: 16; height: 16; path: button.icon; color: button.isCurrent ? button.accent : Theme.muted }
        Text {
            id: label
            visible: button.count > 0
            x: 28
            anchors.verticalCenter: parent.verticalCenter
            text: button.count
            color: button.isCurrent ? button.accent : Theme.muted
            font.family: Theme.uiFont
            font.pixelSize: 12
            font.weight: Font.DemiBold
        }
        MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.selected(button.view) }
        Tip { text: button.tooltip; shown: mouse.containsMouse }
    }
    ViewButton { view: "terminal"; icon: Icons.terminal; accent: Theme.green; tooltip: "Terminal" + (KeyMap.hints["terminal.toggle-terminal"] || "") }
    ViewButton {
        view: "problems"
        icon: Icons.warning
        accent: Workspace.lang.errorCount > 0 ? Theme.red : Workspace.lang.warningCount > 0 ? Theme.yellow : Theme.blue
        count: Workspace.lang.errorCount + Workspace.lang.warningCount
        tooltip: "Problems" + (KeyMap.hints["view.show-problems"] || "")
    }
}
