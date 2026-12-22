import QtQuick
import Editori.Core

// Beside a conflict's first marker: which side to keep.
Row {
    id: root
    required property int index
    required property var view
    required property var conflicts
    readonly property var item: { conflicts.revision; return conflicts.at(index) }
    readonly property rect at: { view.contentY; view.contentX; view.lineHeight; conflicts.revision; return item.line !== undefined ? view.rectAt(item.line, 100000) : Qt.rect(0, -100, 0, 0) }
    function brief(s, fallback) { return s === "" ? fallback : s.length > 22 ? s.substring(0, 21) + "…" : s }
    visible: at.y > -at.height && at.y < view.height
    z: 4
    spacing: 5
    x: Math.max(view.width - view.textAreaWidth, Math.min(at.x + 14, view.width - width - 10))
    y: at.y + (at.height - height) / 2
    readonly property bool unclear: item.unclear === true
    MiniButton { visible: root.unclear; solid: true; accent: Theme.yellow; text: "Resolve by hand"; tooltip: "There's more than one ======= line in here, so which part is whose can't be told" }
    MiniButton { visible: !root.unclear; solid: true; accent: Theme.green; text: "Keep " + root.brief(root.item.ours || "", "first"); tooltip: "Keep the first part: " + (root.item.ours || "yours"); onClicked: root.conflicts.resolve(root.index, "ours") }
    MiniButton { visible: !root.unclear; solid: true; accent: Theme.blue; text: "Keep " + root.brief(root.item.theirs || "", "second"); tooltip: "Keep the second part: " + (root.item.theirs || "theirs"); onClicked: root.conflicts.resolve(root.index, "theirs") }
    MiniButton { visible: !root.unclear; solid: true; accent: Theme.magenta; text: "Keep both"; tooltip: "Keep both parts, one after the other"; onClicked: root.conflicts.resolve(root.index, "both") }
}
