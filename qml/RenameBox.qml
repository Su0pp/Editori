import QtQuick
import Editori.Core

// F2: a small field under the word being renamed.
Rectangle {
    id: root
    required property var view
    required property var file
    property bool shown: false
    property string original
    property int line
    property int col

    function begin() {
        original = Workspace.lang.wordAtCaret(file)
        if (original === "") { Workspace.setNotice("Put the caret on a name to rename it."); return }
        line = view.caretLine(); col = view.caretColumn()
        field.text = original
        shown = true
        field.focusAndSelect()
    }
    function finish(apply) {
        if (!shown) return
        shown = false
        const name = field.text.trim()
        view.forceActiveFocus()
        if (apply && name !== "" && name !== original) Workspace.lang.rename(file, name)
    }

    readonly property rect at: { view.contentY; view.contentX; return shown ? view.rectAt(line, col) : Qt.rect(0, 0, 0, 0) }
    visible: shown
    z: 31
    width: 280
    height: 50
    x: Math.max(4, Math.min(at.x - 20, view.width - width - 8))
    y: at.y + at.height + height + 4 > view.height ? at.y - height - 4 : at.y + at.height + 4
    radius: 25
    color: Theme.surface
    border.color: Theme.outline
    PillField {
        id: field
        anchors.fill: parent
        anchors.margins: 7
        icon: Icons.rename
        placeholder: "New name"
        onAccepted: root.finish(true)
        onEscapePressed: root.finish(false)
        input.onActiveFocusChanged: if (!input.activeFocus) root.shown = false
    }
}
