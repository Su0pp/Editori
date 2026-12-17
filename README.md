<div align="center">

# Editori

**A fast, native code editor for Linux, in Tokyo Night with Material 3 Expressive shapes.**

Familiar VS Code-style workflow: tabs, split editors, multiple cursors, a fuzzy file finder and a command palette.
It's built in C++ and Qt Quick, so it starts instantly and stays light.

[Features](#features) · [Install](#building-from-source) · [Shortcuts](#keyboard-shortcuts) · [Roadmap](#roadmap) · [License](#license)

</div>

> **Status:** early development. Editori is usable for everyday editing, but language-server support, git
> integration and an integrated terminal are still on the way (see the [roadmap](#roadmap)).

<!-- Screenshots will be added here once the remaining stages are done. -->

## Features

**Editing**
- Custom editor engine that draws only the visible lines and stays smooth on 100,000-line files and
  minified one-liners.
- Syntax highlighting for 300+ languages via KDE's [KSyntaxHighlighting](https://invent.kde.org/frameworks/syntax-highlighting),
  re-highlighted incrementally as you type, with a hand-tuned Tokyo Night colour scheme.
- Multiple cursors: add the next match (Ctrl+D), Alt+click, or add carets above and below.
- Auto-indent, auto-closing brackets and quotes, smart backspace to tab stops, indent guides.
- Line operations: move, duplicate, delete, toggle comment.
- Grouped undo/redo, VS Code-style whole-line copy/cut/paste, and middle-click primary-selection paste.
- Preserves your files exactly: Windows (CRLF) line endings and UTF-8 BOMs survive a save, and binary or
  non-UTF-8 files are never opened as garbage.
- Notices outside changes to open files and reloads them when it's safe to.

**Workspace**
- Open a folder as a project, with a file tree sidebar.
- Tabs, including VS Code-style *preview* tabs (single-click to peek, edit or double-click to keep), drag to reorder.
- Up to three side-by-side editor groups. The same file can be open in two groups, and each keeps its own cursor.
- **Go to file** (Ctrl+P): fuzzy search across the whole project that respects `.gitignore`, highlights the
  matched letters, and lists recently opened files first.
- **Command palette** (Ctrl+Shift+P) with every command and its shortcut.
- Go to line and column, language mode picker, untitled files and Save As.
- Safe by default: you're always asked before unsaved work is closed or lost.

**Search**
- Find and replace in the current file (Ctrl+F / Ctrl+H), with match case, whole word and regex. All matches are
  highlighted and counted, and Alt+Enter turns every match into a cursor.
- Project-wide search (Ctrl+Shift+F) runs in the background and respects `.gitignore`. It supports include and
  exclude globs, finds matches in unsaved edits too, groups results by file with highlighted previews, and opens a
  result with one click.
- Replace across the whole project. Regex replacements support `$1`-style captures. Open files keep the change
  unsaved (and undoable); other files are saved with their line endings and encoding intact.

**Look and feel**
- Tokyo Night colours throughout, with Material 3 Expressive rounded panels, pill tabs and chips, and springy motion.
- Fast scrolling with smooth wheel animation.

## Dependencies

| Dependency | Version | Purpose |
|---|---|---|
| C++ compiler | GCC 10+ or Clang 12+ | C++17 |
| CMake | 3.21+ | build system |
| Qt | 6.5+ | Core, Gui, Quick, Quick Controls 2, Svg |
| KSyntaxHighlighting (KF6) | 6.0+ | syntax highlighting |
| Git | any | optional: faster, `.gitignore`-aware Go to File |

A monospace font such as **JetBrains Mono** (preferred) or Fira Code is recommended. Editori falls back to
your system monospace font. The UI uses **Inter** if it's installed.

### Arch Linux

```sh
sudo pacman -S --needed base-devel cmake ninja qt6-base qt6-declarative qt6-svg syntax-highlighting
```

### Fedora

```sh
sudo dnf install gcc-c++ cmake ninja-build qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtsvg-devel \
    kf6-syntax-highlighting-devel
```

### Debian / Ubuntu

Debian 13 (trixie) / Ubuntu 25.04 or newer:

```sh
sudo apt install build-essential cmake ninja-build qt6-base-dev qt6-declarative-dev qt6-svg-dev \
    libkf6syntaxhighlighting-dev qml6-module-qtquick-controls qml6-module-qtquick-layouts \
    qml6-module-qtquick-dialogs qml6-module-qtquick-window qml6-module-qtqml-workerscript \
    qml6-module-qtquick-templates
```

## Building from source

```sh
git clone https://github.com/Su0pp/editori.git
cd editori
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DEDITORI_TESTS=OFF
cmake --build build
```

Run it straight from the build folder:

```sh
./build/editori                 # reopens the last folder
./build/editori ~/projects/foo  # open a folder
./build/editori src/main.cpp    # open a file (its folder becomes the project)
```

### Installing

```sh
sudo cmake --install build      # installs to /usr/local by default
```

This installs the `editori` binary and a desktop entry, so Editori shows up in your app launcher.
Use `-DCMAKE_INSTALL_PREFIX=/usr` at configure time to install under `/usr` instead.

### Build options

| Option | Default | Description |
|---|---|---|
| `EDITORI_TESTS` | `ON` | Build the Qt Test unit tests |
| `CMAKE_BUILD_TYPE` | none | Use `Release` for daily use, `Debug` for development |

## Keyboard shortcuts

### Files, tabs and groups

| Action | Shortcut |
|---|---|
| Go to file | Ctrl+P |
| Command palette | Ctrl+Shift+P, F1 |
| Go to line | Ctrl+G (or type `:12:4` in Ctrl+P) |
| New file | Ctrl+N |
| Open folder | Ctrl+O |
| Save / Save as / Save all | Ctrl+S / Ctrl+Shift+S / Ctrl+Alt+S |
| Close tab | Ctrl+W, middle-click |
| Next / previous tab | Ctrl+Tab / Ctrl+Shift+Tab, Ctrl+PgDn / Ctrl+PgUp |
| Split editor right | Ctrl+\\ |
| Focus editor group 1 / 2 / 3 | Ctrl+1 / Ctrl+2 / Ctrl+3 |
| Move tab to next / previous group | Ctrl+Alt+→ / Ctrl+Alt+← |
| Toggle sidebar | Ctrl+B |
| Show files / search in sidebar | Ctrl+Shift+E / Ctrl+Shift+F |
| Quit | Ctrl+Q |

### Search

| Action | Shortcut |
|---|---|
| Find / replace in file | Ctrl+F / Ctrl+H |
| Next / previous match | Enter / Shift+Enter in the find bar, F3 / Shift+F3 |
| Select all matches as cursors | Alt+Enter in the find bar |
| Replace / replace all | Enter / Ctrl+Alt+Enter in the replace field |
| Find in files | Ctrl+Shift+F |
| Close the find bar | Esc |

### Editing

| Action | Shortcut |
|---|---|
| Add next match to selection | Ctrl+D |
| Add cursor | Alt+Click, Ctrl+Shift+↑ / ↓ |
| Collapse to one cursor | Esc |
| Undo / redo | Ctrl+Z / Ctrl+Shift+Z, Ctrl+Y |
| Toggle line comment | Ctrl+/ |
| Move line up / down | Alt+↑ / ↓ |
| Duplicate line | Shift+Alt+↑ / ↓ |
| Delete line | Ctrl+Shift+K |
| Select line | Ctrl+L |
| Indent / outdent | Tab / Shift+Tab, Ctrl+] / Ctrl+[ |
| Insert line below / above | Ctrl+Enter / Ctrl+Shift+Enter |
| Delete word left / right | Ctrl+Backspace / Ctrl+Delete |
| Zoom in / out / reset | Ctrl+= / Ctrl+- / Ctrl+0, Ctrl+scroll |

Copy or cut with nothing selected takes the whole line, and pasting it inserts above the current line.

## Roadmap

- [x] **Core editor:** text engine, highlighting, multiple cursors, file tree
- [x] **Tabs and layout:** tabs, preview tabs, split editors, Go to File, command palette
- [x] **Search:** find and replace in a file, project-wide search and replace with regex
- [ ] **Integrated terminal:** bottom panel with tabs
- [ ] **Git:** change markers in the gutter, source control panel, diff view
- [ ] **Language servers (LSP):** completion, diagnostics, go to definition, hover, rename, format
- [ ] **Polish:** settings page, wallpaper-based accent colours, minimap, bracket matching, session restore

Not planned: VS Code extension compatibility and a debugger.

## Development

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
cd build && ctest --output-on-failure
```

The tests cover the text engine, editing commands, incremental highlighting, tabs and groups, the fuzzy
matcher, find/replace, project search and file I/O. `tests/manual/make_samples.sh` generates stress files: a 200k-character line, a
100k-line file, a CRLF file and a binary file.

### Project layout

```
src/core/   text buffer, document (cursors, editing, undo), highlighter, colour scheme, find/replace
src/app/    workspace, open files, editor groups, file tree, file index, fuzzy matcher, project search
src/ui/     the CodeView editor surface and the SVG icon item
qml/        the user interface (Qt Quick)
tests/      Qt Test unit tests
data/       desktop entry
```

## Contributing

Bug reports and pull requests are welcome. Please open an issue first for larger changes, and make sure
`ctest` passes before submitting.

## License

Editori is free software, licensed under the [GNU General Public License v3.0](LICENSE).

Editori uses [Qt](https://www.qt.io/) (LGPLv3) and [KSyntaxHighlighting](https://invent.kde.org/frameworks/syntax-highlighting) (MIT).
