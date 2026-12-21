import QtQuick
import Editori.Core

// A picture tab: wheel zooms at the pointer, drag pans, double-click switches between fit and 100%.
Item {
    id: root
    required property var file
    property bool fit: true
    property real zoom: 1
    readonly property bool animated: file.suffix === "gif"
    readonly property var pic: animated ? movie : still
    readonly property real fitZoom: pic.implicitWidth > 0 ? Math.min(1, (width - 48) / pic.implicitWidth, (height - 110) / pic.implicitHeight) : 1
    readonly property real shown: fit ? fitZoom : zoom
    // Each change on disk needs a new address, or the old picture comes from the cache.
    readonly property string address: "file://" + file.path.split("/").map(encodeURIComponent).join("/") + "#" + file.imageRevision

    function zoomTo(z, px, py) {
        const old = shown
        z = Math.max(0.05, Math.min(40, z))
        const cx = (px - canvas.x) / old, cy = (py - canvas.y) / old
        fit = false
        zoom = z
        canvas.x = px - cx * z
        canvas.y = py - cy * z
    }
    function centre() {
        canvas.x = Math.round((width - pic.implicitWidth * shown) / 2)
        canvas.y = Math.round((height - 40 - pic.implicitHeight * shown) / 2)
    }
    function reset() { fit = true; centre() }
    onWidthChanged: if (fit) Qt.callLater(centre)
    onHeightChanged: if (fit) Qt.callLater(centre)
    onFitZoomChanged: if (fit) Qt.callLater(centre)
    Connections { target: root.pic; function onStatusChanged() { if (root.fit) Qt.callLater(root.centre) } }
    clip: true
    Keys.onPressed: (e) => {
        if (e.key === Qt.Key_Plus || e.key === Qt.Key_Equal) zoomTo(shown * 1.25, width / 2, height / 2)
        else if (e.key === Qt.Key_Minus) zoomTo(shown / 1.25, width / 2, height / 2)
        else if (e.key === Qt.Key_0) reset()
        else return
        e.accepted = true
    }

    Item {
        id: canvas
        width: root.pic.implicitWidth * root.shown
        height: root.pic.implicitHeight * root.shown
        visible: root.pic.status === Image.Ready
        Image { anchors.fill: parent; source: "qrc:/data/checker.png"; fillMode: Image.Tile }
        Image {
            id: still
            anchors.fill: parent
            visible: !root.animated
            source: root.animated ? "" : root.address
            asynchronous: true
            cache: false
            mipmap: true
            smooth: root.shown < 3   // crisp pixels when zoomed in
        }
        AnimatedImage { id: movie; anchors.fill: parent; visible: root.animated; source: root.animated ? root.address : ""; cache: false; smooth: root.shown < 3 }
    }
    Text {
        visible: root.pic.status === Image.Error || root.pic.status === Image.Loading
        anchors.centerIn: parent
        text: root.pic.status === Image.Loading ? "Loading…" : "This picture can't be shown. It may be damaged or too large."
        color: Theme.muted
        font.family: Theme.uiFont
        font.pixelSize: 14
    }
    MouseArea {
        anchors.fill: parent
        drag.target: canvas
        drag.threshold: 3
        onPressed: root.forceActiveFocus()
        cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        onPositionChanged: if (drag.active && root.fit) { root.zoom = root.shown; root.fit = false }
        onWheel: (w) => {
            const d = w.pixelDelta.y !== 0 ? w.pixelDelta.y / 200 : w.angleDelta.y / 120 * 0.2
            root.zoomTo(root.shown * Math.exp(d), w.x, w.y)
        }
        onDoubleClicked: (m) => { if (root.fit && root.fitZoom < 1) root.zoomTo(1, m.x, m.y); else root.reset() }
    }
    Rectangle {
        anchors { bottom: parent.bottom; bottomMargin: 8; horizontalCenter: parent.horizontalCenter }
        width: tools.implicitWidth + 24
        height: 40
        radius: 20
        color: Theme.surface
        border.color: Theme.surfaceHigh
        Row {
            id: tools
            anchors.centerIn: parent
            spacing: 4
            IconButton { size: 30; icon: Icons.minus; tooltip: "Zoom out"; onClicked: root.zoomTo(root.shown / 1.25, root.width / 2, root.height / 2) }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: 50
                horizontalAlignment: Text.AlignHCenter
                text: Math.round(root.shown * 100) + "%"
                color: Theme.fg
                font.family: Theme.uiFont; font.pixelSize: 13; font.weight: Font.Medium
            }
            IconButton { size: 30; icon: Icons.plus; tooltip: "Zoom in"; onClicked: root.zoomTo(root.shown * 1.25, root.width / 2, root.height / 2) }
            IconButton { size: 30; icon: Icons.split; tooltip: "Fit"; onClicked: root.reset() }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                leftPadding: 8; rightPadding: 6
                text: root.pic.implicitWidth > 0 ? root.pic.implicitWidth + " × " + root.pic.implicitHeight : ""
                color: Theme.muted
                font.family: Theme.uiFont; font.pixelSize: 12
            }
        }
    }
}
