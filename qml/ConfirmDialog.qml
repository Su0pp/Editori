import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Generic yes/no confirmation in the same style as UnsavedDialog.
Popup {
    id: root
    property string title
    property string message
    property string confirmText: "OK"
    property bool destructive: false
    property var onConfirm: null
    modal: true
    focus: true
    dim: true
    anchors.centerIn: Overlay.overlay
    width: 420
    padding: 26
    closePolicy: Popup.CloseOnEscape

    function ask(title, message, confirmText, callback) {
        root.title = title
        root.message = message
        root.confirmText = confirmText
        root.onConfirm = callback
        open()
    }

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
        Keys.onReturnPressed: { root.close(); if (root.onConfirm) root.onConfirm() }
        Keys.onEnterPressed: { root.close(); if (root.onConfirm) root.onConfirm() }
        Text { text: root.title; color: Theme.fg; font.family: Theme.uiFont; font.pixelSize: 20; font.weight: Font.DemiBold }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: root.message
            color: Theme.fgDim
            font.family: Theme.uiFont
            font.pixelSize: 14
        }
        RowLayout {
            Layout.topMargin: 14
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            PillButton { kind: "text"; text: "Cancel"; onClicked: root.close() }
            PillButton {
                kind: "filled"
                text: root.confirmText
                onClicked: { root.close(); if (root.onConfirm) root.onConfirm() }
            }
        }
    }
}
