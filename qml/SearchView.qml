import QtQuick
import QtQuick.Layouts
import Editori.Core

// Sidebar "Search" view: project-wide search and replace.
Item {
    id: sv
    signal openMatch(string path, int line, int col, int length)
    readonly property var ps: Workspace.projectSearch
    property bool replaceShown: false
    property bool filtersShown: false

    function focusQuery(prefill) {
        if (prefill && prefill !== "") queryField.text = prefill
        queryField.focusAndSelect()
    }
    function run() {
        ps.search(queryField.text, caseChip.checked, wordChip.checked, regexChip.checked,
                  includeField.text, excludeField.text)
    }
    Timer { id: debounce; interval: 250; onTriggered: sv.run() }

    ConfirmDialog { id: confirm }

    ColumnLayout {
        id: controls
        anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 12; rightMargin: 12 }
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 2
            IconButton {
                size: 28
                icon: Icons.chevron
                tooltip: sv.replaceShown ? "Hide replace" : "Show replace"
                iconRotation: sv.replaceShown ? 90 : 0
                Behavior on iconRotation { NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutBack } }
                onClicked: sv.replaceShown = !sv.replaceShown
            }
            PillField {
                id: queryField
                Layout.fillWidth: true
                height: 34
                placeholder: "Search"
                invalid: sv.ps.error !== "" && !sv.ps.searching && sv.ps.matchCount === 0
                onTextChanged: debounce.restart()
                onAccepted: { debounce.stop(); sv.run() }
                ToggleChip { id: caseChip; label: "Aa"; tooltip: "Match case"; onToggled: sv.run() }
                ToggleChip { id: wordChip; label: "ab"; tooltip: "Match whole word"; onToggled: sv.run() }
                ToggleChip { id: regexChip; label: ".*"; tooltip: "Use regular expression"; onToggled: sv.run() }
            }
        }
        RowLayout {
            visible: sv.replaceShown
            Layout.fillWidth: true
            spacing: 2
            Item { Layout.preferredWidth: 28 }
            PillField {
                id: replaceField
                Layout.fillWidth: true
                height: 34
                placeholder: "Replace"
            }
            IconButton {
                size: 30
                icon: Icons.replaceAll
                tooltip: "Replace all"
                iconColor: sv.ps.matchCount > 0 && !sv.ps.searching ? Theme.blue : Theme.comment
                onClicked: {
                    if (sv.ps.matchCount === 0 || sv.ps.searching) return
                    const n = sv.ps.matchCount, f = sv.ps.fileCount
                    confirm.ask("Replace all?",
                                "Replace " + n + (n === 1 ? " match" : " matches") + " in " + f + (f === 1 ? " file" : " files")
                                + " with “" + replaceField.text + "”? Files that aren't open are saved right away. "
                                + "Open files keep the changes unsaved, so you can still undo them.",
                                "Replace all", () => sv.ps.replaceAll(replaceField.text))
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                Layout.leftMargin: 30
                text: sv.ps.error !== "" ? sv.ps.error
                    : sv.ps.searching ? "Searching…"
                    : queryField.text === "" ? ""
                    : sv.ps.matchCount === 0 ? "No results"
                    : sv.ps.matchCount + (sv.ps.matchCount === 1 ? " result in " : " results in ") + sv.ps.fileCount
                      + (sv.ps.fileCount === 1 ? " file" : " files") + (sv.ps.limited ? " (limited)" : "")
                color: sv.ps.error !== "" ? Theme.red : Theme.muted
                elide: Text.ElideRight
                font.family: Theme.uiFont
                font.pixelSize: 12
            }
            ToggleChip { label: "…"; tooltip: "Files to include and exclude"; checked: sv.filtersShown; onToggled: sv.filtersShown = checked }
        }
        PillField {
            id: includeField
            visible: sv.filtersShown
            Layout.fillWidth: true
            Layout.leftMargin: 30
            height: 30
            fontSize: 12
            placeholder: "Files to include (e.g. *.cpp, src/**)"
            onTextChanged: debounce.restart()
        }
        PillField {
            id: excludeField
            visible: sv.filtersShown
            Layout.fillWidth: true
            Layout.leftMargin: 30
            height: 30
            fontSize: 12
            placeholder: "Files to exclude"
            onTextChanged: debounce.restart()
        }
    }

    ListView {
        id: results
        anchors { left: parent.left; right: parent.right; top: controls.bottom; bottom: parent.bottom; topMargin: 8 }
        clip: true
        model: sv.ps
        boundsBehavior: Flickable.StopAtBounds
        reuseItems: true
        delegate: Item {
            id: row
            required property int index
            required property string kind
            required property string path
            required property string name
            required property string dir
            required property string suffix
            required property int line
            required property int col
            required property int length
            required property string preview
            required property int matchCount
            required property bool expanded
            readonly property bool isFile: kind === "file"
            width: ListView.view.width
            height: isFile ? 30 : 26

            Rectangle {
                anchors { fill: parent; leftMargin: 8; rightMargin: 8; topMargin: 1; bottomMargin: 1 }
                radius: height / 2
                color: rowMouse.containsMouse ? Theme.surface : "transparent"
                Behavior on color { ColorAnimation { duration: Theme.durFast } }
            }
            Row {
                visible: row.isFile
                x: 14
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                SvgIcon {
                    width: 16; height: 16
                    anchors.verticalCenter: parent.verticalCenter
                    path: Icons.chevron
                    color: Theme.muted
                    rotation: row.expanded ? 90 : 0
                    Behavior on rotation { NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutBack } }
                }
                SvgIcon {
                    width: 15; height: 15
                    anchors.verticalCenter: parent.verticalCenter
                    path: Icons.file
                    color: Theme.fileColor(row.suffix, row.name)
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.name
                    color: Theme.fg
                    font.family: Theme.uiFont
                    font.pixelSize: 13
                    font.weight: Font.Medium
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(0, row.width - x - 70)
                    text: row.dir
                    color: Theme.comment
                    elide: Text.ElideMiddle
                    font.family: Theme.uiFont
                    font.pixelSize: 11
                }
            }
            StatusChip {
                visible: row.isFile
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                implicitHeight: 20
                text: row.matchCount
                textColor: Theme.fgDim
            }
            Text {
                visible: !row.isFile
                x: 44
                width: row.width - x - 12
                anchors.verticalCenter: parent.verticalCenter
                clip: true
                textFormat: Text.RichText
                text: "<font color=\"" + Theme.comment + "\">" + (row.line + 1) + "</font>&nbsp;&nbsp;" + row.preview
                color: Theme.fgDim
                font.family: Theme.uiFont
                font.pixelSize: 12
            }
            MouseArea {
                id: rowMouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: row.isFile ? sv.ps.toggle(row.index) : sv.openMatch(row.path, row.line, row.col, row.length)
            }
        }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.NoButton
            onWheel: (w) => {
                const dy = w.pixelDelta.y !== 0 ? w.pixelDelta.y * 2.4 : w.angleDelta.y / 120 * 180
                results.contentY = Math.max(0, Math.min(results.contentHeight - results.height, results.contentY - dy))
            }
        }
    }

    Column {
        visible: Workspace.rootPath === ""
        anchors.centerIn: parent
        Text { text: "Open a folder to search it"; color: Theme.muted; font.family: Theme.uiFont; font.pixelSize: 13 }
    }
}
