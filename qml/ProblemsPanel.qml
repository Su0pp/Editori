import QtQuick
import QtQuick.Layouts
import Editori.Core

// Everything the language servers complain about, by file.
Rectangle {
    id: panel
    readonly property var model: Workspace.lang.problemModel
    readonly property bool hasFocus: list.activeFocus || filterField.input.activeFocus
    signal hideRequested()
    signal viewSelected(string view)
    signal openRequested(string path, int line, int col)
    signal fixRequested(string path, int line, int col)

    function focusList() {
        if (list.currentIndex < 0 && list.count > 1) list.currentIndex = 1   // the first problem
        list.forceActiveFocus()
    }
    function activate(row) {
        const r = model.at(row)
        if (r.path === undefined) return
        list.currentIndex = row
        if (r.file) model.toggle(row)
        else openRequested(r.path, r.line, r.col)
    }
    function fix(row) {
        const r = model.at(row)
        if (r.path !== undefined && !r.file) fixRequested(r.path, r.line, r.col)
    }
    function fixCurrent() { const r = model.at(list.currentIndex); fix(r.path !== undefined && !r.file ? list.currentIndex : 1) }
    function move(d) {
        if (list.count === 0) return
        list.currentIndex = Math.max(0, Math.min(list.count - 1, list.currentIndex + d))
        list.positionViewAtIndex(list.currentIndex, ListView.Contain)
    }

    radius: Theme.radiusPanel
    color: Theme.panel
    clip: true
    border.width: 1
    border.color: hasFocus ? Theme.tint(Theme.blue, 0.28) : "transparent"
    Behavior on border.color { ColorAnimation { duration: Theme.durMed } }

    Binding { target: panel.model; property: "active"; value: panel.visible }
    Binding { target: panel.model; property: "filter"; value: filterField.text }
    Binding { target: panel.model; property: "onlyPath"; value: onlyFile.checked && Workspace.currentFile ? Workspace.currentFile.path || "-" : "" }

    RowLayout {
        id: bar
        anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 12; rightMargin: 10; topMargin: 6 }
        height: 40
        spacing: 6

        BottomTabs { current: "problems"; onSelected: (v) => panel.viewSelected(v) }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 6
            Layout.minimumWidth: 0
            text: panel.model.total === 0 ? "No problems"
                : panel.model.shown === panel.model.total ? panel.model.total + (panel.model.total === 1 ? " problem" : " problems")
                : panel.model.shown + " of " + panel.model.total + " problems"
            color: Theme.muted
            elide: Text.ElideRight
            font.family: Theme.uiFont
            font.pixelSize: 12
        }
        PillField {
            id: filterField
            Layout.preferredWidth: Math.min(260, panel.width * 0.3)
            Layout.minimumWidth: 70
            Layout.preferredHeight: 30
            fontSize: 12
            color: Theme.surface
            icon: Icons.search
            placeholder: "Filter by file or text"
            onDownPressed: panel.focusList()
            onAccepted: panel.focusList()
            onEscapePressed: if (text !== "") text = ""; else panel.hideRequested()
        }
        SeverityChip { severity: 1; name: "errors"; checked: panel.model.showErrors; onClicked: panel.model.showErrors = !panel.model.showErrors }
        SeverityChip { severity: 2; name: "warnings"; checked: panel.model.showWarnings; onClicked: panel.model.showWarnings = !panel.model.showWarnings }
        SeverityChip { severity: 3; name: "information"; checked: panel.model.showInfo; onClicked: panel.model.showInfo = !panel.model.showInfo }
        ToggleChip { id: onlyFile; label: panel.width < 560 ? "File" : "This file"; tooltip: "Only show problems in the current file" }
        IconButton { visible: panel.width >= 560; icon: Icons.collapse; tooltip: "Collapse all files"; size: 30; onClicked: panel.model.setAllExpanded(false) }
        IconButton { icon: Icons.chevron; iconRotation: 90; tooltip: "Hide panel" + (KeyMap.hints["view.show-problems"] || ""); size: 30; onClicked: panel.hideRequested() }
    }
    component SeverityChip: Rectangle {
        id: chip
        property int severity
        property string name
        property bool checked
        signal clicked()
        implicitWidth: 28; implicitHeight: 26
        radius: height / 2
        color: checked ? Theme.tint(Theme.severityColor(severity), 0.16) : chipMouse.containsMouse ? Theme.surfaceHigh : "transparent"
        Behavior on color { ColorAnimation { duration: Theme.durFast } }
        SvgIcon { anchors.centerIn: parent; width: 14; height: 14; path: panel.severityIcon(chip.severity); color: chip.checked ? Theme.severityColor(chip.severity) : Theme.comment }
        MouseArea { id: chipMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: chip.clicked() }
        Tip { text: (chip.checked ? "Hide " : "Show ") + chip.name; shown: chipMouse.containsMouse }
    }
    function severityIcon(s) { return s === 1 ? Icons.error : s === 2 ? Icons.warningTriangle : Icons.info }

    ListView {
        id: list
        anchors { left: parent.left; right: parent.right; top: bar.bottom; bottom: parent.bottom; topMargin: 2; bottomMargin: 10 }
        clip: true
        model: panel.model
        interactive: false
        keyNavigationEnabled: false
        currentIndex: -1
        onCountChanged: if (activeFocus && currentIndex < 0 && count > 1) currentIndex = 1   // opened just now
        highlightFollowsCurrentItem: false
        reuseItems: true
        Keys.onPressed: (e) => {
            const row = panel.model.at(currentIndex)
            if (e.modifiers & (Qt.AltModifier | Qt.ShiftModifier | Qt.ControlModifier)) return
            switch (e.key) {
            case Qt.Key_Up: panel.move(-1); break
            case Qt.Key_Down: panel.move(1); break
            case Qt.Key_PageUp: panel.move(-Math.max(1, Math.floor(height / 28) - 1)); break
            case Qt.Key_PageDown: panel.move(Math.max(1, Math.floor(height / 28) - 1)); break
            case Qt.Key_Home: panel.move(-count); break
            case Qt.Key_End: panel.move(count); break
            case Qt.Key_Left: { const f = panel.model.fileRow(currentIndex); if (row.file ? row.expanded : true) { if (row.file) panel.model.toggle(f); else { currentIndex = f; panel.move(0) } } break }
            case Qt.Key_Right: if (row.file && !row.expanded) panel.model.toggle(currentIndex); break
            case Qt.Key_Return: case Qt.Key_Enter: panel.activate(currentIndex); break
            case Qt.Key_Escape: panel.hideRequested(); break
            default: return
            }
            e.accepted = true
        }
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
            required property string message
            required property string detail
            required property int severity
            required property int count
            required property bool expanded
            readonly property bool isFile: kind === "file"
            width: ListView.view.width
            height: isFile ? 30 : 28

            Rectangle {
                anchors { fill: parent; leftMargin: 8; rightMargin: 8; topMargin: 1; bottomMargin: 1 }
                radius: height / 2
                color: row.index === list.currentIndex && list.activeFocus ? Theme.tint(Theme.blue, 0.16) : rowMouse.containsMouse || fixMouse.containsMouse ? Theme.surface : "transparent"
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
                }
                SvgIcon { width: 15; height: 15; anchors.verticalCenter: parent.verticalCenter; path: Icons.file; color: Theme.fileColor(row.suffix, row.name) }
                Text { id: fileName; anchors.verticalCenter: parent.verticalCenter; text: row.name; color: Theme.fg; font.family: Theme.uiFont; font.pixelSize: 13; font.weight: Font.Medium }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, Math.max(0, row.width - fileName.width - 130))
                    text: row.dir
                    color: Theme.comment
                    elide: Text.ElideMiddle
                    font.family: Theme.uiFont
                    font.pixelSize: 11
                }
                StatusChip { anchors.verticalCenter: parent.verticalCenter; implicitHeight: 20; text: row.count; textColor: Theme.severityColor(row.severity) }
            }
            SvgIcon {
                visible: !row.isFile
                x: 38; width: 14; height: 14
                anchors.verticalCenter: parent.verticalCenter
                path: panel.severityIcon(row.severity)
                color: Theme.severityColor(row.severity)
            }
            Text {
                id: messageText
                visible: !row.isFile
                x: 62
                width: Math.min(implicitWidth, row.width - x - 60 - detailText.width - place.width)
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: row.message.split("\n", 1)[0]
                color: Theme.fgDim
                font.family: Theme.uiFont
                font.pixelSize: 13
            }
            Text {
                id: detailText
                visible: !row.isFile
                anchors { left: messageText.right; leftMargin: 10; verticalCenter: parent.verticalCenter }
                width: Math.min(implicitWidth, 220)
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: row.detail
                color: Theme.comment
                font.family: Theme.uiFont
                font.pixelSize: 11
            }
            Text {
                id: place
                visible: !row.isFile
                anchors { left: detailText.right; leftMargin: 10; verticalCenter: parent.verticalCenter }
                text: "Ln " + (row.line + 1) + ", Col " + (row.col + 1)
                color: Theme.muted
                font.family: Theme.uiFont
                font.pixelSize: 11
            }
            MouseArea {
                id: rowMouse
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: (m) => {
                    if (m.button === Qt.LeftButton) { panel.activate(row.index); return }
                    if (row.isFile) return
                    list.currentIndex = row.index
                    const path = row.path, line = row.line, col = row.col, message = row.message
                    const at = mapToItem(panel, m.x, m.y)
                    menu.show(at.x, at.y, [
                        { text: "Go to problem", icon: Icons.file, run: () => panel.openRequested(path, line, col) },
                        { text: "Quick fix…", icon: Icons.bulb, run: () => panel.fixRequested(path, line, col) },
                        null,
                        { text: "Copy message", icon: Icons.copy, run: () => Workspace.copyText(message) }])
                }
                // The whole message, when the row can't show it.
                Tip { text: row.isFile || (!messageText.truncated && row.message.indexOf("\n") < 0) ? "" : row.message.replace(/(.{90}\S*)\s/g, "$1\n"); shown: rowMouse.containsMouse && !fixMouse.containsMouse; delay: 700 }
            }
            Rectangle {
                visible: !row.isFile && (rowMouse.containsMouse || fixMouse.containsMouse)
                anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                width: 24; height: 24; radius: 9
                color: fixMouse.containsMouse ? Theme.surfaceHigh : "transparent"
                SvgIcon { anchors.centerIn: parent; width: 15; height: 15; path: Icons.bulb; color: Theme.yellow }
                MouseArea { id: fixMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: panel.fixRequested(row.path, row.line, row.col) }
                Tip { text: "Quick fix" + (KeyMap.hints["quick-fix"] || ""); shown: fixMouse.containsMouse }
            }
        }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.NoButton
            onWheel: (w) => {
                const dy = w.pixelDelta.y !== 0 ? w.pixelDelta.y * 2.4 : w.angleDelta.y / 120 * 150
                list.contentY = Math.max(list.originY, Math.min(list.originY + Math.max(0, list.contentHeight - list.height), list.contentY - dy))
            }
        }
    }
    Column {
        visible: list.count === 0
        anchors.centerIn: parent
        anchors.verticalCenterOffset: 16
        spacing: 8
        SvgIcon { anchors.horizontalCenter: parent.horizontalCenter; width: 26; height: 26; path: panel.model.total > 0 ? Icons.search : Icons.check; color: panel.model.total > 0 ? Theme.comment : Theme.green }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: panel.model.total > 0 ? "Nothing matches the filters" : "No problems found"
            color: Theme.comment
            font.family: Theme.uiFont
            font.pixelSize: 13
        }
    }
    ActionMenu { id: menu }
}
