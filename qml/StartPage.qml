import QtQuick
import QtQuick.Layouts
import Editori.Core

// What an empty editor shows: ways to start, and the folders opened last.
Flickable {
    id: page
    signal run(string id)              // a command from the palette
    signal folderChosen(string path)
    readonly property bool narrow: width < 640
    readonly property var folders: Workspace.recentFolders
    contentWidth: width
    contentHeight: Math.max(height, col.implicitHeight + 48)
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    interactive: contentHeight > height

    component Heading: Text {
        color: Theme.muted
        font.family: Theme.uiFont
        font.pixelSize: 13
        font.weight: Font.DemiBold
        leftPadding: 12
        bottomPadding: 4
    }
    // A line that can be clicked, or reached with Tab.
    component Choice: Rectangle {
        id: choice
        property string icon
        property color accent: Theme.blue
        property string label
        property string detail
        property string keys
        property string tooltip
        signal chosen()
        Layout.fillWidth: true
        implicitHeight: 44
        radius: mouse.pressed ? Theme.radiusSmall : height / 2
        color: mouse.pressed ? Theme.surfaceHigh : mouse.containsMouse || activeFocus ? Theme.surface : "transparent"
        border.width: activeFocus ? 1 : 0
        border.color: Theme.tint(Theme.blue, 0.55)
        activeFocusOnTab: true
        onActiveFocusChanged: {   // in a small window it may be out of sight
            if (!activeFocus) return
            const top = mapToItem(page.contentItem, 0, 0).y
            page.contentY = Math.max(0, Math.min(page.contentHeight - page.height, Math.max(top + height + 24 - page.height, Math.min(page.contentY, top - 40))))
        }
        Keys.onReturnPressed: chosen()
        Keys.onEnterPressed: chosen()
        Keys.onSpacePressed: chosen()
        Behavior on radius { NumberAnimation { duration: Theme.durFast; easing.type: Easing.OutBack } }
        Behavior on color { ColorAnimation { duration: Theme.durFast } }
        Rectangle {
            id: badge
            x: 6
            anchors.verticalCenter: parent.verticalCenter
            width: 32; height: 32
            radius: mouse.containsMouse ? 16 : 11
            color: Theme.tint(choice.accent, 0.14)
            Behavior on radius { NumberAnimation { duration: Theme.durFast; easing.type: Easing.OutBack } }
            SvgIcon { anchors.centerIn: parent; width: 17; height: 17; path: choice.icon; color: choice.accent }
        }
        Text {
            id: name
            anchors { left: badge.right; leftMargin: 12; verticalCenter: parent.verticalCenter }
            width: Math.min(implicitWidth, choice.width - x - 14 - (chip.visible ? chip.width + 8 : 0))
            text: choice.label
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: Theme.fg
            font.family: Theme.uiFont
            font.pixelSize: 14
            font.weight: Font.Medium
        }
        Text {
            id: more
            visible: text !== "" && width > 20
            anchors { left: name.right; leftMargin: 10; right: parent.right; rightMargin: 14; baseline: name.baseline }
            text: choice.detail
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            color: Theme.comment
            font.family: Theme.uiFont
            font.pixelSize: 12
        }
        StatusChip {
            id: chip
            visible: text !== ""
            anchors { right: parent.right; rightMargin: 9; verticalCenter: parent.verticalCenter }
            text: choice.keys
            color: mouse.containsMouse || choice.activeFocus ? Theme.surfaceHigh : Theme.surface
        }
        MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: choice.chosen() }
        Tip { text: choice.tooltip; shown: mouse.containsMouse }
    }
    function keysFor(id) { return (KeyMap.labels[id] || "").split(" / ")[0] }

    ColumnLayout {
        id: col
        width: Math.min(page.width - 48, page.narrow ? 420 : 820)
        x: Math.round((page.width - width) / 2)
        y: Math.max(24, Math.round((page.contentHeight - implicitHeight) / 2))
        spacing: 26

        Row {
            Layout.leftMargin: 6
            spacing: 16
            Rectangle {
                width: 56; height: 56
                radius: 20
                color: Theme.tint(Theme.magenta, 0.12)
                SvgIcon { anchors.centerIn: parent; width: 28; height: 28; path: Icons.code; color: Theme.magenta }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                Text { text: "Editori"; color: Theme.fg; font.family: Theme.uiFont; font.pixelSize: 24; font.weight: Font.DemiBold }
                Text {
                    text: Workspace.rootPath !== "" ? "Pick a file from " + Workspace.rootName + ", or start something else" : "Open a folder to start"
                    textFormat: Text.PlainText
                    color: Theme.muted
                    font.family: Theme.uiFont
                    font.pixelSize: 13
                }
            }
        }

        GridLayout {
            Layout.fillWidth: true
            columns: page.narrow || page.folders.length === 0 ? 1 : 2
            columnSpacing: 28
            rowSpacing: 22

            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                spacing: 2
                Heading { text: "Start" }
                Choice { icon: Icons.newFile; label: "New file"; keys: page.keysFor("file.new-file"); onChosen: page.run("file.new-file") }
                Choice { icon: Icons.file; accent: Theme.cyan; label: "Open file…"; keys: page.keysFor("file.open-file"); onChosen: page.run("file.open-file") }
                Choice { icon: Icons.folderOpen; accent: Theme.yellow; label: "Open folder…"; keys: page.keysFor("file.open-folder"); onChosen: page.run("file.open-folder") }
                Choice { icon: Icons.branch; accent: Theme.green; label: "Clone a git repository…"; keys: page.keysFor("git.clone-repository"); onChosen: page.run("git.clone-repository") }
            }
            ColumnLayout {
                visible: page.folders.length > 0
                Layout.alignment: Qt.AlignTop
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                spacing: 2
                Heading { text: "Recent folders" }
                Repeater {
                    model: page.folders
                    Choice {
                        required property var modelData
                        icon: Icons.folder
                        label: modelData.name
                        detail: modelData.where
                        tooltip: modelData.path
                        onChosen: page.folderChosen(modelData.path)
                    }
                }
            }
        }

        Flow {   // where to go from the keyboard
            Layout.fillWidth: true
            Layout.leftMargin: 12
            spacing: 18
            Repeater {
                model: [["Go to file", "go-to-file"], ["Command palette", "command-palette"], ["Toggle sidebar", "view.toggle-sidebar"], ["Terminal", "terminal.toggle-terminal"]]
                delegate: Row {
                    required property var modelData
                    visible: chip.text !== ""
                    spacing: 8
                    Text { text: modelData[0]; color: Theme.comment; font.family: Theme.uiFont; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter }
                    StatusChip { id: chip; text: page.keysFor(modelData[1]) }
                }
            }
        }
    }
}
