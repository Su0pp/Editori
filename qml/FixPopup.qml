import QtQuick
import Editori.Core

// Fixes and refactorings for the spot at the caret. Never takes focus: CodeView forwards its keys.
Rectangle {
    id: root
    required property var view
    required property var file
    readonly property var lang: Workspace.lang
    readonly property bool shown: lang.fixes.length > 0 && lang.fixFile === file && view.activeFocus
    readonly property int rowHeight: 30
    readonly property rect at: { view.contentY; view.contentX; view.lineHeight; return shown ? view.rectAt(lang.fixLine, lang.fixColumn) : Qt.rect(0, 0, 0, 0) }
    readonly property bool above: at.y + at.height + height + 4 > view.height && at.y > height + 4

    function key(k) {
        if (k === Qt.Key_Up) list.currentIndex = list.currentIndex > 0 ? list.currentIndex - 1 : list.count - 1
        else if (k === Qt.Key_Down) list.currentIndex = (list.currentIndex + 1) % list.count
        else if (k === Qt.Key_PageUp) list.currentIndex = Math.max(0, list.currentIndex - 8)
        else if (k === Qt.Key_PageDown) list.currentIndex = Math.min(list.count - 1, list.currentIndex + 8)
        else if (k === Qt.Key_Escape) lang.closeFixes()
        else lang.applyFix(list.currentIndex)
    }
    onShownChanged: if (shown) { list.currentIndex = 0; list.positionViewAtBeginning() }

    FontMetrics { id: metrics; font.family: Theme.uiFont; font.pixelSize: 13 }
    function widest() {
        let w = 0
        for (const f of lang.fixes) w = Math.max(w, metrics.advanceWidth(f.title) * (f.preferred ? 1.06 : 1))
        return w
    }

    visible: shown && at.y > -at.height && at.y < view.height   // not when its line is scrolled away
    z: 31
    x: Math.max(4, Math.min(at.x - 12, view.width - width - 8))
    y: above ? at.y - height - 4 : at.y + at.height + 4
    width: Math.min(shown ? widest() + 60 : 0, 620, view.width - 12)
    height: Math.min(lang.fixes.length, 9) * rowHeight + 12
    radius: 16
    color: Theme.surface
    border.color: Theme.outline

    ListView {
        id: list
        anchors { fill: parent; margins: 6 }
        clip: true
        model: root.shown ? root.lang.fixes : []
        interactive: false
        highlightMoveDuration: 0
        highlight: Rectangle { radius: 11; color: Theme.tint(Theme.blue, 0.18) }
        delegate: Item {
            id: row
            required property int index
            required property var modelData
            readonly property color accent: modelData.kind === "fix" ? Theme.yellow : modelData.kind === "refactor" ? Theme.blue : Theme.magenta
            width: list.width
            height: root.rowHeight
            SvgIcon {
                x: 9; width: 16; height: 16
                anchors.verticalCenter: parent.verticalCenter
                path: row.modelData.kind === "fix" ? Icons.bulb : row.modelData.kind === "refactor" ? Icons.rename : Icons.lines
                color: row.accent
            }
            Text {
                x: 34
                width: row.width - x - 12
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: row.modelData.title
                color: row.index === list.currentIndex ? Theme.fg : Theme.fgDim
                font.family: Theme.uiFont
                font.pixelSize: 13
                font.weight: row.modelData.preferred ? Font.DemiBold : Font.Normal
            }
            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                onPositionChanged: list.currentIndex = row.index
                onClicked: root.lang.applyFix(row.index)
            }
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
