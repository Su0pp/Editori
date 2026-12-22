import QtQuick
import Editori.Core

// Problems and documentation for the word under the mouse. You can move onto it to scroll or follow links.
Rectangle {
    id: root
    required property var view
    required property var file
    property var problems: []
    property string markdown: ""
    property rect at
    property int line: -1
    property int col: -1
    signal fixRequested(int line, int col)

    function begin(l, c, r) {
        closing.stop()
        line = l; col = c; at = r
        markdown = ""
        flick.contentY = 0
        problems = view.problemsAt(l, c)
        Workspace.lang.hover(file, l, c)
    }
    function close() { line = -1; problems = []; markdown = "" }

    visible: line >= 0 && (problems.length > 0 || markdown !== "")
    z: 28
    width: Math.min(Math.max(probs.implicitWidth, doc.implicitWidth) + 30, 600, view.width - 24)
    height: Math.min(body.implicitHeight + 22, 320)
    x: Math.max(4, Math.min(at.x - 6, view.width - width - 8))
    y: at.y > height + 2 ? at.y - height - 2 : at.y + at.height + 2
    radius: 16
    color: Theme.surface
    border.color: Theme.outline

    Connections {
        target: Workspace.lang
        function onHoverReady(file, line, col, markdown) {
            if (file !== root.file || line !== root.line || col !== root.col) return
            // Nothing in a tooltip should load from the network: show images as plain links.
            root.markdown = markdown.replace(/!\[/g, "[").replace(/<\s*img/gi, "&lt;img")
        }
    }
    Connections {
        target: root.view
        function onHoverEnded() { closing.restart() }
        function onCursorInfoChanged() { root.close() }
        function onContentYChanged() { root.close() }
    }
    Timer { id: closing; interval: 220; onTriggered: if (!over.hovered) root.close() }
    HoverHandler { id: over; onHoveredChanged: if (!hovered) closing.restart(); else closing.stop() }

    Flickable {
        id: flick
        anchors { fill: parent; margins: 11; leftMargin: 15; rightMargin: 15 }
        clip: true
        contentHeight: body.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        interactive: false
        Column {
            id: body
            width: flick.width
            spacing: 8
            Column {
                id: probs
                visible: root.problems.length > 0
                width: parent.width
                spacing: 5
                Repeater {
                    model: root.problems
                    delegate: Text {
                        required property var modelData
                        width: Math.min(implicitWidth, root.view.width - 54, 570)
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: modelData.message + (modelData.source !== "" ? "  (" + modelData.source + ")" : "")
                        color: Theme.severityColor(modelData.severity)
                        font.family: Theme.uiFont
                        font.pixelSize: 13
                    }
                }
                Text {
                    visible: { Workspace.lang.revision; return root.problems.length > 0 && Workspace.lang.canFix(root.file) }
                    text: "Quick fix…  Ctrl+."
                    color: Theme.blue
                    font.family: Theme.uiFont
                    font.pixelSize: 12
                    font.underline: fixMouse.containsMouse
                    MouseArea { id: fixMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.fixRequested(root.line, root.col) }
                }
            }
            Rectangle { visible: root.problems.length > 0 && root.markdown !== ""; width: parent.width; height: 1; color: Theme.outline }
            Text {
                id: doc
                visible: root.markdown !== ""
                width: Math.min(implicitWidth, parent.width)
                wrapMode: Text.Wrap
                textFormat: Text.MarkdownText
                text: root.markdown
                color: Theme.fgDim
                linkColor: Theme.blue
                font.family: Theme.uiFont
                font.pixelSize: 13
                onLinkActivated: (l) => { if (/^https?:/.test(l)) Qt.openUrlExternally(l) }
            }
        }
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.NoButton
        onWheel: (w) => {
            const dy = w.pixelDelta.y !== 0 ? w.pixelDelta.y * 2 : w.angleDelta.y / 120 * 80
            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - dy))
        }
    }
}
