<div align="center">

<img src="data/editori.svg" width="128" alt="Editori icon">

# Editori

**A native code editor for Linux, in Tokyo Night with Material 3 Expressive shapes.**

Familiar VS Code-style workflow: tabs, split editors, multiple cursors, a fuzzy file finder and a command palette.
Built in C++ and Qt Quick.

[![Build](https://github.com/Su0pp/editori/actions/workflows/build.yml/badge.svg)](https://github.com/Su0pp/editori/actions/workflows/build.yml)

[Features](#features) · [Install](#building-from-source) · [Shortcuts](#keyboard-shortcuts) · [License](#license)

</div>

![Editori with the file tree, a QML file, the minimap and the terminal](docs/screenshots/editor.png)

| | |
|---|---|
| ![Source control view with a file's changes](docs/screenshots/git.png) | ![A README beside its Markdown preview](docs/screenshots/markdown-preview.png) |
| Source control | Markdown preview |
| ![Problems panel listing a file's warnings](docs/screenshots/problems.png) | ![The same window with colours taken from the wallpaper](docs/screenshots/wallpaper-colours.png) |
| Problems panel | Colours from the wallpaper |

## Features

**Editing**
- Custom editor engine that draws only the visible lines and stays smooth on 100,000-line files and
  minified one-liners.
- Syntax highlighting for 300+ languages via KDE's [KSyntaxHighlighting](https://invent.kde.org/frameworks/syntax-highlighting),
  re-highlighted incrementally as you type, with a hand-tuned Tokyo Night colour scheme.
- Multiple cursors: add the next match (Ctrl+D), Alt+click, or add carets above and below.
- Auto-indent, auto-closing brackets and quotes, smart backspace to tab stops, indent guides, matching bracket highlight.
- Follows each file's own indentation (2, 4 or 8 spaces, or tabs); click it in the status bar to change it.
- Minimap with git changes, problems and search matches marked on it. Click or drag to scroll.
- Line operations: move, duplicate, delete, toggle comment.
- Grouped undo/redo, VS Code-style whole-line copy/cut/paste, and middle-click primary-selection paste.
- Preserves your files exactly: Windows (CRLF) line endings and UTF-8 BOMs survive a save, and binary or
  non-UTF-8 files are never opened as garbage.
- Notices outside changes to open files and reloads them when it's safe to.

**Workspace**
- Open a folder as a project, with a file tree sidebar: create, rename, move by dragging, and delete to the Trash.
  Open tabs follow a renamed file, unsaved edits included.
- With nothing open, a start page offers a new file, opening a file or folder, cloning a git repository, and the six
  folders you opened last.
- Shows pictures in a tab, with zoom and pan.
- Uses your desktop's own [file picker](#file-picker).
- Tabs, including VS Code-style *preview* tabs (single-click to peek, edit or double-click to keep), drag to reorder.
- Up to three side-by-side editor groups. The same file can be open in two groups, and each keeps its own cursor.
- **Go to file** (Ctrl+P): fuzzy search across the whole project that respects `.gitignore`, highlights the
  matched letters, and lists recently opened files first.
- **Command palette** (Ctrl+Shift+P) with every command and its shortcut.
- Go to line and column, language mode picker, untitled files and Save As.
- Reopens each folder the way you left it: tabs, splits, cursor and scroll positions.
- Unsaved changes, new files included, are kept when you close Editori or switch folders and are back in their tabs next
  time. They are also kept every few seconds in case of a crash. This can be turned off.
- Safe by default: you're always asked before unsaved work is closed or lost.

**Search**
- Find and replace in the current file (Ctrl+F / Ctrl+H), with match case, whole word and regex. All matches are
  highlighted and counted, and Alt+Enter turns every match into a cursor.
- Project-wide search (Ctrl+Shift+F) runs in the background and respects `.gitignore`. It supports include and
  exclude globs, finds matches in unsaved edits too, groups results by file with highlighted previews, and opens a
  result with one click.
- Replace across the whole project. Regex replacements support `$1`-style captures. Open files keep the change
  unsaved (and undoable); other files are saved with their line endings and encoding intact.

**Integrated terminal**
- Bottom panel with tabs that runs your shell in the project folder (Ctrl+` or Ctrl+Ö).
- Powered by [libvterm](https://www.leonerd.org.uk/code/libvterm/): 256-colour and truecolor, wide characters and emoji,
  full-screen apps like vim, htop and less, mouse reporting, bracketed paste.
- Split a tab into up to four panes side by side (Ctrl+Shift+5) and drag the line between them. Alt+Left/Right moves
  between panes.
- Web addresses and file names in the output are links: Ctrl+click opens `src/main.cpp:12:5` at that line. Compiler,
  Python, Node, Rust and grep output is understood, also when a line wraps or the path is relative to another folder.
- 10,000 lines of scrollback, mouse selection, copy and paste.
- Shell keys such as Ctrl+R, Ctrl+W and Ctrl+F go to the shell. Only a few editor shortcuts (Ctrl+P, Ctrl+`, ...)
  stay with Editori.

**Markdown preview**
- Ctrl+Shift+V shows a Markdown file the way it reads, beside its text or instead of it. It follows what you type, and the
  two sides scroll together.
- GitHub's Markdown: tables, task lists, highlighted code, local pictures and the HTML that READMEs use. Links open in
  Editori, or in the browser for web addresses.
- Very long files, which take over half a second to lay out, are brought up to date when you save.
- Nothing is downloaded: pictures and badges from the web show as a label.

**Colour swatches**
- A small square before each colour in the code: hex, `rgb()`, `hsl()`, `Qt.rgba()`, `QColor()`, Hyprland's
  `rgba(7aa2f7ee)`, and names in CSS and QML. Click it for a colour picker, which writes the colour back in the same form.

**Snippets**
- Snippets show up in the completion list as you type. Tab and Shift+Tab go through the places to fill in, and a name used
  several times is written everywhere at once.
- A small set comes with Editori for Python, C, C++, QML, JavaScript, TypeScript, Rust, Go, shell, HTML and CMake.
- Add your own from the command palette: "Snippets: Save Selection as Snippet…" or "Snippets: Edit Snippets for This
  Language". They are kept in `~/.config/Editori/snippets` in VS Code's format, so its snippet files work there too, and a
  project can have its own in `.editori/snippets` or `.vscode/*.code-snippets`. Transforms (`${1/…/…/}`) are ignored.

**Tasks**
- Run a project's commands from one list (Ctrl+Shift+B), and the last one again with F5. Each task gets its own terminal
  tab that shows whether it's running, done or failed, and can be stopped or run again from there.
- Tasks are found in `package.json` (npm, pnpm, yarn, bun), CMake, Make, just, Cargo, Go, Meson and pytest projects, also in
  repositories in subfolders. The open Python, shell, JavaScript, Lua, Ruby, Perl, PHP or Go file can be run too.
- Add your own in `.editori/tasks.json` ("Tasks: Edit Tasks" in the command palette writes an example). Simple tasks in
  `.vscode/tasks.json` work as well; ones with `dependsOn`, `${input:…}` or an extension's type don't.
- Unsaved files are saved first (a setting), but never over changes made outside Editori. Commands run in bash, zsh or sh;
  with fish as your shell they run in bash.

**Git**
- Change markers in the gutter for added, modified and deleted lines, updated as you type.
- Source Control view (Ctrl+Shift+G): staged and unstaged changes, stage, unstage and discard per file or all at once,
  and commit with Ctrl+Enter.
- Click a change to open a read-only diff with removed and added lines, old and new line numbers, and unchanged runs
  folded away.
- Stage, unstage or discard one change or just the selected lines, from buttons in the diff or by clicking a change
  marker in the gutter.
- Several repositories in one folder: those in subfolders are found too, each with its own branch, changes and commit
  message. The view follows the file you're looking at.
- History of the repository or of one file (across renames), and what each commit changed.
- Who last changed the current line, when and in which commit, shown at the end of the line. It can be turned off.
- Merge conflicts coloured in the editor with buttons to keep either side or both. Merges and rebases can be finished or
  stopped from the Source Control view.
- Amend or undo the last commit, stash changes and bring them back, fetch, and merge branches.
- Status colours and letters in the file tree, and the branch with ahead/behind counts in the status bar.
- Switch or create branches from the branch picker, and pull or push with one click. Editori uses your installed
  `git`, so your config, hooks and credential helpers apply.
- Clone a repository from its address, or just `owner/name` for one on GitHub, and open it when it's done. Private ones work if
  git already has your SSH key or login.

**Language servers**
- Completion as you type (or Ctrl+Space), with automatic imports where the server supports them, and parameter hints.
- Errors and warnings underlined as you work, with counts in the status bar.
- Problems panel next to the terminal (Ctrl+Shift+M): every problem by file, with a text filter and switches for errors,
  warnings, information and the current file.
- Quick fixes and refactorings (Ctrl+.) from a menu at the caret, the lightbulb beside the line, the hover card or the
  problems panel. Organize imports (Shift+Alt+O) and fix all in file, where the server supports them.
- Hover for types and documentation, go to definition (F12 or Ctrl+click), find all references, and go back (Alt+Left).
- Rename a symbol across the project (F2) and format a file or selection (Shift+Alt+F).
- Uses the standard [Language Server Protocol](https://microsoft.github.io/language-server-protocol/). Install the
  server for your language and Editori finds it ([list](#language-servers)).

**Look and feel**
- Tokyo Night colours, or colours that follow your [wallpaper](#wallpaper-colours) and change with it live. Code and
  terminal colours lean towards the wallpaper but stay distinct from each other.
- Material 3 Expressive rounded panels, pill tabs and chips, and springy motion. Smooth wheel scrolling.
- Settings page (Ctrl+,): colours, font, sizes, scroll speed, indentation, minimap, format on save, shell and more.
  Changes apply at once and are saved in `~/.config/Editori/Editori.conf`.

## Dependencies

| Dependency | Version | Purpose |
|---|---|---|
| C++ compiler | GCC 10+ or Clang 12+ | C++17 |
| CMake | 3.21+ | build system |
| Qt | 6.5+ | Core, Gui, Quick, Quick Controls 2, Svg, D-Bus |
| KSyntaxHighlighting (KF6) | 6.0+ | syntax highlighting |
| libvterm | 0.3+ | terminal emulation for the integrated terminal |
| Git | 2.25+ | optional: source control, gutter markers, `.gitignore`-aware Go to File |
| Qt Image Formats, KImageFormats | any | optional: WebP, AVIF and more in picture tabs |
| xdg-desktop-portal | any | optional: your desktop's own [file picker](#file-picker) |

A monospace font such as **JetBrains Mono** (preferred) or Fira Code is recommended. Editori falls back to
your system monospace font. The UI uses **Inter** if it's installed.

### Arch Linux

```sh
sudo pacman -S --needed base-devel cmake ninja qt6-base qt6-declarative qt6-svg syntax-highlighting libvterm
```

### Fedora

```sh
sudo dnf install gcc-c++ cmake ninja-build qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtsvg-devel \
    kf6-syntax-highlighting-devel libvterm-devel
```

### Debian / Ubuntu

Debian 13 (trixie) / Ubuntu 25.04 or newer:

```sh
sudo apt install build-essential cmake ninja-build qt6-base-dev qt6-declarative-dev qt6-svg-dev \
    libkf6syntaxhighlighting-dev libvterm-dev qml6-module-qtquick-controls qml6-module-qtquick-layouts \
    qml6-module-qtquick-dialogs qml6-module-qtquick-window qml6-module-qtqml-workerscript \
    qml6-module-qtquick-templates
```

### NixOS

Nothing to install by hand: see [NixOS](#nixos-1) under *Building from source*.

### Language servers

These are optional. For each language, Editori starts the first one it finds in your `PATH` (or in `~/.local/bin`,
`~/.cargo/bin`, `~/go/bin` or `~/.npm-global/bin`) and shows it in the status bar.

| Language | Servers |
|---|---|
| C, C++ | `clangd` (for CMake projects, configure with `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`) |
| Rust | `rust-analyzer` |
| Python | `basedpyright`, `pyright` or `pylsp` |
| JavaScript, TypeScript | `typescript-language-server` or `vtsls` |
| QML | `qmlls6` or `qmlls` |
| Go, Lua, Zig, Java, Kotlin | `gopls`, `lua-language-server`, `zls`, `jdtls`, `kotlin-language-server` |
| Bash, CMake, Nix | `bash-language-server`, `cmake-language-server`, `nixd` or `nil` |
| HTML, CSS, JSON | `vscode-langservers-extracted` (or Arch's `vscode-*-languageserver` packages) |
| YAML, TOML, Markdown | `yaml-language-server`, `taplo`, `marksman` |
| Ruby, PHP, C#, Dart, Haskell, Swift, Svelte | `ruby-lsp` or `solargraph`, `intelephense`, `csharp-ls`, `dart`, `haskell-language-server`, `sourcekit-lsp`, `svelteserver` |

Language servers can run a project's build scripts (rust-analyzer does), so only open folders you trust.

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
./build/editori src/main.cpp --line 42:7  # ...at line 42, column 7
```

### Installing

```sh
sudo cmake --install build      # installs to /usr/local by default
```

This installs the `editori` binary and a desktop entry, so Editori shows up in your app launcher.
Use `-DCMAKE_INSTALL_PREFIX=/usr` at configure time to install under `/usr` instead.

### NixOS

Add Editori to your system's `flake.nix`. The address is that of the archive, since Nix can't read this repository's
SHA-256 git history, so `github:Su0pp/editori` doesn't work:

```nix
{
  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    editori.url = "https://github.com/Su0pp/editori/archive/refs/heads/main.tar.gz";
    editori.inputs.nixpkgs.follows = "nixpkgs";
  };

  outputs = { nixpkgs, editori, ... }: {
    nixosConfigurations.my-computer = nixpkgs.lib.nixosSystem {
      modules = [
        ./configuration.nix
        ({ pkgs, ... }: {
          environment.systemPackages = [
            editori.packages.${pkgs.stdenv.hostPlatform.system}.default
            pkgs.git
            # the language servers you want, for example:
            pkgs.nixd
            pkgs.clang-tools # clangd
            pkgs.qt6.qtdeclarative # qmlls
          ];
          fonts.packages = [ pkgs.nerd-fonts.jetbrains-mono pkgs.inter ];
        })
      ];
    };
  };
}
```

After `sudo nixos-rebuild switch` it's in your app launcher. `nix flake update editori` and another rebuild bring a
newer version. Run the update too if Nix says that the hash of the archive doesn't match, which happens after the
repository has changed.

To try it without installing:

```sh
nix run https://github.com/Su0pp/editori/archive/refs/heads/main.tar.gz
```

For projects with their own development shell, start Editori from it (`nix develop`, then `editori .`). Its language
servers, tasks and terminals then have the project's compilers and libraries.

To work on Editori itself, `nix develop path:.` in a clone gives a shell with everything for the CMake commands above,
and `nix build path:.` builds the package. A build made with CMake only runs from that shell, as Nix keeps the parts of
Qt in separate places.

### Build options

| Option | Default | Description |
|---|---|---|
| `EDITORI_TESTS` | `ON` | Build the Qt Test unit tests |
| `CMAKE_BUILD_TYPE` | none | Use `Release` for daily use, `Debug` for development |
| `EDITORI_QT_PLUGINS`, `EDITORI_QML_MODULES` | none | Extra folders to look for Qt plugins and QML modules in, with a `:` between them. Used by the Nix package |

## File picker

Open and Save dialogs go through xdg-desktop-portal, so you get whichever picker your desktop is set up to use. To use
[Kansio](https://github.com/Su0pp/Kansio), follow the *File picker* section of its README. Without a portal, Editori
shows Qt's own dialog.

## Wallpaper colours

With **Colours: Wallpaper** (the default), Editori takes one colour from your wallpaper and turns the Tokyo Night
palette towards it. It looks in this order:

1. `~/.local/state/newshell/palette.json`, a file containing `{"source": "#rrggbb"}`
2. `~/.local/state/newshell/wallpapers`, lines of the form `MONITOR|/path/to/image`
3. `hyprctl hyprpaper listactive`

If none of these find a wallpaper, it uses Tokyo Night. The folder is watched, so any wallpaper tool can re-theme
Editori by writing the first file. Video wallpapers need `ffmpeg`.

## Keyboard shortcuts

These are the usual ones. Change them in the settings under **Keyboard shortcuts**; what you change is saved in
`~/.config/Editori/shortcuts.json`. Keys for moving around, copying and pasting are fixed.

### Files, tabs and groups

| Action | Shortcut |
|---|---|
| Go to file | Ctrl+P |
| Command palette | Ctrl+Shift+P, F1 |
| Go to line | Ctrl+G (or type `:12:4` in Ctrl+P) |
| New file | Ctrl+N |
| Open folder / open file | Ctrl+O / Ctrl+Alt+O |
| Save / Save as / Save all | Ctrl+S / Ctrl+Shift+S / Ctrl+Alt+S |
| Close tab | Ctrl+W, middle-click |
| Next / previous tab | Ctrl+Tab / Ctrl+Shift+Tab, Ctrl+PgDn / Ctrl+PgUp |
| Split editor right | Ctrl+\\ |
| Focus editor group 1 / 2 / 3 | Ctrl+1 / Ctrl+2 / Ctrl+3 |
| Move tab to next / previous group | Ctrl+Alt+→ / Ctrl+Alt+← |
| Toggle sidebar | Ctrl+B |
| Show files / search / source control in sidebar | Ctrl+Shift+E / Ctrl+Shift+F / Ctrl+Shift+G |
| Toggle terminal | Ctrl+` or Ctrl+Ö |
| Settings | Ctrl+, |
| New terminal | Ctrl+Shift+` or Ctrl+Shift+Ö |
| Split terminal | Ctrl+Shift+5 |
| Close terminal pane | Ctrl+Shift+W |
| Run a task | Ctrl+Shift+B |
| Run the last task again | F5 |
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

### Code navigation

| Action | Shortcut |
|---|---|
| Suggest completions | Ctrl+Space |
| Go to definition | F12 or Ctrl+click |
| Markdown preview | Ctrl+Shift+V |
| Find all references | Shift+F12 |
| Go to matching bracket | Ctrl+Shift+\ |
| Go back / forward | Alt+Left / Alt+Right |
| Rename symbol | F2 |
| Format file or selection | Shift+Alt+F |
| Next / previous problem | F8 / Shift+F8 |
| Quick fix or refactor | Ctrl+. |
| Organize imports | Shift+Alt+O |
| Show / hide the problems panel | Ctrl+Shift+M |

### Source control

| Action | Shortcut |
|---|---|
| Show source control | Ctrl+Shift+G |
| Commit | Ctrl+Enter in the message box |
| Switch or create a branch | click the branch in the status bar |
| Stage or discard one change | click its marker in the gutter, or use the buttons in the diff |
| History, stash, amend, merge | Source Control view, or type "Git" in the command palette |

### Terminal

| Action | Shortcut |
|---|---|
| Copy / paste | Ctrl+Shift+C / Ctrl+Shift+V (or right-click) |
| Paste the primary selection | Middle-click, Shift+Insert |
| Open a link or file | Ctrl+click (Ctrl+Shift+click in programs that use the mouse) |
| Go to the pane on the left / right | Alt+Left / Alt+Right |
| Scroll back / forward a page | Shift+PgUp / Shift+PgDn |
| Bypass an app's mouse mode to select | Shift+drag |
| Zoom | Ctrl+scroll |


## Development

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
cd build && ctest --output-on-failure
```

The tests cover the text engine, editing commands, incremental highlighting, tabs and groups, the fuzzy
matcher, find/replace, project search, the terminal and file I/O. `tests/manual/make_samples.sh` generates stress files: a 200k-character line, a
100k-line file, a CRLF file and a binary file.

### Project layout

```
src/core/   text buffer, document (cursors, editing, undo), highlighter, colour scheme, find/replace, conflict markers, snippets,
            Markdown to HTML, colours in code
src/app/    workspace, open files, editor groups, file tree, file index, fuzzy matcher, project search, git
            (status, staging parts of files, history, blame, several repositories),
            language service and quick fixes, problems list, tasks, snippets, shortcuts, system file picker
src/lsp/    language server process, protocol parsing, table of known servers
src/term/   pty process, libvterm terminal session, terminal tabs and panes, links in the output
src/ui/     the CodeView editor and TerminalView surfaces, and the SVG icon item
qml/        the user interface (Qt Quick)
tests/      Qt Test unit tests
third_party/ md4c, the Markdown parser (MIT)
data/       desktop entry, icon, built-in snippets
nix/        the package for Nix, used by flake.nix
```

## Contributing

Bug reports and pull requests are welcome. Please open an issue first for larger changes, and make sure
`ctest` passes before submitting.

## License

Editori is free software, licensed under the [GNU General Public License v3.0](LICENSE).

Editori uses [Qt](https://www.qt.io/) (LGPLv3), [KSyntaxHighlighting](https://invent.kde.org/frameworks/syntax-highlighting) (MIT),
[libvterm](https://www.leonerd.org.uk/code/libvterm/) (MIT) and [MD4C](https://github.com/mity/md4c) (MIT).
