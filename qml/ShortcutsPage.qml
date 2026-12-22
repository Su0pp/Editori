import QtQuick
import Editori.Core

// Every command and its keys. Click a command and press the new ones; changes apply at once.
Item {
    id: page
    property bool open: false
    property var commands: []
    property string recording: ""        // id of the command waiting for keys
    property string replacing: ""        // the one of its shortcuts they replace; empty: another one is added
    property string message
    property bool messageBad: false
    signal closed()

    visible: card.opacity > 0
    function show() { open = true; message = ""; recording = ""; filter.text = ""; takeFocus() }
    function hide() { if (open) { recording = ""; page.forceActiveFocus(); open = false; closed() } }
    function takeFocus() { if (recording !== "") recorder.forceActiveFocus(); else filter.input.forceActiveFocus() }
    function record(id, old) { recording = id; replacing = old; message = ""; recorder.forceActiveFocus() }
    function stop() { recording = ""; filter.input.forceActiveFocus() }
    function titleOf(id) { const c = commands.find(c => c.id === id); return c ? c.title.replace("…", "") : "" }

    readonly property var shown: {
        const words = filter.text.toLowerCase().split(" ").filter(w => w !== "")
        const labels = KeyMap.labels
        return commands.filter(c => { const t = (c.title + " " + labels[c.id]).toLowerCase(); return words.every(w => t.indexOf(w) >= 0) })
    }

    Item {
        id: recorder
        Keys.onShortcutOverride: (e) => e.accepted = page.recording !== ""
        Keys.onPressed: (e) => {
            if (page.recording === "") return
            e.accepted = true
            if (e.isAutoRepeat) return
            if (e.key === Qt.Key_Escape && e.modifiers === Qt.NoModifier) { page.stop(); return }
            const keys = KeyMap.describe(e.key, e.modifiers)
            if (keys === "") return
            const bad = KeyMap.objection(keys)
            if (bad !== "") { page.message = bad; page.messageBad = true; return }
            const id = page.recording
            const list = (KeyMap.keys[id] || []).slice()
            const at = list.indexOf(page.replacing)
            if (at >= 0) list[at] = keys
            else list.push(keys)
            const from = KeyMap.assign(id, list)
            page.messageBad = false
            page.message = KeyMap.label(keys) + " is now for “" + page.titleOf(id) + "”"
                         + (from.length > 0 ? ", and no longer for “" + from.map(t => t.replace("…", "")).join("” and “") + "”." : ".")
            page.stop()
        }
        onActiveFocusChanged: if (!activeFocus) page.recording = ""
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.window
        opacity: page.open ? 0.6 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.durMed } }
        MouseArea { anchors.fill: parent; enabled: page.open; hoverEnabled: true; onClicked: page.hide(); onWheel: (w) => w.accepted = true }
    }

    component KeyChip: Rectangle {
        id: chip
        property string keys
        property bool waiting: false
        readonly property bool hovered: chipMouse.containsMouse || remove.containsMouse
        signal clicked()
        signal removed()
        width: chipText.implicitWidth + (waiting ? 24 : 40)
        height: 28
        radius: 14
        color: waiting ? Theme.tint(Theme.blue, 0.2) : hovered ? Theme.surfaceHigh : Theme.panel
        Behavior on color { ColorAnimation { duration: Theme.durFast } }
        Text {
            id: chipText
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            text: chip.waiting ? "Press the keys…" : KeyMap.label(chip.keys)
            color: chip.waiting ? Theme.blue : Theme.fgDim
            font.family: Theme.uiFont; font.pixelSize: 12; font.weight: Font.Medium
        }
        MouseArea { id: chipMouse; anchors.fill: parent; hoverEnabled: true; onClicked: chip.clicked() }
        Tip { text: "Click to change"; shown: chipMouse.containsMouse && !chip.waiting }
        SvgIcon {
            visible: !chip.waiting
            opacity: chip.hovered ? 1 : 0.6
            anchors { right: parent.right; rightMargin: 9; verticalCenter: parent.verticalCenter }
            width: 12; height: 12; path: Icons.close
            color: remove.containsMouse ? Theme.red : Theme.muted
            MouseArea { id: remove; anchors.fill: parent; anchors.margins: -7; hoverEnabled: true; onClicked: chip.removed() }
            Tip { text: "Remove"; shown: remove.containsMouse }
        }
    }

    Rectangle {
        id: card
        width: Math.min(820, page.width - 48)
        height: Math.min(page.height - 48, 780)
        anchors.centerIn: parent
        radius: Theme.radiusPanel
        color: Theme.panel
        border.color: Theme.surfaceHigh
        opacity: page.open ? 1 : 0
        scale: page.open ? 1 : 0.94
        Behavior on opacity { NumberAnimation { duration: Theme.durFast } }
        Behavior on scale { NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutBack } }
        MouseArea { anchors.fill: parent; onClicked: page.stop() }

        Text {
            x: 28; y: 20
            text: "Keyboard shortcuts"
            color: Theme.fg
            font.family: Theme.uiFont
            font.pixelSize: 24
            font.weight: Font.DemiBold
        }
        Row {
            anchors { right: parent.right; rightMargin: 16; top: parent.top; topMargin: 16 }
            spacing: 6
            PillButton {
                visible: KeyMap.altered.length > 0
                kind: "tonal"; implicitHeight: 36; text: "Reset all"
                onClicked: confirm.ask("Reset all shortcuts?", "Every command goes back to its usual keys.", "Reset", () => { KeyMap.resetAll(); page.message = "" })
            }
            IconButton { icon: Icons.close; tooltip: "Close (Esc)"; onClicked: page.hide() }
        }
        PillField {
            id: filter
            anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: 72; leftMargin: 20; rightMargin: 20 }
            color: Theme.surface
            icon: Icons.search
            placeholder: "Search commands or keys, like “terminal” or “ctrl+d”"
            onEscapePressed: { if (text !== "") text = ""; else page.hide() }
        }
        ListView {
            id: list
            anchors { fill: parent; topMargin: 120; leftMargin: 20; rightMargin: 20; bottomMargin: page.message !== "" ? 58 : 16 }
            clip: true
            spacing: 2
            model: page.shown
            interactive: false
            boundsBehavior: Flickable.StopAtBounds
            delegate: Rectangle {
                id: row
                required property var modelData
                required property int index
                readonly property var keys: KeyMap.keys[modelData.id] || []
                readonly property bool waiting: page.recording === modelData.id
                readonly property bool altered: KeyMap.altered.indexOf(modelData.id) >= 0
                width: list.width
                height: 46
                radius: index === 0 || index === list.count - 1 ? 16 : 8
                color: waiting ? Theme.tint(Theme.blue, 0.1) : rowHover.hovered ? Theme.surfaceHigh : Theme.surface
                HoverHandler { id: rowHover }
                MouseArea { anchors.fill: parent; onClicked: page.record(row.modelData.id, row.keys.length > 0 ? row.keys[0] : "") }
                Text {
                    x: 18
                    width: parent.width - chips.width - 50
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.modelData.title
                    color: row.altered ? Theme.blue : Theme.fg
                    elide: Text.ElideRight
                    font.family: Theme.uiFont; font.pixelSize: 13; font.weight: Font.Medium
                }
                Row {
                    id: chips
                    anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                    spacing: 6
                    Repeater {
                        model: row.keys
                        delegate: KeyChip {
                            required property string modelData
                            keys: modelData
                            waiting: row.waiting && page.replacing === modelData
                            onClicked: page.record(row.modelData.id, modelData)
                            onRemoved: { KeyMap.assign(row.modelData.id, row.keys.filter(k => k !== modelData)); page.message = "" }
                        }
                    }
                    KeyChip { visible: row.waiting && page.replacing === ""; waiting: true }
                    IconButton {
                        size: 28; icon: Icons.plus
                        tooltip: row.keys.length > 0 ? "Add another shortcut" : "Add a shortcut"
                        opacity: rowHover.hovered && !row.waiting ? 1 : 0
                        onClicked: page.record(row.modelData.id, "")
                    }
                    IconButton {
                        visible: row.altered
                        size: 28; icon: Icons.refresh
                        tooltip: "Back to the usual keys"
                        onClicked: { KeyMap.reset(row.modelData.id); page.message = "" }
                    }
                }
            }
        }
        Text {
            visible: list.count === 0
            anchors.centerIn: list
            text: "No matches"
            color: Theme.comment
            font.family: Theme.uiFont; font.pixelSize: 13
        }
        MouseArea {
            anchors.fill: list
            acceptedButtons: Qt.NoButton
            onWheel: (w) => {
                const dy = w.pixelDelta.y !== 0 ? w.pixelDelta.y * 2.4 : w.angleDelta.y / 120 * 150
                list.contentY = Math.max(0, Math.min(Math.max(0, list.contentHeight - list.height), list.contentY - dy))
            }
        }
        Text {
            visible: page.message !== ""
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 28; rightMargin: 28; bottomMargin: 20 }
            text: page.message
            textFormat: Text.PlainText
            color: page.messageBad ? Theme.yellow : Theme.green
            elide: Text.ElideRight
            font.family: Theme.uiFont; font.pixelSize: 13
        }
    }
    ConfirmDialog { id: confirm }
}
