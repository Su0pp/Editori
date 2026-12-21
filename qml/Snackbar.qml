import QtQuick
import QtQuick.Layouts
import Editori.Core

// M3 snackbar for workspace notices (stays until dismissed).
Rectangle {
    id: root
    readonly property bool shown: Workspace.notice !== ""
    width: Math.min(parent.width - 40, row.implicitWidth + 30)
    height: 48
    radius: Theme.radiusCard
    color: Theme.surfaceHigh
    border.color: Theme.tint(Theme.yellow, 0.35)
    opacity: shown ? 1 : 0
    scale: shown ? 1 : 0.9
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Theme.durFast } }
    Behavior on scale { NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutBack } }
    RowLayout {
        id: row
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 6
        spacing: 10
        SvgIcon { Layout.preferredWidth: 18; Layout.preferredHeight: 18; path: Icons.warning; color: Theme.yellow }
        Text {
            Layout.fillWidth: true
            Layout.maximumWidth: 640
            text: Workspace.notice
            color: Theme.fg
            elide: Text.ElideRight
            font.family: Theme.uiFont
            font.pixelSize: 13
        }
        IconButton { icon: Icons.close; tooltip: "Dismiss"; size: 32; onClicked: Workspace.clearNotice() }
    }
}
