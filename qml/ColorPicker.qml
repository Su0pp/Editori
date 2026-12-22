import QtQuick
import QtQuick.Controls
import Editori.Core

// Opens at a colour's square. Closing it (or Enter) writes the new colour, Esc leaves the old one.
Popup {
    id: root
    required property var view
    property var place: ({})
    property color was: "black"
    property real hue: 0
    property real sat: 0
    property real val: 0
    property real alpha: 1
    property bool dropped: false
    readonly property color picked: Qt.hsva(hue, sat, val, alpha)
    readonly property bool changed: !Qt.colorEqual(picked, was)

    function set(c) {
        // A grey has no hue of its own; the slider stays where it was.
        if (c.hsvSaturation > 0 && c.hsvValue > 0) hue = Math.max(0, c.hsvHue)
        sat = c.hsvSaturation
        val = c.hsvValue
        alpha = c.a
    }
    function show(at, color, rect) {
        place = at
        dropped = false
        hue = 0
        set(color)
        was = picked   // what it comes to after going through hue and so on
        x = Math.max(4, Math.min(view.x + rect.x - 20, view.x + view.width - width - 8))
        y = rect.y + rect.height + height + 12 > view.height && rect.y > height + 8 ? rect.y - height - 6 : rect.y + rect.height + 6
        open()
        hexField.text = hex(picked)
        hexField.focusAndSelect()
    }
    function hex(c) { const p = v => ("0" + Math.round(v * 255).toString(16)).slice(-2); return "#" + p(c.r) + p(c.g) + p(c.b) + (c.a < 0.999 ? p(c.a) : "") }
    onPickedChanged: if (opened && !hexField.input.activeFocus) hexField.text = hex(picked)
    onClosed: { if (!dropped && changed) view.setColorAt(place, picked); view.forceActiveFocus() }

    width: 268
    height: column.implicitHeight + 28
    padding: 14
    modal: true
    dim: false
    focus: true
    closePolicy: Popup.CloseOnPressOutside
    background: Rectangle { radius: 22; color: Theme.surface; border.color: Theme.outline }
    enter: Transition { NumberAnimation { property: "scale"; from: 0.92; to: 1; duration: Theme.durMed; easing.type: Easing.OutBack } NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durFast } }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Theme.durFast } }

    component Bar: Item {
        id: bar
        property real value: 0
        property alias stops: strip.gradient
        property color knob: "white"
        signal moved(real v)
        width: parent.width
        height: 18
        Rectangle { id: strip; anchors.fill: parent; anchors.margins: 2; radius: height / 2 }
        Rectangle {
            x: bar.value * (parent.width - width)
            width: 18; height: 18; radius: 9
            color: bar.knob
            border.width: 3; border.color: "white"
        }
        MouseArea {
            anchors.fill: parent
            anchors.margins: -4
            preventStealing: true
            function go(m) { bar.moved(Math.max(0, Math.min(1, (m.x - 13) / (width - 26)))) }
            onPressed: (m) => { root.contentItem.forceActiveFocus(); go(m) }
            onPositionChanged: (m) => go(m)
        }
    }

    contentItem: Item {
        focus: true
        Keys.onEscapePressed: { root.dropped = true; root.close() }
        Keys.onReturnPressed: root.close()
        Column {
            id: column
            width: parent.width
            spacing: 12
            Item {
                width: parent.width
                height: 150
                Rectangle {
                    anchors.fill: parent
                    radius: 14
                    gradient: Gradient { orientation: Gradient.Horizontal; GradientStop { position: 0; color: "white" } GradientStop { position: 1; color: Qt.hsva(root.hue, 1, 1, 1) } }
                }
                Rectangle { anchors.fill: parent; radius: 14; gradient: Gradient { GradientStop { position: 0; color: "transparent" } GradientStop { position: 1; color: "black" } } }
                Rectangle {
                    x: root.sat * parent.width - width / 2
                    y: (1 - root.val) * parent.height - height / 2
                    width: 18; height: 18; radius: 9
                    color: Qt.hsva(root.hue, root.sat, root.val, 1)
                    border.width: 3; border.color: "white"
                }
                MouseArea {
                    anchors.fill: parent
                    preventStealing: true
                    function go(m) { root.sat = Math.max(0, Math.min(1, m.x / width)); root.val = 1 - Math.max(0, Math.min(1, m.y / height)) }
                    onPressed: (m) => { root.contentItem.forceActiveFocus(); go(m) }
                    onPositionChanged: (m) => go(m)
                }
            }
            Bar {
                value: root.hue
                knob: Qt.hsva(root.hue, 1, 1, 1)
                stops: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: "#ff0000" } GradientStop { position: 1 / 6; color: "#ffff00" } GradientStop { position: 2 / 6; color: "#00ff00" }
                    GradientStop { position: 3 / 6; color: "#00ffff" } GradientStop { position: 4 / 6; color: "#0000ff" } GradientStop { position: 5 / 6; color: "#ff00ff" } GradientStop { position: 1; color: "#ff0000" }
                }
                onMoved: (v) => root.hue = Math.min(v, 0.999)
            }
            Bar {
                value: root.alpha
                knob: Theme.surface
                stops: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: Theme.surfaceHigh }
                    GradientStop { position: 1; color: Qt.hsva(root.hue, root.sat, root.val, 1) }
                }
                onMoved: (v) => root.alpha = Math.round(v * 100) / 100
            }
            Row {
                width: parent.width
                spacing: 10
                Row {   // before and after
                    spacing: 4
                    Rectangle { width: 24; height: 36; radius: 9; color: root.was; border.color: Theme.outline }
                    Rectangle { width: 24; height: 36; radius: 9; color: root.picked; border.color: Theme.outline }
                }
                PillField {
                    id: hexField
                    width: parent.width - 62
                    color: Theme.panel
                    placeholder: "#rrggbb"
                    invalid: input.activeFocus && !/^#?([0-9a-f]{3}|[0-9a-f]{6}|[0-9a-f]{8})$/i.test(text.trim())
                    input.onTextEdited: {
                        const m = /^#?([0-9a-f]{3}|[0-9a-f]{6}|[0-9a-f]{8})$/i.exec(text.trim())
                        if (!m) return
                        const h = m[1].length === 3 ? m[1].replace(/./g, "$&$&") : m[1]
                        const v = i => parseInt(h.substring(i, i + 2), 16) / 255
                        root.set(Qt.rgba(v(0), v(2), v(4), h.length === 8 ? v(6) : 1))
                    }
                    onAccepted: root.close()
                    onEscapePressed: { root.dropped = true; root.close() }
                }
            }
            Text {
                width: parent.width
                text: root.visible ? root.view.colorText(root.place, root.picked) : ""
                color: Theme.muted
                elide: Text.ElideMiddle
                font.family: root.view.fontFamily
                font.pixelSize: 12
            }
        }
    }
}
