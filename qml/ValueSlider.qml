import QtQuick

// M3 Expressive slider: a thick track split around a thin handle, with the value beside it.
Item {
    id: root
    property real from: 0
    property real to: 1
    property real stepSize: 0.1
    property real value: 0
    property string valueText: value.toFixed(1)
    signal moved(real value)
    implicitWidth: 230
    implicitHeight: 40
    activeFocusOnTab: true
    function nudge(d) { moved(Math.max(from, Math.min(to, Math.round((value + d * stepSize) / stepSize) * stepSize))) }
    Keys.onLeftPressed: nudge(-1)
    Keys.onRightPressed: nudge(1)
    Rectangle { anchors.fill: parent; anchors.margins: -4; radius: 12; color: "transparent"; border.width: 2; border.color: Theme.blue; visible: root.activeFocus }
    readonly property real trackWidth: width - 58
    readonly property real hx: (value - from) / (to - from) * trackWidth

    Rectangle { x: 0; width: Math.max(0, root.hx - 6); height: 14; radius: 7; anchors.verticalCenter: parent.verticalCenter; color: Theme.blue }
    Rectangle { x: root.hx + 6; width: Math.max(0, root.trackWidth - x); height: 14; radius: 7; anchors.verticalCenter: parent.verticalCenter; color: Theme.tint(Theme.blue, 0.2) }
    Rectangle { x: root.hx - width / 2; width: mouse.pressed ? 3 : 4; height: 34; radius: 2; anchors.verticalCenter: parent.verticalCenter; color: Theme.blue }
    Text {
        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
        text: root.valueText
        color: Theme.fgDim
        font.family: Theme.uiFont
        font.pixelSize: 13
    }
    MouseArea {
        id: mouse
        width: root.trackWidth
        height: parent.height
        cursorShape: Qt.PointingHandCursor
        preventStealing: true
        function pick(x) {
            const v = root.from + Math.max(0, Math.min(1, x / width)) * (root.to - root.from)
            const r = Math.round(v / root.stepSize) * root.stepSize
            if (Math.abs(r - root.value) > 1e-6) root.moved(r)
        }
        onPressed: (m) => pick(m.x)
        onPositionChanged: (m) => { if (pressed) pick(m.x) }
    }
}
