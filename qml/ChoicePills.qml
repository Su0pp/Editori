import QtQuick

// M3 Expressive button group: the chosen pill turns squarer on a filled container.
Row {
    id: root
    property var options: []   // [{ id, label }]
    property var value
    signal picked(var id)
    spacing: 4
    Repeater {
        model: root.options
        delegate: Item {
            id: opt
            required property var modelData
            readonly property bool chosen: modelData.id === root.value
            width: label.implicitWidth + 28
            height: 36
            activeFocusOnTab: true
            Keys.onSpacePressed: root.picked(modelData.id)
            Keys.onReturnPressed: root.picked(modelData.id)
            Rectangle { anchors.fill: parent; anchors.margins: -3; radius: 15; color: "transparent"; border.width: 2; border.color: Theme.blue; visible: opt.activeFocus }
            Rectangle {
                anchors.fill: parent
                anchors.margins: mouse.pressed ? 1.5 : 0
                radius: mouse.pressed ? 8 : opt.chosen ? 12 : height / 2
                color: opt.chosen ? Theme.tint(Theme.blue, 0.24) : mouse.containsMouse ? Theme.outline : Theme.surfaceHigh
                Behavior on radius { NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutBack } }
                Behavior on color { ColorAnimation { duration: Theme.durFast } }
            }
            Text {
                id: label
                anchors.centerIn: parent
                text: opt.modelData.label
                color: opt.chosen ? Theme.blue : Theme.fgDim
                font.family: Theme.uiFont
                font.pixelSize: 13
                font.weight: opt.chosen ? Font.DemiBold : Font.Medium
            }
            MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.picked(opt.modelData.id) }
        }
    }
}
