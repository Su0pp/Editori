# Editori — design

## Intent
A VS Code–like code editor for Linux in the user's Tokyo Night + Material 3 Expressive style,
sibling of Kansio, Kuva, Mittari, Muistio and Terminaali. They want a daily-driver editor that looks
like their other apps, with real language smarts via LSP.

## Goals
- Fast custom editor with syntax highlighting for many languages, multiple cursors, folder-as-project.
- Tabs, splits, quick open, command palette, project search, integrated terminal, git, LSP.
- Same look and wallpaper-colour engine as the sibling apps.

## Non-goals
- VS Code extension compatibility.
- Debugger (user confirmed they don't use it).

## Anti-goals
- Laggy typing/scrolling on large files. Slow scroll speed (user has asked for faster scrolling in past apps).

## Approaches considered
1. **QML TextEdit-based editor** (as a quick start): easy, but slow on large files, no multi-cursor, weak control over rendering. Rejected.
2. **Embed KTextEditor (Kate's engine)**: very capable, but QWidget-based, so it can't take the M3 Expressive QML look. Rejected.
3. **Custom QQuickPaintedItem editor + own line buffer + KF6 SyntaxHighlighting** (chosen): full control over look and performance; KSyntaxHighlighting gives 300+ languages and comment markers; the app stays C++/Qt 6/QML like its siblings.

## Decided by user
- 7 stages: core editor → tabs/layout → search → terminal → git → LSP → polish.
- LSP support wanted; no debugging; no extensions.

## Builder's calls (stated to user)
- Name Editori; C++17, Qt 6 (Quick, QuickControls2), CMake; dependency `syntax-highlighting` (KF6) on Arch.
- Buffer: vector of lines; edits as operations with grouped undo/redo.
- Highlighting: per-line state cache, re-highlight from the edited line until state converges; Tokyo Night colours mapped from KSyntaxHighlighting default styles.
- File tree: QFileSystemModel in a QML TreeView, hiding .git.
