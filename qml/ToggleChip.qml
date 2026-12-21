import QtQuick

// Small on/off chip with a monospace label, e.g. "Aa", "ab", ".*".
Rectangle {
    id: root
    property string label
    property bool checked: false
    property string tooltip
    signal toggled()
    implicitWidth: Math.max(28, text.implicitWidth + 12)
    implicitHeight: 26
    radius: mouse.pressed ? 8 : height / 2
    color: checked ? Theme.tint(Theme.blue, 0.22) : mouse.containsMouse ? Theme.surfaceHigh : "transparent"
    border.width: checked ? 1 : 0
    border.color: Theme.tint(Theme.blue, 0.5)
    Behavior on color { ColorAnimation { duration: Theme.durFast } }
    Behavior on radius { NumberAnimation { duration: Theme.durFast; easing.type: Easing.OutBack } }
    Text {
        id: text
        anchors.centerIn: parent
        text: root.label
        color: root.checked ? Theme.blue : Theme.muted
        font.family: "JetBrains Mono"
        font.pixelSize: 12
        font.weight: Font.DemiBold
        font.underline: root.label === "ab"
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: { root.checked = !root.checked; root.toggled() }
    }
    Tip { text: root.tooltip; shown: mouse.containsMouse && !mouse.pressed }
}
