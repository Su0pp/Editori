import QtQuick
import QtQuick.Layouts
import Editori.Core

// One editor group: tab strip, breadcrumb and a CodeView per tab.
Rectangle {
    id: panel
    required property var group
    property int groupIndex
    readonly property bool isActive: Workspace.activeGroupIndex === groupIndex
    readonly property var currentFile: group ? group.currentFile : null
    readonly property var currentView: {
        editors.count  // re-evaluate when tab editors are created/destroyed
        if (!group || group.currentIndex < 0) return null
        const it = editors.itemAt(group.currentIndex)
        return it ? it.view : null
    }
    signal closeRequested(int groupIndex, int index)
    signal splitRequested()

    radius: Theme.radiusPanel
    color: Theme.panel
    clip: true
    border.width: 1
    border.color: isActive && Workspace.groupCount > 1 ? Theme.tint(Theme.blue, 0.28) : "transparent"
    Behavior on border.color { ColorAnimation { duration: Theme.durMed } }

    function focusEditor() { if (isActive && currentView && !currentView.activeFocus) currentView.forceActiveFocus() }

    Connections {
        target: panel.group
        function onCurrentChanged() { if (panel.isActive) Qt.callLater(panel.focusEditor) }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        visible: panel.group && panel.group.count > 0

        RowLayout {
            Layout.fillWidth: true
            spacing: 0
            TabStrip {
                Layout.fillWidth: true
                group: panel.group
                groupIndex: panel.groupIndex
                groupActive: panel.isActive
                onCloseRequested: (i) => panel.closeRequested(panel.groupIndex, i)
            }
            IconButton {
                Layout.rightMargin: 10
                visible: Workspace.groupCount < 3
                icon: Icons.split
                size: 34
                onClicked: { Workspace.focusGroup(panel.groupIndex); panel.splitRequested() }
            }
        }

        // Breadcrumb
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 26
            Layout.rightMargin: 16
            Layout.bottomMargin: 6
            readonly property string rel: panel.currentFile ? (panel.currentFile.isUntitled ? panel.currentFile.name
                                                                : Workspace.relativePath(panel.currentFile.path)) : ""
            text: rel.split("/").join("  ›  ")
            elide: Text.ElideMiddle
            color: Theme.comment
            font.family: Theme.uiFont
            font.pixelSize: 12
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Repeater {
                id: editors
                model: panel.group
                delegate: Item {
                    id: ed
                    required property int index
                    required property var file
                    property alias view: code
                    anchors.fill: parent
                    visible: index === panel.group.currentIndex
                    CodeView {
                        id: code
                        anchors.fill: parent
                        anchors.rightMargin: 4
                        document: ed.file.document
                        highlighter: ed.file.highlighter
                        textColor: Theme.fg
                        lineNumberColor: Theme.outline
                        currentLineNumberColor: Theme.fgDim
                        currentLineColor: "#1f2335"
                        selectionColor: "#2e3c64"
                        caretColor: Theme.blue
                        indentGuideColor: "#24283b"
                        onActiveFocusChanged: if (activeFocus) Workspace.activeGroupIndex = panel.groupIndex
                    }
                    ScrollPill { view: code; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.right: parent.right; anchors.bottomMargin: 14; width: 14 }
                    ScrollPill { view: code; horizontal: true; anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.leftMargin: code.width - code.textAreaWidth; anchors.rightMargin: 16; height: 14 }
                }
            }
        }
        Item { Layout.preferredHeight: 8 }
    }

    // Empty state (only the first group can be empty: splitting needs an open file)
    Column {
        visible: !panel.group || panel.group.count === 0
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
            text: Workspace.rootPath !== "" ? "Pick a file, or press Ctrl+P" : "Open a folder to start"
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
                model: [["Go to file", "Ctrl+P"], ["Command palette", "Ctrl+Shift+P"], ["New file", "Ctrl+N"],
                        ["Open folder", "Ctrl+O"], ["Split editor", "Ctrl+\\"], ["Toggle sidebar", "Ctrl+B"]]
                delegate: Row {
                    required property var modelData
                    spacing: 10
                    Text { width: 130; text: modelData[0]; color: Theme.muted; font.family: Theme.uiFont; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter }
                    StatusChip { text: modelData[1]; textColor: Theme.fgDim }
                }
            }
        }
    }
}
