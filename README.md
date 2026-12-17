# Editori

A code editor for Linux in Tokyo Night with Material 3 Expressive shapes.
Sibling of Kansio, Kuva, Mittari, Muistio and Terminaali.

## Build (Arch)

```sh
sudo pacman -S --needed base-devel cmake ninja qt6-base qt6-declarative qt6-svg syntax-highlighting
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DEDITORI_TESTS=OFF
cmake --build build
./build/editori ~/path/to/project      # a folder, or a file
```

Install system-wide (adds `editori` to PATH and a desktop entry):

```sh
sudo cmake --install build
```

## Shortcuts

### Files, tabs and groups

| Action | Keys |
|---|---|
| Go to file (fuzzy) | Ctrl+P |
| Command palette | Ctrl+Shift+P, F1 |
| Go to line | Ctrl+G (or `:12:4` in Ctrl+P) |
| New file | Ctrl+N |
| Open folder | Ctrl+O |
| Save / Save as / Save all | Ctrl+S / Ctrl+Shift+S / Ctrl+Alt+S |
| Close tab | Ctrl+W, middle-click |
| Next / previous tab | Ctrl+Tab / Ctrl+Shift+Tab, Ctrl+PgDn / Ctrl+PgUp |
| Split editor right (max 3) | Ctrl+\\ |
| Focus group 1/2/3 | Ctrl+1 / Ctrl+2 / Ctrl+3 |
| Move tab to next / previous group | Ctrl+Alt+→ / Ctrl+Alt+← |
| Toggle sidebar | Ctrl+B |
| Quit | Ctrl+Q |

Single-clicking a file in the sidebar opens a *preview* tab (italic) that the next single-click replaces.
Double-click it, double-click the tab, or edit the file to keep it. Drag tabs to reorder them.
Click the language chip in the status bar to change the language mode.

### Editing

| Action | Keys |
|---|---|
| Select next match (add cursor) | Ctrl+D |
| Add cursor | Alt+Click, Ctrl+Shift+↑/↓ |
| Undo / redo | Ctrl+Z / Ctrl+Shift+Z or Ctrl+Y |
| Comment line(s) | Ctrl+/ |
| Move line(s) | Alt+↑/↓ |
| Duplicate line(s) | Shift+Alt+↑/↓ |
| Delete line(s) | Ctrl+Shift+K |
| Select line | Ctrl+L |
| Indent / outdent | Tab / Shift+Tab, Ctrl+] / Ctrl+[ |
| Insert line below / above | Ctrl+Enter / Ctrl+Shift+Enter |
| Zoom | Ctrl+= / Ctrl+- / Ctrl+0, Ctrl+wheel |
| Collapse extra cursors | Esc |

Copy/cut with nothing selected takes the whole line, and pasting it goes above the current line (like VS Code).
Middle-click pastes the primary selection.

## Tests

```sh
cmake -B build -G Ninja && cmake --build build && (cd build && ctest)
```
