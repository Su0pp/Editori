import QtQuick

Rectangle {
    id: root
    property alias text: label.text
    property color textColor: Theme.fgDim
    implicitHeight: 26
    implicitWidth: label.implicitWidth + 22
    radius: height / 2
    color: Theme.surface
    Text {
        id: label
        anchors.centerIn: parent
        color: root.textColor
        font.family: Theme.uiFont
        font.pixelSize: 12
        font.weight: Font.Medium
    }
}
