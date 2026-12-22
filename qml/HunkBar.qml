import QtQuick
import Editori.Core

// In a diff tab: buttons on the change under the pointer (or the caret), to stage, unstage or
// discard just that change, or just the selected lines of it.
Row {
    id: root
    required property var view
    required property var file
    readonly property var info: file.diffInfo
    property int revision: 0
    property int held: -1        // stays put while the pointer is on the buttons themselves
    readonly property var picked: {
        revision; view.selectedChars; view.cursorLine
        const s = view.selectedLines()
        return s.any && info && info.hasChanges(s.from, s.to) ? s : null
    }
    readonly property int at: picked ? picked.from : hover.hovered ? held : view.hoveredLine >= 0 ? view.hoveredLine : view.activeFocus ? view.cursorLine - 1 : -1
    readonly property var hunk: { revision; return info && at >= 0 ? picked ? { first: picked.from, last: picked.to } : info.hunkAt(at) : ({}) }
    readonly property bool shown: file.diffKind !== "commit" && hunk.first !== undefined
    readonly property bool staged: file.diffKind === "staged"
    readonly property string what: picked ? " lines" : ""
    signal discardRequested(var part, bool whole)
    onAtChanged: if (!hover.hovered) held = at
    function part() { return Workspace.pickPart(file, hunk.first, hunk.last, !picked) }   // fixed now: the diff may change while a dialog asks
    function act(action) { Workspace.changePart(action, part()) }

    Connections { target: root.info; function onChanged() { root.revision++ } }
    HoverHandler { id: hover }
    visible: shown && y > -height && y < view.height
    z: 5
    spacing: 4
    anchors.right: view.right
    anchors.rightMargin: 14
    // At the change's first line, or the top edge while that is scrolled away.
    y: {
        if (!shown) return -100
        const h = view.lineHeight, top = hunk.first * h - view.contentY, bottom = (hunk.last + 1) * h - view.contentY
        return Math.min(Math.max(top, 2), bottom - h) + (h - height) / 2
    }

    MiniButton { visible: !root.staged; solid: true; icon: Icons.plus; accent: Theme.green; text: "Stage" + root.what; tooltip: root.picked ? "Stage only the selected lines" : "Stage only this change"; onClicked: root.act("stage") }
    MiniButton { visible: !root.staged; solid: true; icon: Icons.undo; accent: Theme.red; text: "Discard" + root.what; tooltip: "Go back to the staged version of these lines"; onClicked: { const p = root.part(); if (p !== undefined) root.discardRequested(p, !root.picked) } }
    MiniButton { visible: root.staged; solid: true; icon: Icons.minus; accent: Theme.yellow; text: "Unstage" + root.what; tooltip: root.picked ? "Unstage only the selected lines" : "Unstage only this change"; onClicked: root.act("unstage") }
}
