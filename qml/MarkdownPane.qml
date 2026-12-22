import QtQuick
import Editori.Core

// The preview of a Markdown file. Beside its text the two scroll together.
Item {
    id: pane
    required property var file
    required property var code
    property bool beside: true
    readonly property alias reader: page
    signal focused()
    signal dragged(real dx)
    signal linkRequested(string kind, string target, int line)
    property bool leading: false      // the preview is what's being scrolled

    function follow() { if (!leading) page.showLine(code.contentY / code.lineHeight) }
    Component.onCompleted: Qt.callLater(follow)
    onBesideChanged: if (beside) code.contentY = page.topLine() * code.lineHeight
    Connections {
        target: pane.code
        enabled: pane.beside
        function onContentYChanged() { pane.follow() }
    }

    MarkdownView {
        id: page
        anchors.fill: parent
        anchors.leftMargin: pane.beside ? 8 : 0
        active: true
        document: pane.file.document
        folder: pane.file.isUntitled ? Workspace.rootPath : pane.file.path.substring(0, pane.file.path.lastIndexOf("/"))
        root: Workspace.rootPath
        fontSize: Math.round(Prefs.fontSize * 1.36)
        fontFamily: Theme.uiFont
        codeFamily: pane.code.fontFamily
        scrollSpeed: Prefs.scrollSpeed
        colors: ({ text: Theme.fgDim, dim: Theme.muted, heading: Theme.fg, link: Theme.blue, code: Theme.surface, line: Theme.outline, selection: Theme.selection, accent: Theme.tint(Theme.magenta, 0.55) })
        onScrolledByHand: (line) => {
            if (!pane.beside) return
            pane.leading = true
            pane.code.contentY = line * pane.code.lineHeight
            pane.leading = false
        }
        onLinkActivated: (link) => {
            const to = resolve(link)
            if (to.kind !== "heading") pane.linkRequested(to.kind, to.target, to.line)
            else if (!showHeading(to.target)) pane.linkRequested("missing", link, 0)
        }
        onActiveFocusChanged: if (activeFocus) pane.focused()
    }
    Item {
        x: page.x + page.hoverPoint.x; y: page.y + page.hoverPoint.y + 6
        width: 1; height: 10
        Tip { text: page.hoveredLink; shown: page.hoveredLink !== ""; delay: 700 }
    }
    ScrollPill { view: page; anchors { top: parent.top; bottom: parent.bottom; right: parent.right; bottomMargin: 14 } width: 14 }

    Rectangle {
        visible: pane.beside
        width: handle.containsMouse || handle.pressed ? 3 : 1
        height: parent.height - 12
        radius: 1.5
        color: handle.containsMouse || handle.pressed ? Theme.blue : Theme.surfaceHigh
    }
    MouseArea {
        id: handle
        visible: pane.beside
        x: -5; width: 11; height: parent.height
        hoverEnabled: true
        cursorShape: Qt.SplitHCursor
        property real startX
        onPressed: (m) => startX = m.x
        onPositionChanged: (m) => { if (pressed) pane.dragged(m.x - startX) }
    }
}
