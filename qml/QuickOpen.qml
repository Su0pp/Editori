import QtQuick
import QtQuick.Controls
import Editori.Core

// Ctrl+P file finder, ">" command palette, ":" go to line, plus a language picker.
Popup {
    id: root
    property var commands: []          // [{id, title, run}]
    property string mode: "files"      // files | commands | line | language
    property bool languagePicker: false
    property var items: []
    property string lastQuery: ""
    property string resultsFor: "\u0000"   // query the current file results belong to
    property bool acceptWhenReady: false
    signal fileChosen(string path)
    signal lineChosen(int line, int column)
    signal languageChosen(string name)
    signal branchChosen(string name, bool create)
    signal mergeChosen(string name)
    property bool branchPicker: false
    property var repo: null            // whose branches these are
    property bool merging: false       // picking a branch to merge, not to switch to
    property var prompt: null          // {describe, run} while asking for a line of text
    signal placeChosen(var place)
    property var places: null          // [{path, line, col, length, text, severity}] while listing places
    property string placesTitle
    property var branchList: []        // [{name, remote}]

    parent: Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: 64
    width: Math.min(700, parent.width - 80)
    padding: 8
    modal: true
    dim: false
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    property var options: null         // [{label, run, note (html, optional)}] while choosing from a short list
    property string optionsTitle
    property string optionsIcon
    function openOptions(title, list, icon) {
        openWith("")
        optionsIcon = icon || Icons.check
        options = list
        optionsTitle = title
        refresh()
    }
    function openPrompt(title, describe, run) {
        openWith("")
        prompt = { describe: describe, run: run }
        optionsTitle = title
        refresh()
    }
    function openPlaces(title, list) {
        prompt = null
        options = null
        languagePicker = false
        branchPicker = false
        places = list
        placesTitle = title
        field.text = ""
        open()
        field.input.forceActiveFocus()
        refresh()
    }
    function openWith(prefix) {
        options = null
        prompt = null
        places = null
        languagePicker = false
        branchPicker = false
        resultsFor = "\u0000"
        field.text = prefix
        open()
        field.input.forceActiveFocus()
        refresh()
    }
    function openBranches(merge) {
        merging = merge === true
        repo = Workspace.git
        options = null
        prompt = null
        places = null
        languagePicker = false
        branchPicker = true
        branchList = []
        field.text = ""
        open()
        field.input.forceActiveFocus()
        repo.listBranches()
        refresh()
    }
    function openLanguages() {
        options = null
        prompt = null
        places = null
        branchPicker = false
        languagePicker = true
        field.text = ""
        open()
        field.input.forceActiveFocus()
        refresh()
    }

    function refresh() {
        const t = field.text
        if (prompt) {
            mode = "prompt"
            const typed = t.trim()
            items = [{ html: prompt.describe(typed) + (typed === "" ? "" : " <b>" + typed.replace(/&/g, "&amp;").replace(/</g, "&lt;") + "</b>"), text: typed }]
            list.currentIndex = 0
            return
        }
        if (options) {
            mode = "options"
            items = Workspace.fuzzyFilter(options.map(o => o.label), t).map(h => ({ html: h.html + (options[h.index].note ? "&nbsp;&nbsp;&nbsp;<font color=\"" + Theme.comment + "\">" + options[h.index].note + "</font>" : ""), run: options[h.index].run }))
            list.currentIndex = 0
            return
        }
        if (places) {
            mode = "places"
            const words = t.toLowerCase().split(/\s+/).filter(w => w !== "")
            const esc = s => s.replace(/&/g, "&amp;").replace(/</g, "&lt;")
            items = places.map(p => ({ place: p, where: Workspace.relativePath(p.path) + ":" + (p.line + 1), severity: p.severity }))
                          .filter(i => words.every(w => (i.place.text + " " + i.where).toLowerCase().indexOf(w) >= 0))
                          .map(i => ({ place: i.place, severity: i.severity, suffix: i.place.path.split(".").pop(), name: i.place.path.split("/").pop(),
                                       nameHtml: i.place.text === "" ? "&nbsp;" : esc(i.place.text), dirHtml: esc(i.where) }))
            list.currentIndex = 0
            return
        }
        if (branchPicker) {
            mode = "branch"
            const names = branchList.map(b => b.name).filter(n => !merging || n !== repo.branch)
            const byName = n => branchList.find(b => b.name === n)
            const hits = Workspace.fuzzyFilter(names, t).map(h => ({ html: h.html + (byName(names[h.index]).remote ? "   <font color=\"" + Theme.comment + "\">remote</font>" : "")
                                                                          + (names[h.index] === repo.branch ? "   <font color=\"" + Theme.green + "\">current</font>" : ""),
                                                                  name: names[h.index], create: false }))
            const exact = names.indexOf(t.trim()) >= 0
            items = (t.trim() !== "" && !exact && !merging ? [{ html: "Create branch <b>" + t.trim().replace(/</g, "&lt;") + "</b>", name: t.trim(), create: true }] : []).concat(hits)
            list.currentIndex = 0
            return
        }
        if (languagePicker) {
            mode = "language"
            const langs = Workspace.languages()
            items = Workspace.fuzzyFilter(langs, t).slice(0, 200).map(h => ({ html: h.html, name: langs[h.index] }))
        } else if (t.startsWith(">")) {
            mode = "commands"
            const titles = commands.map(c => c.title)
            items = Workspace.fuzzyFilter(titles, t.substring(1).trim()).map(h => ({ html: h.html, keys: KeyMap.labels[commands[h.index].id] || "", run: commands[h.index].run }))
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
        else if (mode === "commands" || mode === "options") { close(); Qt.callLater(it.run) }
        else if (mode === "line") { if (it.line !== undefined) { close(); lineChosen(it.line, it.col) } }
        else if (mode === "language") { close(); languageChosen(it.name) }
        else if (mode === "places") { close(); placeChosen(it.place) }
        else if (mode === "branch") { close(); if (merging) mergeChosen(it.name); else branchChosen(it.name, it.create) }
        else if (mode === "prompt") { const run = prompt.run; close(); run(it.text) }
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
    Connections {
        target: root.repo
        function onBranchesReady(local, remote) {
            if (!root.branchPicker) return
            root.branchList = local.map(n => ({ name: n, remote: false })).concat(remote.map(n => ({ name: n, remote: true })))
            root.refresh()
        }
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
        PillField {
            id: field
            width: parent.width
            height: 48
            fontSize: 15
            icon: root.mode === "commands" ? Icons.bolt : root.mode === "line" ? Icons.hash
                : root.mode === "options" ? root.optionsIcon : root.mode === "places" ? Icons.search : root.mode === "language" ? Icons.code : Icons.search
            placeholder: root.options || root.prompt ? root.optionsTitle : root.places ? root.placesTitle : root.languagePicker ? "Select a language mode"
                       : root.branchPicker && root.merging ? "Merge which branch into " + root.repo.branch + "?"
                       : root.branchPicker ? "Switch branch, or type a name to create one"
                       : "Search files by name   ·   > commands   ·   : line"
            onTextChanged: root.refresh()
            onUpPressed: list.decrementCurrentIndex()
            onDownPressed: list.incrementCurrentIndex()
            onPageDownPressed: list.currentIndex = Math.min(list.count - 1, list.currentIndex + 8)
            onPageUpPressed: list.currentIndex = Math.max(0, list.currentIndex - 8)
            onAccepted: root.accept(list.currentIndex)
            onEscapePressed: root.close()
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
                readonly property bool tall: root.mode === "files" || root.mode === "places"
                width: list.width
                height: row.tall ? 46 : 38
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    x: 14
                    spacing: 10
                    SvgIcon {
                        visible: row.tall
                        anchors.verticalCenter: parent.verticalCenter
                        width: 16; height: 16
                        path: (row.modelData.severity || 0) > 0 ? Icons.warning : Icons.file
                        color: (row.modelData.severity || 0) > 0 ? Theme.severityColor(row.modelData.severity) : Theme.fileColor(row.modelData.suffix || "", row.modelData.name || "")
                    }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        Text {
                            textFormat: row.tall ? Text.StyledText : Text.RichText
                            width: row.tall ? Math.min(implicitWidth, row.width - 56) : implicitWidth
                            elide: row.tall ? Text.ElideRight : Text.ElideNone
                            text: (row.tall ? row.modelData.nameHtml : row.modelData.html) || ""
                            color: row.index === list.currentIndex ? Theme.fg : Theme.fgDim
                            font.family: Theme.uiFont
                            font.pixelSize: 14
                        }
                        Text {
                            visible: row.tall && row.modelData.dirHtml !== ""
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
                    // Only a moving mouse selects: not one the list happened to open under.
                    property point last: Qt.point(-1, -1)
                    onPositionChanged: (m) => {
                        const p = mapToItem(null, m.x, m.y)
                        if (last.x >= 0 && (p.x !== last.x || p.y !== last.y)) list.currentIndex = row.index
                        last = Qt.point(p.x, p.y)
                    }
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
