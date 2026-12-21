import QtQuick
import Editori.Core

// Suggestions under the caret. Never takes focus: CodeView forwards its keys.
Rectangle {
    id: root
    required property var view
    required property var file
    readonly property var model: Workspace.lang.completion
    readonly property bool shown: model.active && model.file === file && view.activeFocus
    readonly property int rowHeight: 28
    readonly property rect at: { view.contentY; view.contentX; view.lineHeight; return shown ? view.rectAt(model.line, model.column) : Qt.rect(0, 0, 0, 0) }
    readonly property bool above: at.y + at.height + height + 4 > view.height && at.y > height + 4

    function key(k) {
        if (k === Qt.Key_Up) list.currentIndex = list.currentIndex > 0 ? list.currentIndex - 1 : list.count - 1
        else if (k === Qt.Key_Down) list.currentIndex = (list.currentIndex + 1) % list.count
        else if (k === Qt.Key_PageUp) list.currentIndex = Math.max(0, list.currentIndex - 8)
        else if (k === Qt.Key_PageDown) list.currentIndex = Math.min(list.count - 1, list.currentIndex + 8)
        else if (k === Qt.Key_Escape) Workspace.lang.dismissCompletion()
        else Workspace.lang.acceptCompletion(list.currentIndex)
    }

    visible: shown
    z: 30
    x: Math.max(4, Math.min(at.x - 38, view.width - width - 8))
    y: above ? at.y - height - 4 : at.y + at.height + 4
    width: Math.min(460, view.width - 12)
    height: Math.min(model.count, 9) * rowHeight + 12
    radius: 16
    color: Theme.surface
    border.color: Theme.outline

    Connections { target: root.model; function onFiltered() { list.currentIndex = 0; list.positionViewAtBeginning() } }

    ListView {
        id: list
        anchors.fill: parent
        anchors.margins: 6
        clip: true
        model: root.shown ? root.model : null
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 0
        highlight: Rectangle { radius: 11; color: Theme.tint(Theme.blue, 0.18) }
        delegate: Item {
            id: row
            required property int index
            required property string html
            required property string detail
            required property string kind
            required property bool deprecated
            width: list.width
            height: root.rowHeight
            Rectangle {
                id: badge
                x: 5
                anchors.verticalCenter: parent.verticalCenter
                width: 20; height: 20; radius: 7
                color: Theme.tint(Theme.kindColor(row.kind), 0.18)
                Text {
                    anchors.centerIn: parent
                    text: row.kind !== "" ? row.kind.charAt(0).toUpperCase() : "·"
                    color: Theme.kindColor(row.kind)
                    font.family: Theme.uiFont; font.pixelSize: 11; font.weight: Font.Bold
                }
            }
            Text {
                id: label
                x: 33
                width: Math.min(implicitWidth, row.width - 45)
                anchors.verticalCenter: parent.verticalCenter
                clip: true
                textFormat: Text.StyledText
                text: row.html
                color: row.index === list.currentIndex ? Theme.fg : Theme.fgDim
                font.family: root.view.fontFamily; font.pixelSize: 13; font.strikeout: row.deprecated
            }
            Text {
                anchors { left: label.right; leftMargin: 14; right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: row.detail
                color: Theme.comment
                font.family: Theme.uiFont; font.pixelSize: 11
            }
            MouseArea { anchors.fill: parent; onClicked: Workspace.lang.acceptCompletion(row.index) }
        }
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.NoButton
        onWheel: (w) => {
            const dy = w.pixelDelta.y !== 0 ? w.pixelDelta.y * 2 : w.angleDelta.y / 120 * root.rowHeight * 3
            list.contentY = Math.max(0, Math.min(list.contentHeight - list.height, list.contentY - dy))
        }
    }
}
