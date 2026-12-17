# Editori Stage 1 (Core Editor) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A runnable Editori that opens a folder, shows a file tree, and edits one file at a time in a fast custom editor with syntax highlighting, multiple cursors and undo/redo.

**Architecture:** C++ core (`TextBuffer` → `Document` with cursors/undo → `Highlighter`) rendered by a `CodeView` QQuickPaintedItem that paints only visible lines; QML shell (Theme singleton, sidebar tree, editor area) on top. Tests use Qt Test on the C++ core.

**Tech Stack:** C++17, Qt 6.4+ (Core, Gui, Quick, QuickControls2, Test), KF6 SyntaxHighlighting, CMake + Ninja.

**Spec:** `docs/superpowers/specs/2026-12-14-editori-design.md`

## Global Constraints
- Builds with Qt ≥ 6.4 and KF6 SyntaxHighlighting (`syntax-highlighting` on Arch).
- Tokyo Night palette: bg `#1a1b26`, bg_dark `#16161e`, surface `#1f2335`, highlight `#292e42`, fg `#c0caf5`, comment `#565f89`, blue `#7aa2f7`, cyan `#7dcfff`, magenta `#bb9af7`, green `#9ece6a`, orange `#ff9e64`, yellow `#e0af68`, red `#f7768e`, teal `#73daca`.
- M3 Expressive shapes: 28px window-level panels, 16px cards, pill buttons.
- Scroll speed: 3 lines per wheel notch minimum, trackpad pixel deltas 1:1 ×1.5.
- No debugger, no extensions.

## Review Focus
1. CRLF files: line endings preserved on save (not converted to LF).
2. Binary / non-UTF-8 files: not opened as garbage text; a notice is shown instead.
3. Very long lines (minified JS, 200k chars): opening and scrolling don't hang.
4. 100k-line file: typing re-highlights incrementally, not from the top.
5. Surrogate pairs / emoji: cursor never lands inside a pair; Backspace deletes the whole character.

---

### Task 1: Scaffold + TextBuffer
**Files:** Create `CMakeLists.txt`, `src/core/textbuffer.{h,cpp}`, `tests/tst_textbuffer.cpp`
**Interfaces — Produces:** `struct TextPos { int line; int col; }` (ordered, ==); `class TextBuffer { int lineCount(); const QString& line(int); TextPos insert(TextPos, const QString&); QString remove(TextPos a, TextPos b); QString text(TextPos a, TextPos b); QString toPlainText(); void setText(const QString&); QString eol(); signal-free }`.
- [ ] Test `insertMultiline` ("ab" insert "x\ny" at 0:1 → lines "ax","yb", returns 1:1), `removeAcrossLines`, `crlfDetectedAndPreserved` (setText "a\r\nb" → eol "\r\n", toPlainText round-trips).
- [ ] Run, see FAIL. Implement. Run, PASS. Commit.

### Task 2: Document (cursors, selections, undo)
**Files:** Create `src/core/document.{h,cpp}`, `tests/tst_document.cpp`
**Interfaces — Consumes:** TextBuffer. **Produces:** `struct Cursor { TextPos pos, anchor; int preferredX; }`; `class Document : QObject { cursors(); setCursors(); type(QString); backspace(); del(); newline(); undo(); redo(); addCursorAtNextOccurrence(); addCursorAbove/Below(); moveCursors(Move, bool select); bool modified; signals linesChanged(int from,int to), cursorsChanged() }`.
- [ ] Tests: `multiCursorTyping` (two cursors type "x" in both), `undoGroupsTyping` (typing "abc" undoes as one step; newline breaks group), `ctrlDSelectsNextOccurrence`, `backspaceSurrogatePair` (removes whole emoji), `overlappingCursorsMerge`.
- [ ] FAIL → implement → PASS → commit.

### Task 3: Highlighter
**Files:** Create `src/core/highlighter.{h,cpp}`, `src/core/tokyotheme.{h,cpp}`, `tests/tst_highlighter.cpp`
**Interfaces — Produces:** `class Highlighter : QObject, KSyntaxHighlighting::AbstractHighlighter { setDefinitionForFile(QString path); QVector<QTextLayout::FormatRange> formats(int line); void invalidateFrom(int line); QString lineCommentMarker(); signal highlightChanged(int from,int to) }`. Highlights lazily up to requested line; after an edit re-runs from the edited line and stops when the end state equals the cached state.
- [ ] Tests: `cppKeywordColoured`, `editRehighlightsLocally` (10k-line file, edit line 5000 → re-highlights < 50 lines), `blockCommentPropagates` (insert "/*" re-highlights following lines).
- [ ] FAIL → implement → PASS → commit.

### Task 4: CodeView item
**Files:** Create `src/ui/codeview.{h,cpp}`
**Interfaces — Consumes:** Document, Highlighter. **Produces:** QML type `CodeView { document; fontSize; contentY; contentHeight; firstVisibleLine; }` with paint of gutter (line numbers, current line), selections, carets (blinking), highlighted text via cached per-line QTextLayout; keyboard (VS Code bindings), mouse (click, drag, double/triple click, Alt+click add cursor, Ctrl+wheel zoom), wheel scrolling per Global Constraints; long lines truncated at 10k painted chars per line.
- [ ] Manual check script: `tests/manual/longline.js` (200k chars) opens and scrolls; commit.

### Task 5: App shell, file tree, file I/O
**Files:** Create `src/main.cpp`, `src/app/workspace.{h,cpp}`, `qml/Main.qml`, `qml/Theme.qml`, `qml/Sidebar.qml`, `qml/EditorArea.qml`, `tests/tst_workspace.cpp`
**Interfaces — Produces:** `class Workspace : QObject { rootPath; openFolder(QString); openFile(QString) -> bool; save(); currentDocument; currentPath; QString notice }`.
- [ ] Tests: `binaryFileRefused` (file with NUL bytes → openFile false, notice set), `saveKeepsCrlf`.
- [ ] Implement; Ctrl+O folder dialog, Ctrl+S save, unsaved dot, discard prompt on switching files. FAIL → PASS → commit.

### Task 6: Editing conveniences
**Files:** Modify `src/core/document.{h,cpp}`, `tests/tst_document.cpp`
- [ ] Tests: `autoIndentKeepsIndent`, `bracketAutoClose` ("(" → "()" caret between; typing ")" over closer skips), `tabIndentsSelection` / `shiftTabOutdents`, `toggleLineComment` (with marker "//"), `moveLineUp`, `duplicateLine`.
- [ ] FAIL → implement → PASS → commit.
