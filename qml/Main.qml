import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Editori.Core

ApplicationWindow {
    id: win
    width: 1400
    height: 880
    minimumWidth: 720
    minimumHeight: 420
    visible: true
    color: Theme.window
    title: (Workspace.currentFile ? (Workspace.currentFile.modified ? "● " : "") + Workspace.currentFile.name + " — " : "")
           + (Workspace.rootName !== "" ? Workspace.rootName + " — " : "") + "Editori"
    font.family: Theme.uiFont

    property bool sidebarShown: true
    property bool bottomShown: false
    property string bottomView: "terminal"   // or "problems"
    property real bottomHeight: 290
    property real sidebarWidth: 270
    property var groupRatios: [1, 1, 1]
    property bool closeConfirmed: false

    readonly property var activePanel: groupRepeater.count > Workspace.activeGroupIndex ? groupRepeater.itemAt(Workspace.activeGroupIndex) : null
    readonly property var activeView: activePanel ? activePanel.currentView : null

    function focusActive() {
        if (settings.open) settings.forceActiveFocus()
        else if (shortcutsPage.open) shortcutsPage.takeFocus()
        else if (activePanel && !sidebar.typing) activePanel.focusEditor()
    }

    property var afterPalette: null   // for commands that need the keyboard: run once the palette has let go of it
    // ----- file actions -----
    property var pendingAfterSave: null   // function to run after a Save As completes
    property var saveAsTarget: null

    function save(file, then) {
        if (!file || file.isDiff || file.isImage) return
        if (file.isUntitled) { saveAs(file, then); return }
        if (!then) { Workspace.saveFormatted(file); return }
        if (Workspace.saveFile(file)) then()
    }
    function saveAs(file, then) {
        if (!file || file.isDiff || file.isImage) return
        saveAsTarget = file
        pendingAfterSave = then || null
        const p = file.isUntitled ? "" : file.path
        Workspace.picker.open("save", "Save as", p !== "" ? p.substring(0, p.lastIndexOf("/")) : Workspace.rootPath, file.name)
    }
    function closeTab(g, i) {
        if (!Workspace.tabNeedsPrompt(g, i)) { Workspace.closeTab(g, i); Qt.callLater(focusActive); return }
        Workspace.activateTab(g, i)
        const f = Workspace.groups[g].currentFile
        unsaved.fileCount = 1
        unsaved.fileName = f.name
        unsaved.onSave = () => save(f, () => { Workspace.closeTab(g, Workspace.groups[g].indexOf(f)); Qt.callLater(focusActive) })
        unsaved.onDiscard = () => { Workspace.closeTab(g, Workspace.groups[g].indexOf(f)); Qt.callLater(focusActive) }
        unsaved.open()
    }
    function openAt(path, line, col, length) {
        if (!Workspace.openFile(path, true)) return
        Qt.callLater(() => { if (activePanel) activePanel.showCode(); if (activeView) { activeView.selectRange(line, col, length); activeView.forceActiveFocus() } })
    }
    function findInFiles() {
        win.sidebarShown = true
        sidebar.showSearch(activeView ? activeView.singleLineSelection() : "")
    }

    // Ctrl+` / Ctrl+Ö: open and focus the terminal; again from the terminal hides it.
    function toggleTerminal() {
        if (bottomShown && terminalPanel.terminalFocused) { hideBottom(); return }
        bottomShown = true
        bottomView = "terminal"
        if (Workspace.terminals.count === 0) Workspace.newTerminal()
        Qt.callLater(terminalPanel.focusTerminal)
    }
    function newTerminal() {
        bottomShown = true
        bottomView = "terminal"
        terminalPanel.newTerminal()
    }

    function splitTerminal() {
        bottomShown = true
        bottomView = "terminal"
        terminalPanel.splitTerminal()
    }

    // ----- tasks -----
    function lineForTasks() { return activeView ? activeView.caretLine() + 1 : 1 }
    function pickTask() {
        const esc = s => s.replace(/&/g, "&amp;").replace(/</g, "&lt;")
        const list = Workspace.tasks(lineForTasks()).map(t => {
            const said = t.problem !== "" ? "can't run here" : t.command.length > 64 ? t.command.substring(0, 63) + "…" : t.command
            return { label: (t.where !== "" ? t.where + "  ›  " : "") + t.name, note: esc(said), run: () => runTask(t.id) }
        })
        quickOpen.openOptions(list.length > 0 ? "Run a task" : "No tasks found here", list.concat([{ label: "Edit this folder's tasks…", note: ".editori/tasks.json", run: () => editTasks() }]), Icons.play)
    }
    function runTask(id) {
        if (!Workspace.runTask(id)) return
        bottomShown = true
        bottomView = "terminal"
    }
    function runLastTask() {
        const id = Workspace.lastTask(lineForTasks())
        if (id === "") pickTask()
        else runTask(id)
    }
    function editTasks() { if (Workspace.editTasks()) Qt.callLater(focusActive) }
    Connections {
        target: Workspace.terminals
        // Say so if a task fails where it can't be seen.
        function onTaskEnded(tab, title, state, exitCode) {
            const seen = win.bottomShown && win.bottomView === "terminal" && Workspace.terminals.currentTab === tab
            if (state === "failed" && !seen) Workspace.setNotice("\"" + title + "\" failed with exit code " + exitCode + ".")
        }
    }
    function followLink(kind, target, line) {
        if (kind === "url") Qt.openUrlExternally(target)
        else if (kind === "file") openFromTerminal(target, line, 0)
        else if (kind === "folder") Workspace.showInFileManager(target)
        else Workspace.setNotice("This link leads nowhere: " + target)
    }
    // A file named in the terminal's output; line and col are 0 when it didn't say.
    function openFromTerminal(path, line, col) {
        if (line > 0) { jumpTo(path, line - 1, Math.max(0, col - 1), 0); return }
        const from = here()
        if (!Workspace.openFile(path, true)) return
        if (from) { backStack = backStack.concat([from]).slice(-100); forwardStack = [] }
        Qt.callLater(focusActive)
    }

    // ----- code navigation -----
    property var backStack: []      // [{path, line, col}]
    property var forwardStack: []
    function here() {
        const f = Workspace.currentFile
        const v = activePanel && activePanel.current ? activePanel.current.editor : null   // though only its preview may show
        return f && !f.isUntitled && !f.isDiff && !f.isImage && v ? { path: f.path, line: v.caretLine(), col: v.caretColumn() } : null
    }
    function jumpTo(path, line, col, length) {
        const from = here()
        if (from) { backStack = backStack.concat([from]).slice(-100); forwardStack = [] }
        openAt(path, line, col, length)
    }
    function navigate(back) {
        const from = here()
        const stack = (back ? backStack : forwardStack).slice()
        if (stack.length === 0) return
        const to = stack.pop()
        const other = (back ? forwardStack : backStack).concat(from ? [from] : [])
        if (back) { backStack = stack; forwardStack = other } else { forwardStack = stack; backStack = other }
        openAt(to.path, to.line, to.col, 0)
    }
    function hideBottom() { bottomShown = false; focusActive() }
    // Ctrl+Shift+M: open and focus the problems; again from there hides them.
    function toggleProblems() {
        if (bottomShown && bottomView === "problems" && problemsPanel.hasFocus) hideBottom()
        else showProblems()
    }
    function showProblems() {
        bottomShown = true
        bottomView = "problems"
        Qt.callLater(problemsPanel.focusList)
    }
    // The problems pills: open the panel, or close it if that's what is showing.
    function problemsClicked() { if (bottomShown && bottomView === "problems") hideBottom(); else showProblems() }
    function quickFix() { if (activeView) { activeView.forceActiveFocus(); Workspace.lang.requestFixes(Workspace.currentFile) } }
    function goToProblem(direction) {
        const p = Workspace.lang.nextProblem(Workspace.currentFile, direction)
        if (p.line === undefined) { Workspace.setNotice("No problems in this file."); return }
        if (activePanel) activePanel.showCode()
        if (!activeView) return
        activeView.selectRange(p.line, p.col, 0)
        activeView.forceActiveFocus()
    }
    Connections {
        target: Workspace.lang
        function onJumpRequested(path, line, col) { win.jumpTo(path, line, col, 0) }
        function onLocationsReady(title, items) { quickOpen.openPlaces(title, items) }
    }

    function showGit() { win.sidebarShown = true; sidebar.showGit() }
    function showHistory(path) { win.sidebarShown = true; sidebar.showHistory(path) }
    // Stage, unstage or discard the selected lines, in a diff tab or the file itself.
    function lines(action) {
        const f = Workspace.currentFile
        if (!f || !activeView) return
        const s = activeView.selectedLines()
        if (action === "stage" && f.diffKind === "staged") Workspace.setNotice("These lines are already staged.")
        else if (action === "unstage" && f.diffKind !== "staged") Workspace.setNotice("Open the staged version of the file to unstage part of it.")
        else Workspace.changePart(action, Workspace.pickPart(f, s.from, s.to, !s.any))
    }
    function showLineCommit() {
        const f = Workspace.currentFile
        const b = f && activeView && Workspace.blame.file === f ? Workspace.blame.at(activeView.caretLine()) : {}
        if (!b.oid) { Workspace.setNotice(Prefs.blame ? "This line hasn't been committed yet." : "Turn on “Who changed this line” in the settings first."); return }
        Workspace.openCommitDiff(Workspace.repos.repoOf(f.path), b.oid, b.rel, b.orig)
    }
    function nextConflict() {
        if (activePanel) activePanel.showCode()
        const f = Workspace.currentFile
        const line = f && !f.isDiff && activeView ? f.conflicts.next(activeView.caretLine(), 1) : -1
        if (line < 0) { Workspace.setNotice("No conflicts in this file."); return }
        activeView.goToPosition(line, 0)
        activeView.forceActiveFocus()
    }
    function openCurrentChanges() {
        const f = Workspace.currentFile
        if (f && !f.isUntitled && !f.isDiff && !Workspace.openDiff(f.path, false))
            Workspace.setNotice(f.name + " isn't inside a git repository.")
    }

    function closeCurrentTab() {
        const g = Workspace.activeGroup
        if (g && g.currentIndex >= 0) closeTab(Workspace.activeGroupIndex, g.currentIndex)
    }

    // Saves named files, then asks for a name for each untitled one, then runs `done`.
    // Stops (window stays open) if a save fails or a Save As is cancelled.
    function saveEverythingThen(done) {
        if (!Workspace.saveAll()) return  // the failure is shown as a notice
        const untitled = Workspace.modifiedFiles().filter(f => f.isUntitled)
        if (untitled.length === 0) { done(); return }
        saveAs(untitled[0], () => saveEverythingThen(done))
    }

    // ----- session -----
    // Whether everything unsaved is stored with it.
    function saveSession(keepUnsaved, ticking) {
        const views = []
        for (let i = 0; i < groupRepeater.count; ++i) views.push(groupRepeater.itemAt(i) ? groupRepeater.itemAt(i).viewStates() : [])
        return Workspace.saveSession(views, { sidebarShown: sidebarShown, sidebarWidth: sidebarWidth, terminalHeight: bottomHeight, ratios: groupRatios, recentTasks: Workspace.recentTasks() }, keepUnsaved, ticking === true)
    }
    function applySessionUi() {
        const ui = Workspace.sessionUi()
        if (ui.sidebarShown !== undefined) sidebarShown = ui.sidebarShown
        if (ui.sidebarWidth > 0) sidebarWidth = Math.max(180, Math.min(520, ui.sidebarWidth))
        if (ui.terminalHeight > 0) bottomHeight = ui.terminalHeight
        Workspace.setRecentTasks(ui.recentTasks || [])
        if (ui.ratios && ui.ratios.length === 3 && ui.ratios.every(r => r > 0)) groupRatios = [ui.ratios[0], ui.ratios[1], ui.ratios[2]]
    }
    function openFolder(url) { const kept = saveSession(true); Workspace.switchFolder(url.toString(), kept) }
    Timer { interval: 10000; repeat: true; running: true; onTriggered: win.saveSession(true, true) }   // in case the session ends without a goodbye

    Binding { target: Theme; property: "pal"; value: ColorScheme.colors }
    Binding { target: ColorScheme; property: "mode"; value: Prefs.colorMode }
    Binding { target: ColorScheme; property: "screenName"; value: win.screen ? win.screen.name : "" }

    function pickSnippet() {
        const esc = s => s.replace(/&/g, "&amp;").replace(/</g, "&lt;")
        const list = Workspace.snippetList().map((s, i) => ({ label: s.prefix !== "" ? s.prefix : s.name, note: esc(s.detail), run: () => { Workspace.insertSnippet(i); focusActive() } }))
        if (list.length === 0) Workspace.setNotice("There are no snippets for this kind of file yet. “Snippets: Edit Snippets for This Language” starts some.")
        else quickOpen.openOptions("Insert a snippet", list, Icons.box)
    }
    function newSnippet() {
        if (!activeView || !activeView.selectedLines().any) { Workspace.setNotice("Select the text for the snippet first."); return }
        quickOpen.openPrompt("Word to type for this snippet", (t) => t === "" ? "Type a word" : "Save the selection as", (t) => Workspace.saveSnippet(t))
    }
    function pickIndent() {
        const f = Workspace.currentFile
        if (!f || f.isDiff) return
        const choice = (label, spaces, n) => ({ label: label, run: () => f.chooseIndent(spaces, n) })
        quickOpen.openOptions("Indentation for " + f.name, [choice("2 spaces", true, 2), choice("3 spaces", true, 3), choice("4 spaces", true, 4), choice("8 spaces", true, 8),
                                                            choice("Tabs, 2 wide", false, 2), choice("Tabs, 4 wide", false, 4), choice("Tabs, 8 wide", false, 8)])
    }
    function stashChanges() {
        const git = Workspace.git
        quickOpen.openPrompt("Name this stash, or leave it empty", (t) => t === "" ? "Stash all changes" : "Stash all changes as", (t) => git.stash(t))
    }
    function pickFont() {
        const set = f => () => { Prefs.editorFont = f }
        quickOpen.openOptions("Editor font", [{ label: "Automatic", run: set("") }].concat(Prefs.monospaceFonts().map(f => ({ label: f, run: set(f) }))))
    }

    onActiveChanged: if (active) Workspace.refreshFromDisk()   // pick up changes made outside Editori

    onClosing: (close) => {
        if (closeConfirmed) { saveSession(false); return }
        if (saveSession(true)) return   // unsaved work is kept, and is here again next time
        const mods = Workspace.modifiedFiles()
        if (mods.length === 0) return
        close.accepted = false
        unsaved.fileCount = mods.length
        unsaved.fileName = mods[0].name
        unsaved.onSave = () => saveEverythingThen(() => { closeConfirmed = true; win.close() })
        unsaved.onDiscard = () => { closeConfirmed = true; win.close() }
        unsaved.open()
    }

    // ----- commands (palette + shortcuts) -----
    // `where` says when its keys work: always; all: unless the settings are open; app: nor in the terminal, whose
    // programs want most keys; editor: only while writing; terminal: only in there; notShell: app, and in a task that
    // has ended. `when` is one more condition for the keys; `pressed` replaces run when they differ.
    readonly property var commands: [
        { id: "go-to-file", title: "Go to File…", keys: ["Ctrl+P"], where: "all", run: () => quickOpen.openWith("") },
        { id: "command-palette", title: "Command Palette", keys: ["Ctrl+Shift+P", "F1"], where: "all", run: () => win.afterPalette = () => quickOpen.openWith(">") },
        { id: "go-to-line", title: "Go to Line…", keys: ["Ctrl+G"], where: "app", run: () => quickOpen.openWith(":") },
        { id: "find", title: "Find", keys: ["Ctrl+F"], where: "app", run: () => { if (activePanel) activePanel.openFind(false) } },
        { id: "replace", title: "Replace", keys: ["Ctrl+H"], where: "app", run: () => { if (activePanel) activePanel.openFind(true) } },
        { id: "find-next", title: "Find Next", keys: ["F3"], where: "app", run: () => { if (activePanel) activePanel.findNext() } },
        { id: "find-previous", title: "Find Previous", keys: ["Shift+F3"], where: "app", run: () => { if (activePanel) activePanel.findPrevious() } },
        { id: "search.find-in-files", title: "Search: Find in Files", keys: ["Ctrl+Shift+F"], where: "all", run: () => findInFiles() },
        { id: "view.show-files", title: "View: Show Files", keys: ["Ctrl+Shift+E"], where: "all", run: () => { win.sidebarShown = true; sidebar.showFiles() } },
        { id: "terminal.toggle-terminal", title: "Terminal: Toggle Terminal", keys: ["Ctrl+`", "Ctrl+Ö"], where: "all", run: () => toggleTerminal() },
        { id: "terminal.new-terminal", title: "Terminal: New Terminal", keys: ["Ctrl+Shift+`", "Ctrl+~", "Ctrl+Shift+Ö"], where: "all", run: () => newTerminal() },
        { id: "terminal.split-terminal", title: "Terminal: Split Terminal", keys: ["Ctrl+Shift+5", "Ctrl+%"], where: "all", run: () => splitTerminal() },
        { id: "terminal.close-terminal", title: "Terminal: Close Terminal", keys: ["Ctrl+Shift+W"], where: "terminal", run: () => { const t = Workspace.terminals; if (t.currentIndex >= 0) t.close(t.currentIndex) } },
        { id: "terminal.pane-left", title: "Terminal: Go to the Pane on the Left", keys: ["Alt+Left"], where: "terminal", when: () => terminalPanel.split, run: () => terminalPanel.movePane(-1) },
        { id: "terminal.pane-right", title: "Terminal: Go to the Pane on the Right", keys: ["Alt+Right"], where: "terminal", when: () => terminalPanel.split, run: () => terminalPanel.movePane(1) },
        { id: "tasks.run-task", title: "Tasks: Run Task…", keys: ["Ctrl+Shift+B"], where: "all", run: () => pickTask() },
        { id: "tasks.run-last-task-again", title: "Tasks: Run Last Task Again", keys: ["F5"], where: "notShell", run: () => runLastTask() },
        { id: "tasks.edit-tasks", title: "Tasks: Edit Tasks", keys: [], where: "all", run: () => editTasks() },
        { id: "markdown.preview-side", title: "Markdown: Preview Beside the Text", keys: ["Ctrl+Shift+V"], where: "app", when: () => isMarkdown, run: () => { if (activePanel) activePanel.setPreview("side") } },
        { id: "markdown.preview-only", title: "Markdown: Show Only the Preview", keys: [], where: "app", when: () => isMarkdown, run: () => { if (activePanel) activePanel.setPreview("only") } },
        { id: "snippets.insert-snippet", title: "Snippets: Insert Snippet…", keys: [], where: "app", run: () => win.afterPalette = pickSnippet },
        { id: "snippets.save-selection", title: "Snippets: Save Selection as Snippet…", keys: [], where: "app", run: () => win.afterPalette = newSnippet },
        { id: "snippets.edit-language", title: "Snippets: Edit Snippets for This Language", keys: [], where: "app", run: () => Workspace.editSnippets(false) },
        { id: "snippets.edit-all", title: "Snippets: Edit Snippets for All Languages", keys: [], where: "app", run: () => Workspace.editSnippets(true) },
        { id: "view.show-source-control", title: "View: Show Source Control", keys: ["Ctrl+Shift+G"], where: "all", run: () => showGit() },
        { id: "git.clone-repository", title: "Git: Clone Repository…", keys: [], where: "app", run: () => cloneDialog.show() },
        { id: "git.commit", title: "Git: Commit", keys: [], where: "all", run: () => showGit() },
        { id: "git.open-changes", title: "Git: Open Changes (current file)", keys: [], where: "all", run: () => openCurrentChanges() },
        { id: "git.stage-all-changes", title: "Git: Stage All Changes", keys: [], where: "all", run: () => Workspace.git.stageAll() },
        { id: "git.unstage-all-changes", title: "Git: Unstage All Changes", keys: [], where: "all", run: () => Workspace.git.unstageAll() },
        { id: "git.checkout-to-create-branch", title: "Git: Checkout to… / Create Branch…", keys: [], where: "all", run: () => quickOpen.openBranches() },
        { id: "git.pull", title: "Git: Pull", keys: [], where: "all", run: () => Workspace.git.pull() },
        { id: "git.push", title: "Git: Push", keys: [], where: "all", run: () => Workspace.git.push() },
        { id: "git.refresh", title: "Git: Refresh", keys: [], where: "all", run: () => Workspace.git.refresh() },
        { id: "git.fetch", title: "Git: Fetch", keys: [], where: "all", run: () => Workspace.git.fetch() },
        { id: "git.merge-branch", title: "Git: Merge Branch…", keys: [], where: "all", run: () => quickOpen.openBranches(true) },
        { id: "git.stage-selected-lines", title: "Git: Stage Selected Lines", keys: [], where: "all", run: () => lines("stage") },
        { id: "git.unstage-selected-lines", title: "Git: Unstage Selected Lines", keys: [], where: "all", run: () => lines("unstage") },
        { id: "git.discard-selected-lines", title: "Git: Discard Selected Lines", keys: [], where: "all", run: () => lines("discard") },
        { id: "git.amend-last-commit", title: "Git: Amend Last Commit", keys: [], where: "all", run: () => { showGit(); sidebar.gitPane.amend(Workspace.git) } },
        { id: "git.undo-last-commit", title: "Git: Undo Last Commit", keys: [], where: "all", run: () => { showGit(); sidebar.gitPane.undoCommit(Workspace.git) } },
        { id: "git.stash-all-changes", title: "Git: Stash All Changes…", keys: [], where: "all", run: () => stashChanges() },
        { id: "git.show-history", title: "Git: Show History", keys: [], where: "all", run: () => showHistory("") },
        { id: "git.show-file-history", title: "Git: Show File History", keys: [], where: "all", run: () => { const f = Workspace.currentFile; if (f && !f.isUntitled) showHistory(f.path) } },
        { id: "git.show-this-lines-commit", title: "Git: Show This Line's Commit", keys: [], where: "all", run: () => showLineCommit() },
        { id: "git.go-to-next-conflict", title: "Git: Go to Next Conflict", keys: [], where: "all", run: () => nextConflict() },
        { id: "git.toggle-who-changed-this-line", title: "Git: Toggle Who Changed This Line", keys: [], where: "all", run: () => Prefs.blame = !Prefs.blame },
        { id: "file.new-file", title: "File: New File", keys: ["Ctrl+N"], where: "app", run: () => Workspace.newFile() },
        { id: "file.open-folder", title: "File: Open Folder…", keys: ["Ctrl+O"], where: "app", run: () => pickFolder() },
        { id: "file.open-file", title: "File: Open File…", keys: ["Ctrl+Alt+O"], where: "app", run: () => pickFile() },
        { id: "file.new-folder", title: "File: New Folder", keys: [], where: "all", run: () => win.afterPalette = () => { win.sidebarShown = true; sidebar.showFiles(); sidebar.startNew(sidebar.targetDir(), true) } },
        { id: "file.save", title: "File: Save", keys: ["Ctrl+S"], where: "app", run: () => save(Workspace.currentFile) },
        { id: "file.save-as", title: "File: Save As…", keys: ["Ctrl+Shift+S"], where: "app", run: () => saveAs(Workspace.currentFile) },
        { id: "file.save-all", title: "File: Save All", keys: ["Ctrl+Alt+S"], where: "app", run: () => Workspace.saveAll() },
        { id: "view.close-editor", title: "View: Close Editor", keys: ["Ctrl+W"], where: "app", run: () => closeCurrentTab() },
        { id: "view.split-editor-right", title: "View: Split Editor Right", keys: ["Ctrl+\\"], where: "app", run: () => Workspace.splitRight() },
        { id: "view.move-editor-into-next-group", title: "View: Move Editor into Next Group", keys: ["Ctrl+Alt+Right"], where: "all", run: () => Workspace.moveTab(1) },
        { id: "view.move-editor-into-previous-group", title: "View: Move Editor into Previous Group", keys: ["Ctrl+Alt+Left"], where: "all", run: () => Workspace.moveTab(-1) },
        { id: "view.focus-first-editor-group", title: "View: Focus First Editor Group", keys: ["Ctrl+1"], where: "all", run: () => Workspace.focusGroup(0) },
        { id: "view.focus-second-editor-group", title: "View: Focus Second Editor Group", keys: ["Ctrl+2"], where: "all", run: () => Workspace.focusGroup(1) },
        { id: "view.focus-third-editor-group", title: "View: Focus Third Editor Group", keys: ["Ctrl+3"], where: "all", run: () => Workspace.focusGroup(2) },
        { id: "view.next-editor", title: "View: Next Editor", keys: ["Ctrl+Tab", "Ctrl+PgDown"], where: "all", run: () => Workspace.cycleTab(1) },
        { id: "view.previous-editor", title: "View: Previous Editor", keys: ["Ctrl+Shift+Tab", "Ctrl+PgUp"], where: "all", run: () => Workspace.cycleTab(-1) },
        { id: "view.toggle-sidebar", title: "View: Toggle Sidebar", keys: ["Ctrl+B"], where: "all", run: () => win.sidebarShown = !win.sidebarShown },
        { id: "view.toggle-minimap", title: "View: Toggle Minimap", keys: [], where: "all", run: () => Prefs.minimap = !Prefs.minimap },
        { id: "preferences.open-settings", title: "Preferences: Open Settings", keys: ["Ctrl+,"], where: "always", run: () => settings.show(), pressed: () => settings.open ? settings.hide() : settings.show() },
        { id: "preferences.keyboard-shortcuts", title: "Preferences: Keyboard Shortcuts", keys: [], where: "all", run: () => shortcutsPage.show() },
        { id: "editor.change-indentation", title: "Editor: Change Indentation…", keys: [], where: "all", run: () => pickIndent() },
        { id: "go-to-matching-bracket", title: "Go to Matching Bracket", keys: ["Ctrl+Shift+\\", "Ctrl+|"], where: "app", run: () => editorAction("jumpToBracket") },
        { id: "quit", title: "Quit", keys: ["Ctrl+Q"], where: "always", run: () => win.close() },
        { id: "file-tree.collapse-all", title: "File Tree: Collapse All", keys: [], where: "all", run: () => Workspace.fileTree.collapseAll() },
        { id: "change-language-mode", title: "Change Language Mode", keys: [], where: "all", run: () => quickOpen.openLanguages() },
        { id: "go-to-definition", title: "Go to Definition", keys: ["F12"], where: "app", run: () => Workspace.lang.goToDefinition(Workspace.currentFile) },
        { id: "find-all-references", title: "Find All References", keys: ["Shift+F12"], where: "app", run: () => Workspace.lang.findReferences(Workspace.currentFile) },
        { id: "go-back", title: "Go Back", keys: ["Alt+Left"], where: "app", run: () => navigate(true) },
        { id: "go-forward", title: "Go Forward", keys: ["Alt+Right"], where: "app", run: () => navigate(false) },
        { id: "rename-symbol", title: "Rename Symbol", keys: ["F2"], where: "app", run: () => { if (activePanel) activePanel.renameSymbol() } },
        { id: "format-document-or-selection", title: "Format Document or Selection", keys: ["Shift+Alt+F"], where: "app", run: () => Workspace.lang.format(Workspace.currentFile) },
        { id: "quick-fix", title: "Quick Fix…", keys: ["Ctrl+."], where: "app", run: () => win.afterPalette = quickFix, pressed: () => problemsPanel.hasFocus ? problemsPanel.fixCurrent() : quickFix() },
        { id: "organize-imports", title: "Organize Imports", keys: ["Shift+Alt+O"], where: "app", run: () => Workspace.lang.sourceAction(Workspace.currentFile, "source.organizeImports") },
        { id: "fix-all-in-file", title: "Fix All in File", keys: [], where: "all", run: () => Workspace.lang.sourceAction(Workspace.currentFile, "source.fixAll") },
        { id: "suggest-completions", title: "Suggest Completions", keys: ["Ctrl+Space"], where: "editor", run: () => { if (activeView) { activeView.forceActiveFocus(); Workspace.lang.triggerCompletion(Workspace.currentFile) } } },
        { id: "view.show-problems", title: "View: Show Problems", keys: ["Ctrl+Shift+M"], where: "all", run: () => win.afterPalette = showProblems, pressed: () => toggleProblems() },
        { id: "problems.go-to-next", title: "Problems: Go to Next", keys: ["F8"], where: "app", run: () => goToProblem(1) },
        { id: "problems.go-to-previous", title: "Problems: Go to Previous", keys: ["Shift+F8"], where: "app", run: () => goToProblem(-1) },
        { id: "language-server.restart", title: "Language Server: Restart", keys: [], where: "all", run: () => Workspace.lang.restart(Workspace.currentFile) },
        { id: "editor.toggle-line-comment", title: "Editor: Toggle Line Comment", keys: ["Ctrl+/", "Ctrl+#"], where: "editor", run: () => editorAction("toggleComment") },
        { id: "editor.duplicate-line", title: "Editor: Duplicate Line", keys: ["Shift+Alt+Down"], where: "editor", run: () => editorAction("duplicateLineDown") },
        { id: "editor.duplicate-line-up", title: "Editor: Duplicate Line Above", keys: ["Shift+Alt+Up"], where: "editor", run: () => editorAction("duplicateLineUp") },
        { id: "editor.move-line-up", title: "Editor: Move Line Up", keys: ["Alt+Up"], where: "editor", run: () => editorAction("moveLineUp") },
        { id: "editor.move-line-down", title: "Editor: Move Line Down", keys: ["Alt+Down"], where: "editor", run: () => editorAction("moveLineDown") },
        { id: "editor.delete-line", title: "Editor: Delete Line", keys: ["Ctrl+Shift+K"], where: "editor", run: () => editorAction("deleteLine") },
        { id: "editor.add-selection-to-next-find-match", title: "Editor: Add Selection To Next Find Match", keys: ["Ctrl+D"], where: "editor", run: () => editorAction("addNextOccurrence") },
        { id: "editor.add-cursor-above", title: "Editor: Add Cursor Above", keys: ["Ctrl+Shift+Up"], where: "editor", run: () => editorAction("addCursorAbove") },
        { id: "editor.add-cursor-below", title: "Editor: Add Cursor Below", keys: ["Ctrl+Shift+Down"], where: "editor", run: () => editorAction("addCursorBelow") },
        { id: "editor.select-line", title: "Editor: Select Line", keys: ["Ctrl+L"], where: "editor", run: () => editorAction("selectLine") },
        { id: "editor.select-all", title: "Editor: Select All", keys: ["Ctrl+A"], where: "editor", run: () => editorAction("selectAll") },
        { id: "editor.undo", title: "Editor: Undo", keys: ["Ctrl+Z"], where: "editor", run: () => editorAction("undo") },
        { id: "editor.redo", title: "Editor: Redo", keys: ["Ctrl+Shift+Z", "Ctrl+Y"], where: "editor", run: () => editorAction("redo") },
        { id: "editor.indent-line", title: "Editor: Indent Line", keys: ["Ctrl+]"], where: "editor", run: () => editorAction("indent") },
        { id: "editor.outdent-line", title: "Editor: Outdent Line", keys: ["Ctrl+["], where: "editor", run: () => editorAction("outdent") },
        { id: "view.zoom-in", title: "View: Zoom In", keys: ["Ctrl+=", "Ctrl++"], where: "editor", run: () => editorAction("zoomIn") },
        { id: "view.zoom-out", title: "View: Zoom Out", keys: ["Ctrl+-"], where: "editor", run: () => editorAction("zoomOut") },
        { id: "view.reset-zoom", title: "View: Reset Zoom", keys: ["Ctrl+0"], where: "editor", run: () => editorAction("zoomReset") },
    ]
    Connections { target: KeyMap; function onFailed(message) { Workspace.setNotice(message) } }

    readonly property bool terminalFocused: terminalPanel.terminalFocused
    readonly property bool editorFocused: activeView !== null && activeView.activeFocus
    readonly property bool isMarkdown: activePanel !== null && activePanel.current !== null && activePanel.current.markdown
    readonly property bool taskOver: Workspace.terminals.current !== null && Workspace.terminals.current.taskOver
    function keysWork(c) {
        if (shortcutsPage.open) return false
        if (c.where === "always") return true
        if (settings.open || (c.when !== undefined && !c.when())) return false
        switch (c.where) {
        case "all": return true
        case "editor": return editorFocused
        case "terminal": return terminalFocused
        case "notShell": return !terminalFocused || taskOver
        }
        return !terminalFocused
    }
    function pressed(c) {
        if (c.pressed !== undefined) c.pressed()
        else c.run()
        // What a command does once the palette is gone, with no palette there.
        const then = afterPalette
        afterPalette = null
        if (then) then()
    }
    Repeater {
        model: win.commands
        delegate: Item {
            id: command
            required property var modelData
            Shortcut {
                enabled: win.keysWork(command.modelData)
                sequences: KeyMap.keys[command.modelData.id] || []
                onActivated: win.pressed(command.modelData)
                onActivatedAmbiguously: win.pressed(command.modelData)   // one key press can match two ways of writing it
            }
        }
    }
    function editorAction(name) { if (activeView) { activeView.runAction(name); activeView.forceActiveFocus() } }


    Connections {
        target: Workspace
        function onActiveChanged() { Qt.callLater(win.focusActive) }
        function onGroupsChanged() { win.groupRatios = [1, 1, 1] }
        function onSessionRestored() { win.applySessionUi() }
    }

    // The system's picker answers here; Qt's own dialogs below are for systems without one.
    function pickFolder() { Workspace.picker.open("folder", "Open folder", Workspace.rootPath) }
    function pickFile() { Workspace.picker.open("file", "Open file", Workspace.rootPath) }
    function finishSaveAs(path) {
        const target = saveAsTarget, then = pendingAfterSave
        saveAsTarget = null
        pendingAfterSave = null
        if (path !== "" && target && Workspace.saveFileAs(target, path) && then) then()
    }
    Connections {
        target: Workspace.picker
        function onPicked(kind, path) { win.picked(kind, path) }
        function onCancelled(kind) { if (kind === "save") win.finishSaveAs("") }
        function onUnavailable(kind) {
            ownDialogs.source = "OwnDialogs.qml"
            ownDialogs.item.show(kind, kind === "save" && win.saveAsTarget && !win.saveAsTarget.isUntitled ? win.saveAsTarget.path : "")
        }
    }
    function picked(kind, path) {
        if (kind === "folder") openFolder(path)
        else if (kind === "file") Workspace.openFile(path, false)
        else if (kind === "clone") cloneDialog.setPlace(path)
        else finishSaveAs(path)
    }
    Loader { id: ownDialogs }   // Qt's dialogs, for desktops without a file picker: rarely needed, and slow to load
    Connections {
        target: ownDialogs.item
        function onPicked(kind, path) { win.picked(kind, path) }
        function onCancelled(kind) { if (kind === "save") win.finishSaveAs("") }
    }

    CloneDialog {
        id: cloneDialog
        onCloned: (path) => win.openFolder(path)
        onClosed: Qt.callLater(win.focusActive)
    }
    UnsavedDialog {
        id: unsaved
        property var onSave: null
        property var onDiscard: null
        onSaveRequested: if (onSave) onSave()
        onDiscardRequested: if (onDiscard) onDiscard()
        onCancelled: Qt.callLater(win.focusActive)
    }

    QuickOpen {
        id: quickOpen
        commands: win.commands
        onFileChosen: (path) => Workspace.openFile(path, false)
        onLineChosen: (line, col) => { if (win.activePanel) win.activePanel.showCode(); if (win.activeView) win.activeView.goToPosition(line - 1, col - 1); Qt.callLater(win.focusActive) }
        onMergeChosen: (name) => repo.mergeBranch(name)
        onBranchChosen: (name, create) => { if (create) repo.createBranch(name); else repo.checkout(name) }
        onPlaceChosen: (p) => win.jumpTo(p.path, p.line, p.col, p.severity > 0 ? 0 : p.length)
        onLanguageChosen: (name) => { if (Workspace.currentFile) Workspace.currentFile.setLanguage(name); Qt.callLater(win.focusActive) }
        onClosed: {
            const f = win.afterPalette
            win.afterPalette = null
            Qt.callLater(f || win.focusActive)
        }
    }

    Item {
        anchors.fill: parent
        anchors.margins: Theme.gap
        enabled: !settings.open && !shortcutsPage.open   // nothing behind those pages takes keys

        Sidebar {
            id: sidebar
            anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
            width: win.sidebarShown ? win.sidebarWidth : 0
            opacity: win.sidebarShown ? 1 : 0
            visible: width > 1
            Behavior on width { enabled: !resizeHandle.pressed; NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutCubic } }
            Behavior on opacity { NumberAnimation { duration: Theme.durFast } }
            onOpenRequested: (path, preview) => Workspace.openFile(path, preview)
            onOpenMatch: (path, line, col, length) => win.openAt(path, line, col, length)
            onOpenDiff: (path, staged) => Workspace.openDiff(path, staged)
            onBranchPickerRequested: quickOpen.openBranches()
            onMergePickerRequested: quickOpen.openBranches(true)
            onStashRequested: win.stashChanges()
            onFilesRequested: (title, files) => quickOpen.openOptions(title, files)
            onOpenFolderRequested: win.pickFolder()
            onOpenTerminalAt: (dir) => { win.bottomShown = true; win.bottomView = "terminal"; Workspace.terminals.newTerminal(dir); Qt.callLater(terminalPanel.focusTerminal) }
        }
        MouseArea {
            id: resizeHandle
            visible: win.sidebarShown
            anchors { left: sidebar.right; top: parent.top; bottom: parent.bottom }
            width: Theme.gap
            cursorShape: Qt.SplitHCursor
            property real startX
            property real startW
            onPressed: (m) => { startX = mapToItem(null, m.x, 0).x; startW = win.sidebarWidth }
            onPositionChanged: (m) => {
                if (!pressed) return
                win.sidebarWidth = Math.max(180, Math.min(520, startW + mapToItem(null, m.x, 0).x - startX))
            }
        }

        Item {
            id: editorArea
            anchors { left: sidebar.right; right: parent.right; top: parent.top; bottom: bottomPanel.top
                      leftMargin: win.sidebarShown ? Theme.gap : 0; bottomMargin: win.bottomShown ? Theme.gap : 0 }
            readonly property real totalRatio: {
                let t = 0
                for (let i = 0; i < Workspace.groupCount; ++i) t += win.groupRatios[i]
                return t
            }
            readonly property real usable: width - Theme.gap * (Workspace.groupCount - 1)

            Repeater {
                id: groupRepeater
                model: Workspace.groupsModel
                delegate: GroupPanel {
                    required property int index
                    groupIndex: index
                    y: 0
                    height: editorArea.height
                    width: editorArea.usable * win.groupRatios[index] / editorArea.totalRatio
                    x: {
                        let x = 0
                        for (let i = 0; i < index; ++i) x += editorArea.usable * win.groupRatios[i] / editorArea.totalRatio + Theme.gap
                        return x
                    }
                    onCloseRequested: (g, i) => win.closeTab(g, i)
                    onSplitRequested: Workspace.splitRight()
                    onCommandRequested: (id) => win.commands.find(c => c.id === id).run()
                    onFolderChosen: (path) => win.openFolder(path)
                    onLinkRequested: (kind, target, line) => win.followLink(kind, target, line)
                }
            }
            // Drag handles between groups
            Repeater {
                model: Math.max(0, Workspace.groupCount - 1)
                delegate: MouseArea {
                    required property int index
                    readonly property var leftPanel: groupRepeater.itemAt(index)
                    x: leftPanel ? leftPanel.x + leftPanel.width : 0
                    width: Theme.gap
                    height: editorArea.height
                    cursorShape: Qt.SplitHCursor
                    property real startX
                    property var startRatios
                    onPressed: (m) => { startX = mapToItem(null, m.x, 0).x; startRatios = win.groupRatios.slice() }
                    onPositionChanged: (m) => {
                        if (!pressed) return
                        const dx = mapToItem(null, m.x, 0).x - startX
                        const per = editorArea.totalRatio / editorArea.usable
                        const r = startRatios.slice()
                        const minR = 220 * per
                        const moved = Math.max(minR - r[index], Math.min(r[index + 1] - minR, dx * per))
                        r[index] += moved
                        r[index + 1] -= moved
                        win.groupRatios = r
                    }
                    onDoubleClicked: win.groupRatios = [1, 1, 1]
                }
            }
        }

        Item {
            id: bottomPanel
            anchors { left: editorArea.left; right: parent.right; bottom: statusBar.top; bottomMargin: 6 }
            height: win.bottomShown ? Math.min(win.bottomHeight, parent.height - 160) : 0
            visible: height > 1
            Behavior on height { enabled: !bottomHandle.pressed; NumberAnimation { id: bottomAnim; duration: Theme.durMed; easing.type: Easing.OutCubic } }
            function select(view) {
                if (view === win.bottomView) win.hideBottom()
                else if (view === "problems") win.showProblems()
                else { win.bottomView = view; if (Workspace.terminals.count === 0) Workspace.newTerminal(); Qt.callLater(terminalPanel.focusTerminal) }
            }
            TerminalPanel {
                id: terminalPanel
                anchors.fill: parent
                visible: win.bottomView === "terminal"
                settled: win.bottomShown && !bottomAnim.running
                onHideRequested: win.hideBottom()
                onViewSelected: (v) => bottomPanel.select(v)
                onTaskRequested: win.pickTask()
                onFileRequested: (path, line, col) => win.openFromTerminal(path, line, col)
                Connections {
                    target: Workspace.terminals
                    function onCountChanged() { if (Workspace.terminals.count === 0 && win.bottomShown && win.bottomView === "terminal") win.hideBottom() }
                }
            }
            ProblemsPanel {
                id: problemsPanel
                anchors.fill: parent
                visible: win.bottomView === "problems"
                onHideRequested: win.hideBottom()
                onViewSelected: (v) => bottomPanel.select(v)
                onOpenRequested: (path, line, col) => win.jumpTo(path, line, col, 0)
                onFixRequested: (path, line, col) => { win.jumpTo(path, line, col, 0); Qt.callLater(win.quickFix) }
            }
        }
        MouseArea {
            id: bottomHandle
            visible: win.bottomShown
            anchors { left: bottomPanel.left; right: bottomPanel.right; bottom: bottomPanel.top }
            height: Theme.gap
            cursorShape: Qt.SplitVCursor
            property real startY
            property real startH
            onPressed: (m) => { startY = mapToItem(null, 0, m.y).y; startH = win.bottomHeight }
            onPositionChanged: (m) => {
                if (!pressed) return
                win.bottomHeight = Math.max(120, Math.min(win.height - 220, startH - (mapToItem(null, 0, m.y).y - startY)))
            }
        }

        StatusBar {
            id: statusBar
            anchors { left: editorArea.left; right: parent.right; bottom: parent.bottom }
            height: 28
            view: win.activeView
            file: Workspace.currentFile
            onGoToLineRequested: quickOpen.openWith(":")
            onLanguageRequested: quickOpen.openLanguages()
            onBranchRequested: quickOpen.openBranches()
            onProblemsRequested: win.problemsClicked()
            onIndentRequested: win.pickIndent()
            onSettingsRequested: settings.show()
        }
    }

    SettingsPage {
        id: settings
        anchors.fill: parent
        onClosed: Qt.callLater(win.focusActive)
        onFontPickerRequested: win.pickFont()
        onShortcutsRequested: { hide(); shortcutsPage.show() }
    }
    ShortcutsPage {
        id: shortcutsPage
        anchors.fill: parent
        commands: win.commands
        onClosed: Qt.callLater(win.focusActive)
    }

    Snackbar {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 56
    }

    Component.onCompleted: {
        KeyMap.setCommands(commands.map(c => ({ id: c.id, title: c.title, keys: c.keys, where: c.where })))
        applySessionUi()
        Qt.callLater(focusActive)
        const at = Workspace.startPlace()
        if (at.x > 0) Qt.callLater(() => { if (activeView) activeView.selectRange(at.x - 1, Math.max(0, at.y - 1), 0) })
    }
}
