import QtQuick

// Pill-shaped scrollbar bound to a CodeView's content position.
Item {
    id: root
    property var view
    property bool horizontal: false
    readonly property real viewSize: horizontal ? view.textAreaWidth : view.height
    readonly property real contentSize: horizontal ? view.contentWidth : view.contentHeight
    readonly property real position: horizontal ? view.contentX : view.contentY
    readonly property real trackLength: horizontal ? width : height
    readonly property real thumbLength: Math.max(36, trackLength * Math.min(1, viewSize / Math.max(1, contentSize)))
    readonly property real maxPos: Math.max(1, contentSize - viewSize)
    readonly property bool needed: contentSize > viewSize + 1
    visible: needed
    property bool active: area.containsMouse || area.pressed

    Rectangle {
        id: thumb
        readonly property real offset: (root.trackLength - root.thumbLength) * Math.min(1, root.position / root.maxPos)
        x: root.horizontal ? offset : root.width - width - 2
        y: root.horizontal ? root.height - height - 2 : offset
        width: root.horizontal ? root.thumbLength : (root.active ? 10 : 6)
        height: root.horizontal ? (root.active ? 10 : 6) : root.thumbLength
        radius: Math.min(width, height) / 2
        color: area.pressed ? Theme.comment : root.active ? Theme.outline : Theme.tint(Theme.outline, 0.7)
        Behavior on width { enabled: !root.horizontal; NumberAnimation { duration: Theme.durFast; easing.type: Easing.OutBack } }
        Behavior on height { enabled: root.horizontal; NumberAnimation { duration: Theme.durFast; easing.type: Easing.OutBack } }
        Behavior on color { ColorAnimation { duration: Theme.durFast } }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        property real grabOffset: -1
        function posFor(m) {
            const along = root.horizontal ? m.x : m.y
            return (along - grabOffset) / Math.max(1, root.trackLength - root.thumbLength) * root.maxPos
        }
        onPressed: (m) => {
            const along = root.horizontal ? m.x : m.y
            const inThumb = along >= thumb.offset && along <= thumb.offset + root.thumbLength
            grabOffset = inThumb ? along - thumb.offset : root.thumbLength / 2
            if (!inThumb) apply(posFor(m))
        }
        onPositionChanged: (m) => { if (pressed) apply(posFor(m)) }
        function apply(v) { if (root.horizontal) root.view.contentX = v; else root.view.contentY = v }
    }
}
