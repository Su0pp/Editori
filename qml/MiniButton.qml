import QtQuick
import Editori.Core

// Small labelled button for things that float over code or sit in a list.
Rectangle {
    id: root
    property string text
    property string icon
    property color accent: Theme.blue
    property string tooltip
    property bool solid: false     // for over text
    readonly property bool hovered: mouse.containsMouse
    signal clicked()
    implicitWidth: label.x + label.implicitWidth + 10
    implicitHeight: 24
    radius: mouse.pressed ? 8 : height / 2
    color: mouse.containsMouse ? Theme.tint(accent, 0.24) : solid ? Theme.surfaceHigh : Theme.tint(accent, 0.12)
    Behavior on radius { NumberAnimation { duration: Theme.durFast; easing.type: Easing.OutBack } }
    SvgIcon { visible: root.icon !== ""; x: 8; width: 13; height: 13; anchors.verticalCenter: parent.verticalCenter; path: root.icon; color: root.accent }
    Text {
        id: label
        x: root.icon !== "" ? 25 : 10
        anchors.verticalCenter: parent.verticalCenter
        textFormat: Text.PlainText
        text: root.text
        color: root.accent
        font.family: Theme.uiFont
        font.pixelSize: 12
        font.weight: Font.DemiBold
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.clicked() }
    Tip { text: root.tooltip; shown: mouse.containsMouse }
}
