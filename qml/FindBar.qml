import QtQuick
import QtQuick.Layouts
import Editori.Core

// Floating find/replace bar for one editor group.
Rectangle {
    id: bar
    property var finder
    property var view
    property bool shown: false
    property bool replaceMode: false
    readonly property bool hasFocus: findField.input.activeFocus || replaceField.input.activeFocus
    signal dismissed()

    function show(withReplace) {
        replaceMode = withReplace || replaceMode && shown
        finder.markOrigin()
        const prefill = view ? view.singleLineSelection() : ""
        shown = true
        if (prefill !== "") findField.text = prefill
        else if (findField.text !== "") finder.pattern = findField.text
        if (withReplace && findField.text !== "") replaceField.focusAndSelect()
        else findField.focusAndSelect()
    }
    function hide() {
        shown = false
        replaceMode = false
        dismissed()
    }
    function focusEditor() { if (view) view.forceActiveFocus() }

    width: Math.min(parent.width - 36, 520)
    height: column.implicitHeight + 14
    radius: 22
    color: Theme.surface
    border.color: Theme.surfaceHigh
    opacity: shown ? 1 : 0
    visible: opacity > 0
    transform: Translate { y: bar.shown ? 0 : -14; Behavior on y { NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutBack } } }
    Behavior on opacity { NumberAnimation { duration: Theme.durFast } }
    Behavior on height { NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutBack } }
    clip: true

    Column {
        id: column
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 7 }
        spacing: 6

        RowLayout {
            width: parent.width
            spacing: 4
            IconButton {
                size: 30
                icon: Icons.chevron
                tooltip: bar.replaceMode ? "Hide replace" : "Show replace" + (KeyMap.hints["replace"] || "")
                iconRotation: bar.replaceMode ? 90 : 0
                Behavior on iconRotation { NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutBack } }
                onClicked: { bar.replaceMode = !bar.replaceMode; if (bar.replaceMode) replaceField.focusAndSelect() }
            }
            PillField {
                id: findField
                Layout.fillWidth: true
                height: 34
                placeholder: "Find"
                invalid: bar.finder && bar.finder.error !== ""
                onTextChanged: {
                    if (!bar.finder) return
                    bar.finder.pattern = text
                    if (input.activeFocus) bar.finder.jumpFromOrigin()
                }
                onAccepted: (shift, alt) => {
                    if (alt) { bar.finder.selectAll(); bar.focusEditor() }
                    else if (shift) bar.finder.previous()
                    else bar.finder.next()
                }
                onEscapePressed: { bar.hide(); bar.focusEditor() }
                ToggleChip { label: "Aa"; tooltip: "Match case"; checked: bar.finder ? bar.finder.caseSensitive : false; onToggled: bar.finder.caseSensitive = checked }
                ToggleChip { label: "ab"; tooltip: "Match whole word"; checked: bar.finder ? bar.finder.wholeWord : false; onToggled: bar.finder.wholeWord = checked }
                ToggleChip { label: ".*"; tooltip: "Use regular expression"; checked: bar.finder ? bar.finder.regex : false; onToggled: bar.finder.regex = checked }
            }
            Text {
                Layout.preferredWidth: 78
                horizontalAlignment: Text.AlignHCenter
                text: !bar.finder || bar.finder.pattern === "" ? ""
                    : bar.finder.error !== "" ? "Invalid regex"
                    : bar.finder.scanning && bar.finder.count === 0 ? "Searching…"
                    : bar.finder.count === 0 ? "No results"
                    : (bar.finder.current > 0 ? bar.finder.current : "?") + " of " + bar.finder.count + (bar.finder.limited ? "+" : "")
                color: bar.finder && (bar.finder.error !== "" || (bar.finder.pattern !== "" && bar.finder.count === 0)) ? Theme.red : Theme.fgDim
                font.family: Theme.uiFont
                font.pixelSize: 12
                elide: Text.ElideRight
            }
            IconButton { size: 30; icon: Icons.chevron; iconRotation: -90; tooltip: "Previous match (Shift+F3)"; onClicked: bar.finder.previous() }
            IconButton { size: 30; icon: Icons.chevron; iconRotation: 90; tooltip: "Next match" + (KeyMap.hints["find-next"] || ""); onClicked: bar.finder.next() }
            IconButton { size: 30; icon: Icons.close; tooltip: "Close (Esc)"; onClicked: { bar.hide(); bar.focusEditor() } }
        }

        RowLayout {
            visible: bar.replaceMode
            width: parent.width
            spacing: 4
            Item { Layout.preferredWidth: 30 }
            PillField {
                id: replaceField
                Layout.fillWidth: true
                height: 34
                placeholder: "Replace"
                onAccepted: (shift, alt, ctrl) => {
                    if (ctrl && alt) bar.finder.replaceAll(text)
                    else bar.finder.replaceCurrent(text)
                }
                onEscapePressed: { bar.hide(); bar.focusEditor() }
            }
            IconButton { size: 30; icon: Icons.replace; tooltip: "Replace (Enter)"; onClicked: bar.finder.replaceCurrent(replaceField.text) }
            IconButton { size: 30; icon: Icons.replaceAll; tooltip: "Replace all (Ctrl+Alt+Enter)"; onClicked: bar.finder.replaceAll(replaceField.text) }
            Item { Layout.preferredWidth: 72 }
        }
    }
}
