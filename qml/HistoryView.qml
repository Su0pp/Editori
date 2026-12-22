import QtQuick
import Editori.Core

// Commits of the selected repository, or of one file.
Item {
    id: root
    readonly property var log: Workspace.gitLog
    property bool active: false
    Binding { target: root.log; property: "active"; value: root.active }

    Rectangle {   // only this file's commits
        id: fileChip
        visible: root.log.file !== ""
        anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 12; rightMargin: 12 }
        height: visible ? 30 : 0
        radius: 15
        color: Theme.tint(Theme.blue, 0.12)
        SvgIcon { x: 11; width: 14; height: 14; anchors.verticalCenter: parent.verticalCenter; path: Icons.file; color: Theme.blue }
        Text {
            anchors { left: parent.left; leftMargin: 32; right: parent.right; rightMargin: 34; verticalCenter: parent.verticalCenter }
            text: root.log.file
            elide: Text.ElideLeft
            color: Theme.blue
            font.family: Theme.uiFont
            font.pixelSize: 12
            font.weight: Font.Medium
        }
        IconButton { anchors { right: parent.right; rightMargin: 3; verticalCenter: parent.verticalCenter } size: 24; icon: Icons.close; tooltip: "Show every commit"; onClicked: root.log.file = "" }
    }
    ListView {
        id: list
        anchors { left: parent.left; right: parent.right; top: fileChip.bottom; bottom: parent.bottom; topMargin: fileChip.visible ? 6 : 0 }
        clip: true
        model: root.log
        boundsBehavior: Flickable.StopAtBounds
        cacheBuffer: 600
        delegate: Item {
            id: row
            required property int index
            required property string kind
            required property string oid
            required property string shortOid
            required property string author
            required property string when
            required property string subject
            required property var refs
            required property bool expanded
            required property string rel
            required property string name
            required property string dir
            required property string orig
            required property string status
            required property string suffix
            readonly property bool isFile: kind === "file"
            width: ListView.view.width
            height: isFile ? 28 : refs.length > 0 ? 62 : 44

            Rectangle {
                anchors { fill: parent; leftMargin: 8; rightMargin: 8; topMargin: 1; bottomMargin: 1 }
                radius: row.isFile ? height / 2 : 13
                color: mouse.containsMouse ? Theme.surface : "transparent"
                Behavior on color { ColorAnimation { duration: Theme.durFast } }
            }
            // A commit
            Item {
                visible: !row.isFile
                anchors { fill: parent; leftMargin: 14; rightMargin: 18 }
                SvgIcon { visible: root.log.file === ""; width: 14; height: 14; y: 9; path: Icons.chevron; color: Theme.muted; rotation: row.expanded ? 90 : 0; Behavior on rotation { NumberAnimation { duration: Theme.durFast } } }
                Column {
                    x: 20
                    y: 5
                    width: parent.width - x
                    spacing: 2
                    Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: row.subject; color: Theme.fg; font.family: Theme.uiFont; font.pixelSize: 13 }
                    Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: row.author + "  ·  " + row.when; color: Theme.comment; font.family: Theme.uiFont; font.pixelSize: 11 }
                    Text {   // branches and tags that point here
                        visible: row.refs.length > 0
                        width: parent.width
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: row.refs.map(r => r.replace("HEAD -> ", "").replace("tag: ", "🏷 ")).join("   ")
                        color: Theme.magenta
                        font.family: Theme.uiFont
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }
                }
            }
            // A file it changed
            Row {
                visible: row.isFile
                x: 36
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                SvgIcon { width: 14; height: 14; anchors.verticalCenter: parent.verticalCenter; path: Icons.file; color: Theme.fileColor(row.suffix, row.name) }
                Text {
                    id: nameText
                    width: Math.min(implicitWidth, row.width - 90)
                    elide: Text.ElideRight
                    text: row.name
                    color: row.status === "D" ? Theme.muted : Theme.fgDim
                    font.strikeout: row.status === "D"
                    font.family: Theme.uiFont
                    font.pixelSize: 13
                }
                Text { anchors.baseline: nameText.baseline; width: Math.min(implicitWidth, Math.max(0, row.width - 96 - nameText.width)); elide: Text.ElideMiddle; text: row.dir; color: Theme.comment; font.family: Theme.uiFont; font.pixelSize: 11 }
            }
            Text { visible: row.isFile; anchors { right: parent.right; rightMargin: 22; verticalCenter: parent.verticalCenter } text: row.status; color: Theme.gitColor(row.status); font.family: "JetBrains Mono"; font.pixelSize: 12; font.weight: Font.Bold }
            MouseArea {
                id: mouse
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: (m) => {
                    if (m.button === Qt.RightButton) {
                        const p = mapToItem(root, m.x, m.y), oid = row.oid, subject = row.subject, rel = row.rel
                        const acts = [{ text: "Copy commit id", icon: Icons.copy, run: () => Workspace.copyText(oid) }]
                        if (!row.isFile) acts.push({ text: "Copy message", icon: Icons.copy, run: () => Workspace.copyText(subject) })
                        else acts.push({ text: "History of this file", icon: Icons.clock, run: () => root.log.file = rel })
                        menu.show(p.x, p.y, acts)
                    } else if (row.isFile || root.log.file !== "") Workspace.openCommitDiff(root.log.repo, row.oid, row.rel, row.orig)
                    else root.log.toggle(row.index)
                }
                Tip { text: row.isFile ? row.rel + (row.orig !== "" ? "\nwas " + row.orig : "") : row.subject.replace(/(.{70}\S*)\s/g, "$1\n") + "\n" + row.author + ", " + row.when + "  ·  " + row.shortOid; shown: mouse.containsMouse; delay: 700 }
            }
        }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.NoButton
            onWheel: (w) => {
                const dy = w.pixelDelta.y !== 0 ? w.pixelDelta.y * 2.4 : w.angleDelta.y / 120 * 180
                list.contentY = Math.max(list.originY, Math.min(list.originY + Math.max(0, list.contentHeight - list.height), list.contentY - dy))
            }
        }
    }
    Text {
        visible: list.count === 0
        anchors { top: list.top; topMargin: 26; horizontalCenter: parent.horizontalCenter }
        text: root.log.loading ? "Reading history…" : root.log.file !== "" ? "This file has no commits yet" : "No commits yet"
        color: Theme.comment
        font.family: Theme.uiFont
        font.pixelSize: 13
    }
    ActionMenu { id: menu }
}
