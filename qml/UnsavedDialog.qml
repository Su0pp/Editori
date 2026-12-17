import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: root
    property string fileName
    property int fileCount: 1
    signal saveRequested()
    signal discardRequested()
    signal cancelled()
    modal: true
    focus: true
    dim: true
    anchors.centerIn: Overlay.overlay
    width: 400
    padding: 26
    closePolicy: Popup.CloseOnEscape
    onClosed: if (!decided) cancelled()
    onAboutToShow: decided = false
    property bool decided: false

    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

    background: Rectangle { radius: Theme.radiusPanel; color: Theme.surface; border.color: Theme.surfaceHigh }

    enter: Transition {
        NumberAnimation { property: "scale"; from: 0.88; to: 1; duration: Theme.durMed; easing.type: Easing.OutBack }
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durFast }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 120 } }

    contentItem: ColumnLayout {
        spacing: 10
        focus: true
        Keys.onReturnPressed: { root.decided = true; root.close(); root.saveRequested() }
        Keys.onEnterPressed: { root.decided = true; root.close(); root.saveRequested() }
        Text {
            text: root.fileCount > 1 ? "Save changes to " + root.fileCount + " files?" : "Save changes?"
            color: Theme.fg
            font.family: Theme.uiFont
            font.pixelSize: 20
            font.weight: Font.DemiBold
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: root.fileCount > 1 ? "Some files have unsaved changes. They'll be lost if you don't save them."
                                     : root.fileName + " has unsaved changes. They'll be lost if you don't save them."
            color: Theme.fgDim
            font.family: Theme.uiFont
            font.pixelSize: 14
        }
        RowLayout {
            Layout.topMargin: 14
            Layout.fillWidth: true
            spacing: 8
            PillButton { kind: "text"; text: "Cancel"; onClicked: root.close() }
            Item { Layout.fillWidth: true }
            PillButton { kind: "tonal"; text: "Don't save"; onClicked: { root.decided = true; root.close(); root.discardRequested() } }
            PillButton { kind: "filled"; text: root.fileCount > 1 ? "Save all" : "Save"; onClicked: { root.decided = true; root.close(); root.saveRequested() } }
        }
    }
}
