import QtQuick
import Editori.Core

// The function being called, with the current parameter highlighted. Sits above the caret line.
Rectangle {
    id: root
    required property var view
    required property var file
    readonly property var lang: Workspace.lang
    readonly property rect at: { view.contentY; view.contentX; view.cursorColumn; view.cursorLine; return view.rectAt(view.caretLine(), view.caretColumn()) }
    visible: lang.signatureHtml !== "" && lang.signatureFile === file && view.activeFocus
    z: 29
    width: Math.min(text.implicitWidth + 24, view.width - 24)
    height: text.implicitHeight + 14
    x: Math.max(4, Math.min(at.x - 20, view.width - width - 8))
    y: at.y > height + 4 ? at.y - height - 4 : at.y + at.height + 4
    radius: 13
    color: Theme.surface
    border.color: Theme.outline
    Text {
        id: text
        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: 12 }
        wrapMode: Text.Wrap
        textFormat: Text.StyledText
        text: root.lang.signatureHtml
        color: Theme.fgDim
        font.family: root.view.fontFamily
        font.pixelSize: 12
    }
}
