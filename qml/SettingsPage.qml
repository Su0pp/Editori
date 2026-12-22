import QtQuick
import Editori.Core

// Settings (Ctrl+,): everything applies at once and is remembered; there is no Save.
Item {
    id: page
    property bool open: false
    signal closed()
    signal fontPickerRequested()
    signal shortcutsRequested()

    visible: card.opacity > 0
    function show() { open = true; flick.contentY = 0; page.forceActiveFocus() }
    function hide() { if (open) { page.forceActiveFocus(); open = false; closed() } }
    Keys.onEscapePressed: hide()
    // Tab through the settings: keep the focused one in view.
    readonly property Item focusItem: open && Window.window ? Window.window.activeFocusItem : null
    onFocusItemChanged: {
        if (!focusItem || focusItem === page) return
        let up = focusItem
        while (up && up !== col) up = up.parent
        if (!up) return
        const y = focusItem.mapToItem(col, 0, 0).y
        if (y < flick.contentY + 20) flick.contentY = Math.max(0, y - 40)
        else if (y + focusItem.height > flick.contentY + flick.height - 20)
            flick.contentY = Math.min(flick.contentHeight - flick.height, y + focusItem.height - flick.height + 40)
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.window
        opacity: page.open ? 0.6 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.durMed } }
        MouseArea { anchors.fill: parent; enabled: page.open; hoverEnabled: true; onClicked: page.hide(); onWheel: (w) => w.accepted = true }
    }

    component Section: Text {
        width: parent ? parent.width : 0
        topPadding: 20
        bottomPadding: 8
        leftPadding: 6
        color: Theme.blue
        font.family: Theme.uiFont
        font.pixelSize: 13
        font.weight: Font.DemiBold
    }
    // One setting. The first and last of a group get rounder outer corners, like M3 lists.
    component Setting: Item {
        id: row
        default property alias control: slot.data
        property string icon
        property string title
        property string subtitle
        property bool first: false
        property bool last: false
        signal clicked()
        width: parent ? parent.width : 0
        height: Math.max(62, texts.implicitHeight + 24) + (last ? 0 : 2)
        Item {
            anchors.fill: parent
            anchors.bottomMargin: row.last ? 0 : 2
            Rectangle { anchors.fill: parent; radius: row.first || row.last ? 20 : 8; color: Theme.surface }
            Rectangle {   // squares the inner half back to small corners
                visible: row.first !== row.last
                width: parent.width; height: parent.height / 2
                y: row.first ? parent.height / 2 : 0
                radius: 8
                color: Theme.surface
            }
        }
        MouseArea { anchors.fill: parent; onClicked: { page.forceActiveFocus(); row.clicked() } }
        SvgIcon { x: 18; anchors.verticalCenter: parent.verticalCenter; width: 20; height: 20; path: row.icon; color: Theme.fgDim }
        Column {
            id: texts
            x: 54
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - slot.width - 30
            spacing: 2
            Text { width: parent.width; text: row.title; color: Theme.fg; elide: Text.ElideRight; font.family: Theme.uiFont; font.pixelSize: 14; font.weight: Font.Medium }
            Text { width: parent.width; visible: text !== ""; text: row.subtitle; color: Theme.muted; wrapMode: Text.Wrap; font.family: Theme.uiFont; font.pixelSize: 12 }
        }
        Row { id: slot; anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter } spacing: 8 }
    }

    Rectangle {
        id: card
        width: Math.min(720, page.width - 48)
        height: Math.min(page.height - 48, 780)
        anchors.centerIn: parent
        radius: Theme.radiusPanel
        color: Theme.panel
        border.color: Theme.surfaceHigh
        opacity: page.open ? 1 : 0
        scale: page.open ? 1 : 0.94
        Behavior on opacity { NumberAnimation { duration: Theme.durFast } }
        Behavior on scale { NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutBack } }
        MouseArea { anchors.fill: parent; onClicked: page.forceActiveFocus() }

        Text {
            x: 28; y: 20
            text: "Settings"
            color: Theme.fg
            font.family: Theme.uiFont
            font.pixelSize: 24
            font.weight: Font.DemiBold
        }
        IconButton { anchors { right: parent.right; rightMargin: 16; top: parent.top; topMargin: 16 } icon: Icons.close; tooltip: "Close (Esc)"; onClicked: page.hide() }

        Flickable {
            id: flick
            anchors { fill: parent; topMargin: 68; leftMargin: 20; rightMargin: 20; bottomMargin: 8 }
            contentHeight: col.implicitHeight + 16
            clip: true
            interactive: false
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: col
                width: parent.width

                Section { text: "Appearance"; topPadding: 0 }
                Setting {
                    first: true
                    icon: Icons.palette
                    title: "Colours"
                    subtitle: Prefs.colorMode === "tokyonight" ? "Tokyo Night"
                            : ColorScheme.busy ? "Reading the wallpaper…"
                            : ColorScheme.fromWallpaper ? "From " + (ColorScheme.wallpaper !== "" ? ColorScheme.wallpaper.split("/").pop() : "NewShell")
                            : "No wallpaper found, so Tokyo Night"
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: ColorScheme.fromWallpaper
                        width: 22; height: 22; radius: 11
                        color: ColorScheme.source
                        border.color: Theme.outline
                    }
                    ChoicePills {
                        options: [{ id: "wallpaper", label: "Wallpaper" }, { id: "tokyonight", label: "Tokyo Night" }]
                        value: Prefs.colorMode
                        onPicked: (id) => Prefs.colorMode = id
                    }
                }
                Setting {
                    last: true
                    icon: Icons.split
                    title: "Minimap"
                    subtitle: "The whole file at a glance, beside the editor"
                    onClicked: Prefs.minimap = !Prefs.minimap
                    ToggleSwitch { checked: Prefs.minimap; onToggled: Prefs.minimap = !Prefs.minimap }
                }

                Section { text: "Editor" }
                Setting {
                    first: true
                    icon: Icons.file
                    title: "Font"
                    subtitle: Prefs.editorFont !== "" ? Prefs.editorFont : "Automatic"
                    onClicked: page.fontPickerRequested()
                    PillButton { kind: "tonal"; implicitHeight: 36; text: "Change"; activeFocusOnTab: true; onClicked: page.fontPickerRequested() }
                }
                Setting {
                    icon: Icons.search
                    title: "Font size"
                    subtitle: "Ctrl+wheel zooms one editor; Ctrl+0 comes back to this"
                    ValueSlider { from: 8; to: 24; stepSize: 0.5; value: Prefs.fontSize; valueText: value + " pt"; onMoved: (v) => Prefs.fontSize = v }
                }
                Setting {
                    icon: Icons.lines
                    title: "Line height"
                    ValueSlider { from: 1.1; to: 2; stepSize: 0.05; value: Prefs.lineSpacing; valueText: value.toFixed(2); onMoved: (v) => Prefs.lineSpacing = v }
                }
                Setting {
                    icon: Icons.git
                    title: "Who changed this line"
                    subtitle: "Author, date and commit after the line you're on"
                    onClicked: Prefs.blame = !Prefs.blame
                    ToggleSwitch { checked: Prefs.blame; onToggled: Prefs.blame = !Prefs.blame }
                }
                Setting {
                    icon: Icons.arrowDown
                    title: "Scroll speed"
                    subtitle: "In the editor and the terminal"
                    ValueSlider { from: 0.25; to: 3; stepSize: 0.25; value: Prefs.scrollSpeed; valueText: value.toFixed(2) + "×"; onMoved: (v) => Prefs.scrollSpeed = v }
                }
                Setting {
                    icon: Icons.indent
                    title: "Indentation"
                    subtitle: Prefs.indent === "auto" ? "Matches each file, 4 spaces for new ones" : "For every file except Makefiles, whatever they use now"
                    ChoicePills {
                        options: [{ id: "auto", label: "Auto" }, { id: "2", label: "2" }, { id: "4", label: "4" }, { id: "8", label: "8" }, { id: "tab", label: "Tab" }]
                        value: Prefs.indent
                        onPicked: (id) => Prefs.indent = id
                    }
                }
                Setting {
                    icon: Icons.code
                    title: "Close brackets and quotes"
                    subtitle: "Typing ( also adds )"
                    onClicked: Prefs.autoClose = !Prefs.autoClose
                    ToggleSwitch { checked: Prefs.autoClose; onToggled: Prefs.autoClose = !Prefs.autoClose }
                }
                Setting {
                    icon: Icons.palette
                    title: "Colour swatches"
                    subtitle: "A square before each colour in the code. Click it to pick another"
                    onClicked: Prefs.swatches = !Prefs.swatches
                    ToggleSwitch { checked: Prefs.swatches; onToggled: Prefs.swatches = !Prefs.swatches }
                }
                Setting {
                    icon: Icons.box
                    title: "Suggest snippets"
                    subtitle: "Editori's, your own and the project's, in the completion list"
                    onClicked: Prefs.snippets = !Prefs.snippets
                    ToggleSwitch { checked: Prefs.snippets; onToggled: Prefs.snippets = !Prefs.snippets }
                }
                Setting {
                    icon: Icons.keyboard
                    title: "Keyboard shortcuts"
                    subtitle: KeyMap.altered.length === 0 ? "See and change them" : KeyMap.altered.length + " changed"
                    onClicked: page.shortcutsRequested()
                    PillButton { kind: "tonal"; implicitHeight: 36; text: "Change"; activeFocusOnTab: true; onClicked: page.shortcutsRequested() }
                }
                Setting {
                    icon: Icons.bolt
                    title: "Language servers"
                    subtitle: "Completion, errors, navigation and formatting"
                    onClicked: Prefs.languageServers = !Prefs.languageServers
                    ToggleSwitch { checked: Prefs.languageServers; onToggled: Prefs.languageServers = !Prefs.languageServers }
                }
                Setting {
                    last: true
                    icon: Icons.save
                    title: "Format on save"
                    subtitle: "With Ctrl+S, when the file's language server can format"
                    onClicked: Prefs.formatOnSave = !Prefs.formatOnSave
                    ToggleSwitch { checked: Prefs.formatOnSave; onToggled: Prefs.formatOnSave = !Prefs.formatOnSave }
                }

                Section { text: "Terminal" }
                Setting {
                    first: true
                    icon: Icons.search
                    title: "Font size"
                    ValueSlider { from: 7; to: 20; stepSize: 0.5; value: Prefs.terminalFontSize; valueText: value + " pt"; onMoved: (v) => Prefs.terminalFontSize = v }
                }
                Setting {
                    icon: Icons.play
                    title: "Save files before running a task"
                    subtitle: "All open files with unsaved changes"
                    onClicked: Prefs.saveBeforeTask = !Prefs.saveBeforeTask
                    ToggleSwitch { checked: Prefs.saveBeforeTask; onToggled: Prefs.saveBeforeTask = !Prefs.saveBeforeTask }
                }
                Setting {
                    last: true
                    icon: Icons.terminal
                    title: "Shell"
                    subtitle: "Used by new terminals. Empty means your login shell"
                    PillField {
                        id: shellField
                        width: 220
                        color: Theme.surfaceHigh
                        placeholder: "e.g. fish -l"
                        text: Prefs.terminalShell
                        onAccepted: page.forceActiveFocus()
                        onEscapePressed: { text = Prefs.terminalShell; page.forceActiveFocus() }
                        input.onEditingFinished: Prefs.terminalShell = text.trim()
                    }
                }

                Section { text: "Startup" }
                Setting {
                    first: true
                    icon: Icons.refresh
                    title: "Restore tabs"
                    subtitle: "Reopen a folder's files, splits and cursor positions"
                    onClicked: Prefs.restoreSession = !Prefs.restoreSession
                    ToggleSwitch { checked: Prefs.restoreSession; onToggled: Prefs.restoreSession = !Prefs.restoreSession }
                }
                Setting {
                    last: true
                    icon: Icons.save
                    title: "Keep unsaved changes when closing"
                    subtitle: Prefs.restoreSession ? "They're back in their tabs next time, without being saved to the files" : "Needs Restore tabs"
                    onClicked: Prefs.keepUnsaved = !Prefs.keepUnsaved
                    ToggleSwitch { checked: Prefs.keepUnsaved && Prefs.restoreSession; onToggled: Prefs.keepUnsaved = !Prefs.keepUnsaved }
                }

                Section { text: "About" }
                Setting {
                    first: true
                    last: true
                    icon: Icons.gear
                    title: "Editori " + Qt.application.version
                    subtitle: "GPL-3.0 · github.com/Su0pp/editori"
                    PillButton {
                        kind: "tonal"; implicitHeight: 36; text: "Reset settings"; activeFocusOnTab: true
                        onClicked: confirm.ask("Reset settings?", "Every setting on this page goes back to its default.", "Reset",
                                               () => { Prefs.reset(); shellField.text = "" })
                    }
                }
            }
        }
        MouseArea {
            anchors.fill: flick
            acceptedButtons: Qt.NoButton
            onWheel: (w) => {
                const dy = w.pixelDelta.y !== 0 ? w.pixelDelta.y * 2.4 : w.angleDelta.y / 120 * 150
                flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - dy))
            }
        }
    }
    ConfirmDialog { id: confirm }
}
