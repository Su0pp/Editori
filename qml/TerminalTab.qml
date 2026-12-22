import QtQuick
import Editori.Core

// One tab of the terminal panel. A task's tab also shows how it went, and can stop it or run it again.
Item {
    id: root
    property var terms
    property bool focused: false            // the terminal has the keyboard
    required property int tab
    required property int panes
    required property string tabTitle
    required property string tabState       // "" for a shell; running, ok, failed or stopped
    readonly property bool current: tab === terms.currentTab
    readonly property bool hovered: mouse.containsMouse || closer.hovered || again.hovered || stopper.hovered
    readonly property color accent: tabState === "failed" ? Theme.red : tabState === "stopped" ? Theme.yellow : tabState === "running" ? Theme.blue : Theme.green
    signal chosen()
    width: content.implicitWidth + 20
    height: 32

    component TabButton: Rectangle {
        id: button
        property string icon
        property string tooltip
        readonly property bool hovered: buttonMouse.containsMouse
        signal clicked()
        width: 18; height: 18
        radius: 9
        anchors.verticalCenter: parent.verticalCenter
        opacity: root.hovered || root.current ? 1 : 0
        color: hovered ? Theme.surfaceHigh : "transparent"
        SvgIcon { anchors.centerIn: parent; width: 13; height: 13; path: button.icon; color: button.hovered ? Theme.fg : Theme.muted }
        MouseArea { id: buttonMouse; anchors.fill: parent; hoverEnabled: true; onClicked: button.clicked() }
        Tip { text: button.tooltip; shown: button.hovered }
    }

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: root.current ? Theme.tint(root.accent, root.focused ? 0.16 : 0.09) : root.hovered ? Theme.surface : "transparent"
        Behavior on color { ColorAnimation { duration: Theme.durFast } }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
        onClicked: (m) => { if (m.button === Qt.MiddleButton) root.terms.closeTab(root.tab); else root.chosen() }
    }
    Row {
        id: content
        x: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 5
        SvgIcon {
            id: stateIcon
            visible: root.tabState !== ""
            anchors.verticalCenter: parent.verticalCenter
            width: 13; height: 13
            path: root.tabState === "running" ? Icons.play : root.tabState === "ok" ? Icons.check : root.tabState === "stopped" ? Icons.stop : Icons.error
            color: root.accent
            SequentialAnimation on opacity {
                running: root.tabState === "running" && root.visible
                loops: Animation.Infinite
                alwaysRunToEnd: true
                NumberAnimation { to: 0.35; duration: 700; easing.type: Easing.InOutSine }
                NumberAnimation { to: 1; duration: 700; easing.type: Easing.InOutSine }
            }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: root.tabTitle !== "" ? root.tabTitle : "terminal"
            color: root.current ? root.accent : Theme.muted
            font.family: Theme.uiFont
            font.pixelSize: 12
            font.weight: root.current ? Font.DemiBold : Font.Medium
            elide: Text.ElideRight
            width: Math.min(implicitWidth, 200)
        }
        Rectangle {
            visible: root.panes > 1
            anchors.verticalCenter: parent.verticalCenter
            width: 16; height: 16; radius: 5
            color: Theme.tint(root.current ? root.accent : Theme.muted, 0.18)
            Text { anchors.centerIn: parent; text: root.panes; color: root.current ? root.accent : Theme.muted; font.family: Theme.uiFont; font.pixelSize: 10; font.weight: Font.DemiBold }
        }
        TabButton { id: stopper; visible: root.tabState === "running"; icon: Icons.stop; tooltip: "Stop"; onClicked: root.terms.stopTask(root.tab) }
        TabButton { id: again; visible: root.tabState !== ""; icon: Icons.refresh; tooltip: root.tabState === "running" ? "Stop and run again" : "Run again"; onClicked: root.terms.restartTask(root.tab) }
        TabButton { id: closer; icon: Icons.close; tooltip: root.panes > 1 ? "Close all " + root.panes + " panes" : "Close terminal"; onClicked: root.terms.closeTab(root.tab) }
    }
}
