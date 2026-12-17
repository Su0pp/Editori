import QtQuick
import Editori.Core

// Pill text field used by quick open, the find bar and project search.
// Trailing items (e.g. ToggleChips) go inside it on the right.
Rectangle {
    id: root
    property string icon
    property color iconColor: Theme.blue
    property string placeholder
    property alias text: textInput.text
    property alias input: textInput
    property int fontSize: 13
    property bool invalid: false
    default property alias trailing: trail.data
    signal accepted(bool shift, bool alt, bool ctrl)
    signal upPressed()
    signal downPressed()
    signal pageUpPressed()
    signal pageDownPressed()
    signal escapePressed()

    function focusAndSelect() { textInput.forceActiveFocus(); textInput.selectAll() }

    implicitHeight: 36
    radius: height / 2
    color: Theme.panel
    border.width: 1
    border.color: invalid ? Theme.tint(Theme.red, 0.7) : textInput.activeFocus ? Theme.tint(Theme.blue, 0.55) : "transparent"
    Behavior on border.color { ColorAnimation { duration: Theme.durFast } }

    SvgIcon {
        id: lead
        visible: root.icon !== ""
        x: 12
        anchors.verticalCenter: parent.verticalCenter
        width: root.fontSize + 3; height: width
        path: root.icon
        color: root.iconColor
    }
    TextInput {
        id: textInput
        anchors.left: lead.visible ? lead.right : parent.left
        anchors.leftMargin: lead.visible ? 10 : 14
        anchors.right: trail.left
        anchors.rightMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        color: Theme.fg
        selectionColor: Theme.selection
        selectedTextColor: Theme.fg
        selectByMouse: true
        font.family: Theme.uiFont
        font.pixelSize: root.fontSize
        clip: true
        Text {
            visible: !textInput.text && !textInput.preeditText
            text: root.placeholder
            color: Theme.comment
            font: textInput.font
            elide: Text.ElideRight
            width: textInput.width
        }
        Keys.onPressed: (e) => {
            const shift = (e.modifiers & Qt.ShiftModifier) !== 0
            const alt = (e.modifiers & Qt.AltModifier) !== 0
            const ctrl = (e.modifiers & Qt.ControlModifier) !== 0
            switch (e.key) {
            case Qt.Key_Return: case Qt.Key_Enter: root.accepted(shift, alt, ctrl); e.accepted = true; break
            case Qt.Key_Up: root.upPressed(); e.accepted = true; break
            case Qt.Key_Down: root.downPressed(); e.accepted = true; break
            case Qt.Key_PageUp: root.pageUpPressed(); e.accepted = true; break
            case Qt.Key_PageDown: root.pageDownPressed(); e.accepted = true; break
            case Qt.Key_Escape: root.escapePressed(); e.accepted = true; break
            }
        }
    }
    Row {
        id: trail
        anchors.right: parent.right
        anchors.rightMargin: 5
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
    }
}
