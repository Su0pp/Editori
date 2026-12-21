import QtQuick
import Editori.Core

// M3 button: "filled", "tonal" or "text". Corners tighten when pressed.
Item {
    id: root
    property string text
    property string kind: "filled"
    property string icon
    signal clicked()
    implicitHeight: 40
    Keys.onSpacePressed: clicked()
    Keys.onReturnPressed: clicked()
    Rectangle { anchors.fill: parent; anchors.margins: -3; radius: height / 2; color: "transparent"; border.width: 2; border.color: Theme.blue; visible: root.activeFocus }
    implicitWidth: row.implicitWidth + 40

    readonly property color fillColor: kind === "filled" ? Theme.blue
                                     : kind === "tonal" ? Theme.tint(Theme.blue, 0.16) : "transparent"
    readonly property color labelColor: kind === "filled" ? Theme.onAccent : Theme.blue

    Rectangle {
        anchors.fill: parent
        radius: mouse.pressed ? 12 : height / 2
        color: root.fillColor
        Behavior on radius { NumberAnimation { duration: Theme.durFast; easing.type: Easing.OutBack } }
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: root.labelColor
            opacity: mouse.pressed ? 0.16 : mouse.containsMouse ? 0.08 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.durFast } }
        }
    }
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 8
        SvgIcon { visible: root.icon !== ""; width: 18; height: 18; path: root.icon; color: root.labelColor; anchors.verticalCenter: parent.verticalCenter }
        Text {
            text: root.text
            color: root.labelColor
            font.family: Theme.uiFont
            font.pixelSize: 14
            font.weight: Font.DemiBold
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
