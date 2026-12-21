import QtQuick
import Editori.Core

// M3 switch: the handle grows and shows a check when on, and squishes while pressed.
Item {
    id: root
    property bool checked: false
    signal toggled()
    implicitWidth: 52
    implicitHeight: 32
    activeFocusOnTab: true
    Keys.onSpacePressed: toggled()
    Keys.onReturnPressed: toggled()
    Rectangle { anchors.fill: parent; anchors.margins: -4; radius: height / 2; color: "transparent"; border.width: 2; border.color: Theme.blue; visible: root.activeFocus }
    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: root.checked ? Theme.blue : Theme.surfaceHigh
        border.color: root.checked ? Theme.blue : Theme.outline
        border.width: 2
        Behavior on color { ColorAnimation { duration: Theme.durFast } }
        Rectangle {
            property real d: mouse.pressed ? 28 : root.checked ? 24 : 16
            width: d; height: d; radius: d / 2
            anchors.verticalCenter: parent.verticalCenter
            x: root.checked ? parent.width - d - (32 - d) / 2 : (32 - d) / 2
            color: root.checked ? Theme.onAccent : Theme.muted
            Behavior on x { NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutBack } }
            Behavior on d { NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutBack } }
            SvgIcon {
                anchors.centerIn: parent
                width: 16; height: 16
                path: Icons.check
                color: Theme.blue
                opacity: root.checked ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Theme.durFast } }
            }
        }
    }
    MouseArea { id: mouse; anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: root.toggled() }
}
