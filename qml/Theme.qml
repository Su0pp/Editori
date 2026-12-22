pragma Singleton
import QtQuick

QtObject {
    // Tokyo Night, or turned towards the wallpaper: Main binds this to ColorScheme's colours.
    property var pal: ({})
    readonly property color guide: pal.surfaceHigh ?? "#24283b"
    readonly property color window: pal.bgDark ?? "#16161e"
    readonly property color panel: pal.bg ?? "#1a1b26"
    readonly property color surface: pal.surface ?? "#1f2335"
    readonly property color surfaceHigh: pal.surfaceHighest ?? "#292e42"
    readonly property color outline: pal.outline ?? "#3b4261"
    readonly property color fg: pal.text ?? "#c0caf5"
    readonly property color fgDim: pal.textDim ?? "#a9b1d6"
    readonly property color muted: pal.textMuted ?? "#737aa2"
    readonly property color comment: pal.textFaint ?? "#565f89"
    readonly property color blue: pal.blue ?? "#7aa2f7"
    readonly property color cyan: pal.cyan ?? "#7dcfff"
    readonly property color magenta: pal.purple ?? "#bb9af7"
    readonly property color purple: pal.violet ?? "#9d7cd8"
    readonly property color green: pal.green ?? "#9ece6a"
    readonly property color orange: pal.orange ?? "#ff9e64"
    readonly property color yellow: pal.yellow ?? "#e0af68"
    readonly property color red: pal.red ?? "#f7768e"
    readonly property color teal: pal.teal ?? "#73daca"
    readonly property color onAccent: pal.primaryText ?? "#16161e"
    readonly property color selection: pal.selection ?? "#2e3c64"

    // Material 3 Expressive shape scale
    readonly property int radiusPanel: 28
    readonly property int radiusCard: 16
    readonly property int radiusSmall: 10
    readonly property int gap: 10

    readonly property string uiFont: "Inter"

    function tint(c, a) { return Qt.rgba(c.r, c.g, c.b, a) }

    function fileColor(suffix, name) {
        switch (suffix) {
        case "c": case "cc": case "cpp": case "cxx": case "h": case "hh": case "hpp": case "hxx": case "lua": case "go": return blue
        case "qml": case "sh": case "bash": case "zsh": case "fish": case "vue": return green
        case "js": case "mjs": case "cjs": case "ts": case "tsx": case "jsx": case "py": return yellow
        case "rs": case "html": case "htm": case "json": case "toml": case "yaml": case "yml": case "xml": return orange
        case "java": case "kt": case "rb": case "svelte": return red
        case "md": case "markdown": case "txt": case "rst": return cyan
        case "css": case "scss": case "sass": case "less": case "nix": return magenta
        case "cmake": case "mk": case "conf": case "ini": case "desktop": case "service": return teal
        }
        if (name === "CMakeLists.txt" || name === "Makefile" || name === "meson.build") return teal
        if (name.startsWith(".")) return comment
        return muted
    }

    function gitColor(status) {
        switch (status) {
        case "M": case "R": return yellow
        case "A": case "U": return green
        case "D": case "C": return red
        }
        return muted
    }

    function severityColor(s) { return s === 1 ? red : s === 2 ? yellow : s === 3 ? blue : muted }

    // Completion kinds: a letter and a colour.
    function kindColor(kind) {
        switch (kind) {
        case "method": case "function": case "constructor": return blue
        case "class": case "struct": case "interface": case "enum": case "type": return yellow
        case "keyword": case "operator": return magenta
        case "field": case "property": return teal
        case "variable": case "value": return cyan
        case "constant": return orange
        case "snippet": return red
        case "module": case "file": case "folder": return green
        }
        return muted
    }

    function gitStatusName(status) {
        return { "M": "Modified", "R": "Renamed", "A": "Added", "U": "Untracked (new file)", "D": "Deleted", "C": "Merge conflict" }[status] || ""
    }

    // Springy M3 Expressive motion
    readonly property int durFast: 160
    readonly property int durMed: 280
}
