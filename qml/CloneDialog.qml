import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Editori.Core

// Clone a git repository into a new folder, and open it.
Popup {
    id: root
    signal cloned(string path)
    readonly property var git: Workspace.cloner
    property string place
    readonly property string folder: git.folderName(address.text)
    modal: true
    focus: true
    dim: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(520, parent ? parent.width - 40 : 520)
    padding: 26
    closePolicy: git.running ? Popup.NoAutoClose : Popup.CloseOnEscape

    function show() {
        if (!git.running) {
            address.text = git.fromClipboard()
            place = git.place(Workspace.rootPath)
            git.forgetError()
        }
        open()
        address.focusAndSelect()
    }
    function setPlace(path) { place = path.startsWith("file://") ? decodeURIComponent(path.substring(7)) : path; git.forgetError() }
    function shown(path) { return Workspace.relativePath(path) }
    function start() { if (!git.running) git.start(address.text, place) }

    Connections {
        target: root.git
        function onDone(folder) { root.close(); root.cloned(folder) }
    }

    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }
    background: Rectangle { radius: Theme.radiusPanel; color: Theme.surface; border.color: Theme.surfaceHigh }
    enter: Transition {
        NumberAnimation { property: "scale"; from: 0.88; to: 1; duration: Theme.durMed; easing.type: Easing.OutBack }
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durFast }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 120 } }

    contentItem: ColumnLayout {
        spacing: 12
        Text { text: "Clone a repository"; color: Theme.fg; font.family: Theme.uiFont; font.pixelSize: 20; font.weight: Font.DemiBold }
        PillField {
            id: address
            Layout.fillWidth: true
            Layout.topMargin: 4
            implicitHeight: 42
            fontSize: 14
            enabled: !root.git.running
            icon: Icons.branch
            placeholder: "Address, or owner/name on GitHub"
            input.onTextChanged: root.git.forgetError()
            onAccepted: root.start()
            onEscapePressed: if (!root.git.running) root.close()
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            SvgIcon { Layout.leftMargin: 12; implicitWidth: 17; implicitHeight: 17; path: Icons.folder; color: Theme.yellow }
            Text {
                Layout.fillWidth: true
                text: "Into " + root.shown(root.place + (root.folder !== "" ? "/" + root.folder : ""))
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                color: Theme.fgDim
                font.family: Theme.uiFont
                font.pixelSize: 13
            }
            PillButton {
                kind: "text"
                text: "Change…"
                enabled: !root.git.running
                opacity: enabled ? 1 : 0.4
                onClicked: Workspace.picker.open("clone", "Clone into", root.place)
            }
        }
        Item {   // how far it is, or what went wrong
            Layout.fillWidth: true
            implicitHeight: Math.max(34, message.implicitHeight)
            Text {
                id: message
                visible: !root.git.running && root.git.error !== ""
                width: parent.width
                leftPadding: 12
                text: root.git.error
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                maximumLineCount: 4
                elide: Text.ElideRight
                color: Theme.red
                font.family: Theme.uiFont
                font.pixelSize: 13
            }
            Column {
                visible: root.git.running
                anchors { left: parent.left; right: parent.right; leftMargin: 12; rightMargin: 12; verticalCenter: parent.verticalCenter }
                spacing: 8
                Text {
                    text: root.git.step + (root.git.progress >= 0 ? "  " + Math.round(root.git.progress * 100) + "%" : "…")
                    color: Theme.fgDim
                    font.family: Theme.uiFont
                    font.pixelSize: 12
                }
                Rectangle {
                    width: parent.width; height: 8; radius: 4
                    color: Theme.surfaceHigh
                    Rectangle {
                        width: Math.max(8, parent.width * Math.max(0, root.git.progress))
                        height: 8; radius: 4
                        color: Theme.blue
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            PillButton { kind: "text"; text: root.git.running ? "Stop" : "Cancel"; onClicked: if (root.git.running) root.git.cancel(); else root.close() }
            PillButton {
                text: "Clone"
                enabled: !root.git.running && root.folder !== ""
                opacity: enabled ? 1 : 0.4
                onClicked: root.start()
            }
        }
    }
}
