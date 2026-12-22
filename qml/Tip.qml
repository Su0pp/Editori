import QtQuick
import QtQuick.Controls

// Themed tooltip. Put it inside an item and bind `shown` to that item's hover state.
ToolTip {
    id: root
    property bool shown: false
    visible: shown && text !== ""
    delay: 450
    margins: 8                      // stay inside the window
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent ? parent.height + 6 : 0
    leftPadding: 12; rightPadding: 12; topPadding: 7; bottomPadding: 7
    contentItem: Text {
        text: root.text
        textFormat: Text.PlainText   // it may be a server's message
        color: Theme.fg
        font.family: Theme.uiFont
        font.pixelSize: 12
        lineHeight: 1.2
    }
    background: Rectangle {
        radius: 12
        color: Theme.surfaceHigh
        border.color: Theme.outline
    }
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durFast } }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 90 } }
}
