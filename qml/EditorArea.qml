import QtQuick
import QtQuick.Layouts
import Editori.Core

Rectangle {
    id: root
    radius: Theme.radiusPanel
    color: Theme.panel
    clip: true

    function focusEditor() { code.forceActiveFocus() }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 0
        spacing: 0
        visible: Workspace.hasFile

        // File header
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 56
            Layout.leftMargin: 16
            Layout.rightMargin: 12
            spacing: 10

            Rectangle {
                id: fileChip
                Layout.preferredHeight: 36
                Layout.preferredWidth: chipRow.implicitWidth + 28
                Layout.maximumWidth: root.width * 0.7
                radius: height / 2
                color: Theme.surface
                RowLayout {
                    id: chipRow
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 8
                    SvgIcon {
                        Layout.preferredWidth: 16; Layout.preferredHeight: 16
                        path: Icons.file
                        color: Theme.fileColor(Workspace.currentName.split(".").pop().toLowerCase(), Workspace.currentName)
                    }
                    Text {
                        text: Workspace.currentName
                        color: Theme.fg
                        font.family: Theme.uiFont
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                    }
                    Text {
                        readonly property string dir: {
                            const p = Workspace.relativePath
                            const i = p.lastIndexOf("/")
                            return i > 0 ? p.substring(0, i) : ""
                        }
                        visible: dir !== ""
                        Layout.fillWidth: true
                        text: dir
                        elide: Text.ElideMiddle
                        color: Theme.comment
                        font.family: Theme.uiFont
                        font.pixelSize: 12
                    }
                    Rectangle {
                        Layout.preferredWidth: 8; Layout.preferredHeight: 8
                        radius: 4
                        color: Theme.orange
                        scale: Workspace.modified ? 1 : 0
                        visible: scale > 0
                        Behavior on scale { NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutBack } }
                    }
                }
            }
            Item { Layout.fillWidth: true }
            IconButton {
                icon: Icons.save
                size: 34
                iconColor: Workspace.modified ? Theme.blue : Theme.comment
                onClicked: Workspace.save()
            }
        }

        // Notice banner
        Rectangle {
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            Layout.bottomMargin: 6
            Layout.preferredHeight: Workspace.notice !== "" ? 42 : 0
            visible: Layout.preferredHeight > 0
            radius: Theme.radiusCard
            color: Theme.tint(Theme.yellow, 0.12)
            Behavior on Layout.preferredHeight { NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutBack } }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 6
                spacing: 10
                SvgIcon { Layout.preferredWidth: 18; Layout.preferredHeight: 18; path: Icons.warning; color: Theme.yellow }
                Text { Layout.fillWidth: true; text: Workspace.notice; color: Theme.fg; elide: Text.ElideRight; font.family: Theme.uiFont; font.pixelSize: 13 }
                IconButton { icon: Icons.close; size: 30; onClicked: Workspace.clearNotice() }
            }
        }

        // Editor surface
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            CodeView {
                id: code
                anchors.fill: parent
                anchors.rightMargin: 4
                document: Workspace.document
                highlighter: Workspace.highlighter
                focus: true
                textColor: Theme.fg
                lineNumberColor: Theme.outline
                currentLineNumberColor: Theme.fgDim
                currentLineColor: "#1f2335"
                selectionColor: "#2e3c64"
                caretColor: Theme.blue
                indentGuideColor: "#24283b"
            }
            ScrollPill { view: code; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.right: parent.right; anchors.bottomMargin: 14; width: 14 }
            ScrollPill { view: code; horizontal: true; anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.leftMargin: code.width - code.textAreaWidth; anchors.rightMargin: 16; height: 14 }
        }

        // Status bar
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 42
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            spacing: 6
            StatusChip {
                text: "Ln " + code.cursorLine + ", Col " + code.cursorColumn
                color: Theme.tint(Theme.blue, 0.16)
                textColor: Theme.blue
            }
            StatusChip {
                visible: code.cursorCount > 1 || code.selectedChars > 0
                text: (code.cursorCount > 1 ? code.cursorCount + " cursors" : "")
                      + (code.cursorCount > 1 && code.selectedChars > 0 ? " · " : "")
                      + (code.selectedChars > 0 ? code.selectedChars + " selected" : "")
            }
            Item { Layout.fillWidth: true }
            StatusChip { text: "Spaces: 4" }
            StatusChip { text: "UTF-8" }
            StatusChip { text: Workspace.eolName }
            StatusChip { text: Workspace.languageName; textColor: Theme.magenta; color: Theme.tint(Theme.magenta, 0.14) }
        }
    }

    // Empty state
    Column {
        visible: !Workspace.hasFile
        anchors.centerIn: parent
        spacing: 18
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 88; height: 88
            radius: 30
            color: Theme.tint(Theme.magenta, 0.12)
            SvgIcon { anchors.centerIn: parent; width: 40; height: 40; path: Icons.code; color: Theme.magenta }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: Workspace.rootPath !== "" ? "Pick a file from the sidebar" : "Open a folder to start"
            color: Theme.fg
            font.family: Theme.uiFont
            font.pixelSize: 18
            font.weight: Font.DemiBold
        }
        Grid {
            anchors.horizontalCenter: parent.horizontalCenter
            columns: 2
            columnSpacing: 18
            rowSpacing: 8
            Repeater {
                model: [["Open folder", "Ctrl+O"], ["Save", "Ctrl+S"], ["Toggle sidebar", "Ctrl+B"],
                        ["Add next match", "Ctrl+D"], ["Comment line", "Ctrl+/"], ["Move line", "Alt+↑ ↓"]]
                delegate: Row {
                    required property var modelData
                    spacing: 10
                    Text { width: 120; text: modelData[0]; color: Theme.muted; font.family: Theme.uiFont; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter }
                    StatusChip { text: modelData[1]; textColor: Theme.fgDim }
                }
            }
        }
    }
}
