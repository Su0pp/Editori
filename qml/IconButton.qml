import QtQuick
import Editori.Core

// Round icon button with M3 Expressive press morph.
Item {
    id: root
    property string icon
    property color iconColor: Theme.fgDim
    property int size: 36
    property string tooltip
    property real iconRotation: 0    // turns the glyph only, so the tooltip stays put
    signal clicked()
    implicitWidth: size
    implicitHeight: size

    Rectangle {
        id: bg
        anchors.fill: parent
        radius: mouse.pressed ? Theme.radiusSmall : height / 2
        color: mouse.pressed ? Theme.surfaceHigh : mouse.containsMouse ? Theme.surface : "transparent"
        Behavior on radius { NumberAnimation { duration: Theme.durFast; easing.type: Easing.OutBack } }
        Behavior on color { ColorAnimation { duration: Theme.durFast } }
    }
    SvgIcon {
        anchors.centerIn: parent
        width: root.size * 0.5; height: width
        path: root.icon
        rotation: root.iconRotation
        color: mouse.containsMouse ? Theme.fg : root.iconColor
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
    Tip { text: root.tooltip; shown: mouse.containsMouse && !mouse.pressed }
}
