import QtQuick
import QtQuick.Controls
import Editori.Core

// Ctrl+P file finder, ">" command palette, ":" go to line, plus a language picker.
Popup {
    id: root
    property var commands: []          // [{title, keys, run}]
    property string mode: "files"      // files | commands | line | language
    property bool languagePicker: false
    property var items: []
    property string lastQuery: ""
    property string resultsFor: "\u0000"   // query the current file results belong to
    property bool acceptWhenReady: false
    signal fileChosen(string path)
    signal lineChosen(int line, int column)
    signal languageChosen(string name)

    parent: Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: 64
    width: Math.min(700, parent.width - 80)
    padding: 8
    modal: true
    dim: false
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    function openWith(prefix) {
        languagePicker = false
        resultsFor = "\u0000"
        input.text = prefix
        open()
        refresh()
    }
    function openLanguages() {
        languagePicker = true
        input.text = ""
        open()
        refresh()
    }

    function refresh() {
        const t = input.text
        if (languagePicker) {
            mode = "language"
            const langs = Workspace.languages()
            items = Workspace.fuzzyFilter(langs, t).slice(0, 200).map(h => ({ html: h.html, name: langs[h.index] }))
        } else if (t.startsWith(">")) {
            mode = "commands"
            const titles = commands.map(c => c.title)
            items = Workspace.fuzzyFilter(titles, t.substring(1).trim()).map(h => ({ html: h.html, keys: commands[h.index].keys || "", run: commands[h.index].run }))
        } else if (t.startsWith(":")) {
            mode = "line"
            const parts = t.substring(1).split(/[:,]/)
            const line = parseInt(parts[0]), col = parseInt(parts[1])
            items = isNaN(line) ? [{ html: "Type a line number, optionally followed by :column" }]
                                : [{ html: "Go to line <b>" + line + "</b>" + (isNaN(col) ? "" : ", column <b>" + col + "</b>"),
                                     line: line, col: isNaN(col) ? 1 : col }]
        } else {
            mode = "files"
            lastQuery = t
            acceptWhenReady = false
            Workspace.fileIndex.search(t, 60)
            return  // results arrive asynchronously
        }
        list.currentIndex = 0
    }

    function accept(i) {
        if (mode === "files" && resultsFor !== lastQuery) { acceptWhenReady = true; return }  // results still coming
        const it = items[i]
        if (!it) return
        if (mode === "files") { if (it.path) { close(); fileChosen(it.path) } }
        else if (mode === "commands") { close(); Qt.callLater(it.run) }
        else if (mode === "line") { if (it.line !== undefined) { close(); lineChosen(it.line, it.col) } }
        else if (mode === "language") { close(); languageChosen(it.name) }
    }

    Connections {
        target: Workspace.fileIndex
        function onResults(query, results) {
            if (root.mode !== "files" || query !== root.lastQuery) return
            root.items = results
            root.resultsFor = query
            list.currentIndex = 0
            if (root.acceptWhenReady) { root.acceptWhenReady = false; root.accept(0) }
        }
        function onReadyChanged() { if (root.opened && root.mode === "files") root.refresh() }
    }

    background: Rectangle {
        radius: Theme.radiusPanel - 4
        color: Theme.surface
        border.color: Theme.surfaceHigh
    }
    enter: Transition {
        NumberAnimation { property: "scale"; from: 0.94; to: 1; duration: Theme.durMed; easing.type: Easing.OutBack }
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durFast }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 100 } }

    contentItem: Column {
        spacing: 6
        Rectangle {
            width: parent.width
            height: 48
            radius: 24
            color: Theme.panel
            Row {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 12
                SvgIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 18; height: 18
                    path: root.mode === "commands" ? Icons.bolt : root.mode === "line" ? Icons.hash
                        : root.mode === "language" ? Icons.code : Icons.search
                    color: Theme.blue
                }
                TextInput {
                    id: input
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 40
                    color: Theme.fg
                    selectionColor: "#2e3c64"
                    selectedTextColor: Theme.fg
                    font.family: Theme.uiFont
                    font.pixelSize: 15
                    focus: true
                    clip: true
                    onTextChanged: root.refresh()
                    Text {
                        visible: !input.text
                        text: root.languagePicker ? "Select a language mode" : "Search files by name   ·   > commands   ·   : line"
                        color: Theme.comment
                        font: input.font
                    }
                    Keys.onUpPressed: list.decrementCurrentIndex()
                    Keys.onDownPressed: list.incrementCurrentIndex()
                    Keys.onPressed: (e) => {
                        if (e.key === Qt.Key_PageDown) { list.currentIndex = Math.min(list.count - 1, list.currentIndex + 8); e.accepted = true }
                        else if (e.key === Qt.Key_PageUp) { list.currentIndex = Math.max(0, list.currentIndex - 8); e.accepted = true }
                    }
                    Keys.onReturnPressed: root.accept(list.currentIndex)
                    Keys.onEnterPressed: root.accept(list.currentIndex)
                }
            }
        }
        ListView {
            id: list
            width: parent.width
            height: Math.min(contentHeight, 440)
            clip: true
            model: root.items
            boundsBehavior: Flickable.StopAtBounds
            highlightMoveDuration: 120
            highlight: Rectangle { radius: 18; color: Theme.tint(Theme.blue, 0.16) }
            delegate: Item {
                id: row
                required property int index
                required property var modelData
                width: list.width
                height: root.mode === "files" ? 46 : 38
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    x: 14
                    spacing: 10
                    SvgIcon {
                        visible: root.mode === "files"
                        anchors.verticalCenter: parent.verticalCenter
                        width: 16; height: 16
                        path: Icons.file
                        color: Theme.fileColor(row.modelData.suffix || "", row.modelData.name || "")
                    }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        Text {
                            textFormat: Text.RichText
                            text: (root.mode === "files" ? row.modelData.nameHtml : row.modelData.html) || ""
                            color: row.index === list.currentIndex ? Theme.fg : Theme.fgDim
                            font.family: Theme.uiFont
                            font.pixelSize: 14
                        }
                        Text {
                            visible: root.mode === "files" && row.modelData.dirHtml !== ""
                            textFormat: Text.RichText
                            text: row.modelData.dirHtml || ""
                            color: Theme.comment
                            font.family: Theme.uiFont
                            font.pixelSize: 11
                        }
                    }
                }
                StatusChip {
                    visible: root.mode === "commands" && (row.modelData.keys || "") !== ""
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.modelData.keys || ""
                    color: Theme.panel
                }
                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    onEntered: list.currentIndex = row.index
                    onClicked: root.accept(row.index)
                }
            }
        }
        Text {
            visible: list.count === 0
            width: parent.width
            topPadding: 10
            bottomPadding: 14
            horizontalAlignment: Text.AlignHCenter
            text: root.mode === "files" && !Workspace.fileIndex.ready ? "Indexing files…" : "No matches"
            color: Theme.comment
            font.family: Theme.uiFont
            font.pixelSize: 13
        }
    }
}
