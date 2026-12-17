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

## Shortcuts (stage 1)

| Action | Keys |
|---|---|
| Open folder | Ctrl+O |
| Save | Ctrl+S |
| Toggle sidebar | Ctrl+B |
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
