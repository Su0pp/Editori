import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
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
        Qt.callLater(() => { if (activeView) { activeView.selectRange(line, col, length); activeView.forceActiveFocus() } })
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
        return f && !f.isUntitled && !f.isDiff && activeView ? { path: f.path, line: activeView.caretLine(), col: activeView.caretColumn() } : null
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
    function saveSession() {
        const views = []
        for (let i = 0; i < groupRepeater.count; ++i) views.push(groupRepeater.itemAt(i) ? groupRepeater.itemAt(i).viewStates() : [])
        Workspace.saveSession(views, { sidebarShown: sidebarShown, sidebarWidth: sidebarWidth, terminalHeight: bottomHeight, ratios: groupRatios, recentTasks: Workspace.recentTasks() })
    }
    function applySessionUi() {
        const ui = Workspace.sessionUi()
        if (ui.sidebarShown !== undefined) sidebarShown = ui.sidebarShown
        if (ui.sidebarWidth > 0) sidebarWidth = Math.max(180, Math.min(520, ui.sidebarWidth))
        if (ui.terminalHeight > 0) bottomHeight = ui.terminalHeight
        Workspace.setRecentTasks(ui.recentTasks || [])
        if (ui.ratios && ui.ratios.length === 3 && ui.ratios.every(r => r > 0)) groupRatios = [ui.ratios[0], ui.ratios[1], ui.ratios[2]]
    }
    function openFolder(url) { saveSession(); Workspace.switchFolder(url.toString()) }
    Timer { interval: 20000; repeat: true; running: true; onTriggered: win.saveSession() }   // in case the session ends without a goodbye

    Binding { target: Theme; property: "pal"; value: ColorScheme.colors }
    Binding { target: ColorScheme; property: "mode"; value: Prefs.colorMode }
    Binding { target: ColorScheme; property: "screenName"; value: win.screen ? win.screen.name : "" }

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
        const mods = Workspace.modifiedFiles()
        if (closeConfirmed || mods.length === 0) { saveSession(); return }
        close.accepted = false
        unsaved.fileCount = mods.length
        unsaved.fileName = mods[0].name
        unsaved.onSave = () => saveEverythingThen(() => { closeConfirmed = true; win.close() })
        unsaved.onDiscard = () => { closeConfirmed = true; win.close() }
        unsaved.open()
    }

    // ----- commands (palette + shortcuts) -----
    readonly property var commands: [
        { title: "Go to File…", keys: "Ctrl+P", run: () => quickOpen.openWith("") },
        { title: "Go to Line…", keys: "Ctrl+G", run: () => quickOpen.openWith(":") },
        { title: "Find", keys: "Ctrl+F", run: () => { if (activePanel) activePanel.openFind(false) } },
        { title: "Replace", keys: "Ctrl+H", run: () => { if (activePanel) activePanel.openFind(true) } },
        { title: "Find Next", keys: "F3", run: () => { if (activePanel) activePanel.findNext() } },
        { title: "Find Previous", keys: "Shift+F3", run: () => { if (activePanel) activePanel.findPrevious() } },
        { title: "Search: Find in Files", keys: "Ctrl+Shift+F", run: () => findInFiles() },
        { title: "View: Show Files", keys: "Ctrl+Shift+E", run: () => { win.sidebarShown = true; sidebar.showFiles() } },
        { title: "Terminal: Toggle Terminal", keys: "Ctrl+` / Ctrl+Ö", run: () => toggleTerminal() },
        { title: "Terminal: New Terminal", keys: "Ctrl+Shift+` / Ctrl+Shift+Ö", run: () => newTerminal() },
        { title: "Terminal: Split Terminal", keys: "Ctrl+Shift+5", run: () => splitTerminal() },
        { title: "Terminal: Kill Active Terminal", keys: "", run: () => { const t = Workspace.terminals; if (t.currentIndex >= 0) t.close(t.currentIndex) } },
        { title: "Tasks: Run Task…", keys: "Ctrl+Shift+B", run: () => pickTask() },
        { title: "Tasks: Run Last Task Again", keys: "F5", run: () => runLastTask() },
        { title: "Tasks: Edit Tasks", keys: "", run: () => editTasks() },
        { title: "View: Show Source Control", keys: "Ctrl+Shift+G", run: () => showGit() },
        { title: "Git: Commit", keys: "", run: () => showGit() },
        { title: "Git: Open Changes (current file)", keys: "", run: () => openCurrentChanges() },
        { title: "Git: Stage All Changes", keys: "", run: () => Workspace.git.stageAll() },
        { title: "Git: Unstage All Changes", keys: "", run: () => Workspace.git.unstageAll() },
        { title: "Git: Checkout to… / Create Branch…", keys: "", run: () => quickOpen.openBranches() },
        { title: "Git: Pull", keys: "", run: () => Workspace.git.pull() },
        { title: "Git: Push", keys: "", run: () => Workspace.git.push() },
        { title: "Git: Refresh", keys: "", run: () => Workspace.git.refresh() },
        { title: "Git: Fetch", keys: "", run: () => Workspace.git.fetch() },
        { title: "Git: Merge Branch…", keys: "", run: () => quickOpen.openBranches(true) },
        { title: "Git: Stage Selected Lines", keys: "", run: () => lines("stage") },
        { title: "Git: Unstage Selected Lines", keys: "", run: () => lines("unstage") },
        { title: "Git: Discard Selected Lines", keys: "", run: () => lines("discard") },
        { title: "Git: Amend Last Commit", keys: "", run: () => { showGit(); sidebar.gitPane.amend(Workspace.git) } },
        { title: "Git: Undo Last Commit", keys: "", run: () => { showGit(); sidebar.gitPane.undoCommit(Workspace.git) } },
        { title: "Git: Stash All Changes…", keys: "", run: () => stashChanges() },
        { title: "Git: Show History", keys: "", run: () => showHistory("") },
        { title: "Git: Show File History", keys: "", run: () => { const f = Workspace.currentFile; if (f && !f.isUntitled) showHistory(f.path) } },
        { title: "Git: Show This Line's Commit", keys: "", run: () => showLineCommit() },
        { title: "Git: Go to Next Conflict", keys: "", run: () => nextConflict() },
        { title: "Git: Toggle Who Changed This Line", keys: "", run: () => Prefs.blame = !Prefs.blame },
        { title: "File: New File", keys: "Ctrl+N", run: () => Workspace.newFile() },
        { title: "File: Open Folder…", keys: "Ctrl+O", run: () => pickFolder() },
        { title: "File: Open File…", keys: "Ctrl+Alt+O", run: () => pickFile() },
        { title: "File: New Folder", keys: "", run: () => win.afterPalette = () => { win.sidebarShown = true; sidebar.showFiles(); sidebar.startNew(sidebar.targetDir(), true) } },
        { title: "File: Save", keys: "Ctrl+S", run: () => save(Workspace.currentFile) },
        { title: "File: Save As…", keys: "Ctrl+Shift+S", run: () => saveAs(Workspace.currentFile) },
        { title: "File: Save All", keys: "Ctrl+Alt+S", run: () => Workspace.saveAll() },
        { title: "View: Close Editor", keys: "Ctrl+W", run: () => closeCurrentTab() },
        { title: "View: Split Editor Right", keys: "Ctrl+\\", run: () => Workspace.splitRight() },
        { title: "View: Move Editor into Next Group", keys: "Ctrl+Alt+→", run: () => Workspace.moveTab(1) },
        { title: "View: Move Editor into Previous Group", keys: "Ctrl+Alt+←", run: () => Workspace.moveTab(-1) },
        { title: "View: Focus First Editor Group", keys: "Ctrl+1", run: () => Workspace.focusGroup(0) },
        { title: "View: Focus Second Editor Group", keys: "Ctrl+2", run: () => Workspace.focusGroup(1) },
        { title: "View: Focus Third Editor Group", keys: "Ctrl+3", run: () => Workspace.focusGroup(2) },
        { title: "View: Next Editor", keys: "Ctrl+Tab", run: () => Workspace.cycleTab(1) },
        { title: "View: Previous Editor", keys: "Ctrl+Shift+Tab", run: () => Workspace.cycleTab(-1) },
        { title: "View: Toggle Sidebar", keys: "Ctrl+B", run: () => win.sidebarShown = !win.sidebarShown },
        { title: "View: Toggle Minimap", keys: "", run: () => Prefs.minimap = !Prefs.minimap },
        { title: "Preferences: Open Settings", keys: "Ctrl+,", run: () => settings.show() },
        { title: "Editor: Change Indentation…", keys: "", run: () => pickIndent() },
        { title: "Go to Matching Bracket", keys: "Ctrl+Shift+\\", run: () => editorAction("jumpToBracket") },
        { title: "Quit", keys: "Ctrl+Q", run: () => win.close() },
        { title: "File Tree: Collapse All", keys: "", run: () => Workspace.fileTree.collapseAll() },
        { title: "Change Language Mode", keys: "", run: () => quickOpen.openLanguages() },
        { title: "Go to Definition", keys: "F12 / Ctrl+Click", run: () => Workspace.lang.goToDefinition(Workspace.currentFile) },
        { title: "Find All References", keys: "Shift+F12", run: () => Workspace.lang.findReferences(Workspace.currentFile) },
        { title: "Go Back", keys: "Alt+←", run: () => navigate(true) },
        { title: "Go Forward", keys: "Alt+→", run: () => navigate(false) },
        { title: "Rename Symbol", keys: "F2", run: () => { if (activePanel) activePanel.renameSymbol() } },
        { title: "Format Document or Selection", keys: "Shift+Alt+F", run: () => Workspace.lang.format(Workspace.currentFile) },
        { title: "Quick Fix…", keys: "Ctrl+.", run: () => win.afterPalette = quickFix },
        { title: "Organize Imports", keys: "Shift+Alt+O", run: () => Workspace.lang.sourceAction(Workspace.currentFile, "source.organizeImports") },
        { title: "Fix All in File", keys: "", run: () => Workspace.lang.sourceAction(Workspace.currentFile, "source.fixAll") },
        { title: "Suggest Completions", keys: "Ctrl+Space", run: () => { if (activeView) { activeView.forceActiveFocus(); Workspace.lang.triggerCompletion(Workspace.currentFile) } } },
        { title: "View: Show Problems", keys: "Ctrl+Shift+M", run: () => win.afterPalette = showProblems },
        { title: "Problems: Go to Next", keys: "F8", run: () => goToProblem(1) },
        { title: "Problems: Go to Previous", keys: "Shift+F8", run: () => goToProblem(-1) },
        { title: "Language Server: Restart", keys: "", run: () => Workspace.lang.restart(Workspace.currentFile) },
        { title: "Editor: Toggle Line Comment", keys: "Ctrl+/", run: () => editorAction("toggleComment") },
        { title: "Editor: Duplicate Line", keys: "Shift+Alt+↓", run: () => editorAction("duplicateLineDown") },
        { title: "Editor: Move Line Up", keys: "Alt+↑", run: () => editorAction("moveLineUp") },
        { title: "Editor: Move Line Down", keys: "Alt+↓", run: () => editorAction("moveLineDown") },
        { title: "Editor: Delete Line", keys: "Ctrl+Shift+K", run: () => editorAction("deleteLine") },
        { title: "Editor: Add Selection To Next Find Match", keys: "Ctrl+D", run: () => editorAction("addNextOccurrence") },
        { title: "Editor: Select All", keys: "Ctrl+A", run: () => editorAction("selectAll") },
        { title: "Editor: Undo", keys: "Ctrl+Z", run: () => editorAction("undo") },
        { title: "Editor: Redo", keys: "Ctrl+Shift+Z", run: () => editorAction("redo") },
        { title: "Editor: Indent Line", keys: "Ctrl+]", run: () => editorAction("indent") },
        { title: "Editor: Outdent Line", keys: "Ctrl+[", run: () => editorAction("outdent") },
        { title: "View: Zoom In", keys: "Ctrl+=", run: () => editorAction("zoomIn") },
        { title: "View: Zoom Out", keys: "Ctrl+-", run: () => editorAction("zoomOut") },
        { title: "View: Reset Zoom", keys: "Ctrl+0", run: () => editorAction("zoomReset") },
    ]
    function editorAction(name) { if (activeView) { activeView.runAction(name); activeView.forceActiveFocus() } }

    Shortcut { enabled: !settings.open; sequence: "Ctrl+P"; onActivated: quickOpen.openWith("") }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+Shift+P"; onActivated: quickOpen.openWith(">") }
    Shortcut { enabled: !settings.open; sequence: "F1"; onActivated: quickOpen.openWith(">") }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+G"; onActivated: quickOpen.openWith(":") }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+O"; onActivated: pickFolder() }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+Alt+O"; onActivated: pickFile() }
    Shortcut { sequence: "Ctrl+,"; onActivated: settings.open ? settings.hide() : settings.show() }
    Shortcut { enabled: !settings.open; sequences: ["Ctrl+Shift+\\", "Ctrl+|"]; onActivated: editorAction("jumpToBracket"); onActivatedAmbiguously: editorAction("jumpToBracket") }
    Shortcut { enabled: !settings.open; sequence: "F12"; onActivated: Workspace.lang.goToDefinition(Workspace.currentFile) }
    Shortcut { enabled: !settings.open; sequence: "Shift+F12"; onActivated: Workspace.lang.findReferences(Workspace.currentFile) }
    Shortcut { enabled: !settings.open; sequence: "Alt+Left"; onActivated: navigate(true) }
    Shortcut { enabled: !settings.open; sequence: "Alt+Right"; onActivated: navigate(false) }
    Shortcut { enabled: !settings.open; sequence: "F2"; onActivated: if (activePanel) activePanel.renameSymbol() }
    Shortcut { enabled: !settings.open; sequence: "Shift+Alt+F"; onActivated: Workspace.lang.format(Workspace.currentFile) }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+Shift+M"; onActivated: toggleProblems() }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+."; onActivated: problemsPanel.hasFocus ? problemsPanel.fixCurrent() : quickFix() }
    Shortcut { enabled: !settings.open; sequence: "Shift+Alt+O"; onActivated: Workspace.lang.sourceAction(Workspace.currentFile, "source.organizeImports") }
    Shortcut { enabled: !settings.open; sequence: "F8"; onActivated: goToProblem(1) }
    Shortcut { enabled: !settings.open; sequence: "Shift+F8"; onActivated: goToProblem(-1) }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+Shift+G"; onActivated: showGit() }
    Shortcut { enabled: !settings.open; sequences: ["Ctrl+`", "Ctrl+Ö"]; onActivated: toggleTerminal() }
    Shortcut { enabled: !settings.open; sequences: ["Ctrl+Shift+`", "Ctrl+~", "Ctrl+Shift+Ö"]; onActivated: newTerminal(); onActivatedAmbiguously: newTerminal() }
    // One key press can match both ways of writing it, which Qt calls ambiguous.
    Shortcut { enabled: !settings.open; sequences: ["Ctrl+Shift+5", "Ctrl+%"]; onActivated: splitTerminal(); onActivatedAmbiguously: splitTerminal() }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+Shift+B"; onActivated: pickTask() }
    Shortcut { enabled: !settings.open; sequence: "F5"; onActivated: runLastTask() }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+F"; onActivated: if (activePanel) activePanel.openFind(false) }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+H"; onActivated: if (activePanel) activePanel.openFind(true) }
    Shortcut { enabled: !settings.open; sequence: "F3"; onActivated: if (activePanel) activePanel.findNext() }
    Shortcut { enabled: !settings.open; sequence: "Shift+F3"; onActivated: if (activePanel) activePanel.findPrevious() }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+Shift+F"; onActivated: findInFiles() }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+Shift+E"; onActivated: { win.sidebarShown = true; sidebar.showFiles() } }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+N"; onActivated: Workspace.newFile() }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+S"; onActivated: save(Workspace.currentFile) }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+Shift+S"; onActivated: saveAs(Workspace.currentFile) }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+Alt+S"; onActivated: Workspace.saveAll() }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+W"; onActivated: closeCurrentTab() }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+B"; onActivated: win.sidebarShown = !win.sidebarShown }
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.close() }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+\\"; onActivated: Workspace.splitRight() }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+Tab"; onActivated: Workspace.cycleTab(1) }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+Shift+Tab"; onActivated: Workspace.cycleTab(-1) }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+PgDown"; onActivated: Workspace.cycleTab(1) }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+PgUp"; onActivated: Workspace.cycleTab(-1) }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+Alt+Right"; onActivated: Workspace.moveTab(1) }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+Alt+Left"; onActivated: Workspace.moveTab(-1) }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+1"; onActivated: Workspace.focusGroup(0) }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+2"; onActivated: Workspace.focusGroup(1) }
    Shortcut { enabled: !settings.open; sequence: "Ctrl+3"; onActivated: Workspace.focusGroup(2) }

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
        function onPicked(kind, path) {
            if (kind === "folder") win.openFolder(path)
            else if (kind === "file") Workspace.openFile(path, false)
            else win.finishSaveAs(path)
        }
        function onCancelled(kind) { if (kind === "save") win.finishSaveAs("") }
        function onUnavailable(kind) {
            if (kind === "folder") folderDialog.open()
            else if (kind === "file") openDialog.open()
            else {
                saveDialog.currentFile = win.saveAsTarget && !win.saveAsTarget.isUntitled ? "file://" + win.saveAsTarget.path : ""
                saveDialog.open()
            }
        }
    }
    FileDialog {
        id: openDialog
        title: "Open file"
        currentFolder: Workspace.rootPath !== "" ? "file://" + Workspace.rootPath : ""
        onAccepted: Workspace.openFile(selectedFile.toString(), false)
    }
    FolderDialog {
        id: folderDialog
        title: "Open folder"
        onAccepted: win.openFolder(selectedFolder)
    }
    FileDialog {
        id: saveDialog
        title: "Save as"
        fileMode: FileDialog.SaveFile
        currentFolder: Workspace.rootPath !== "" ? "file://" + Workspace.rootPath : ""
        onAccepted: win.finishSaveAs(selectedFile.toString())
        onRejected: win.finishSaveAs("")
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
        onLineChosen: (line, col) => { if (win.activeView) win.activeView.goToPosition(line - 1, col - 1); Qt.callLater(win.focusActive) }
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
        enabled: !settings.open   // nothing behind the settings page takes keys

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
    }

    Snackbar {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 56
    }

    Component.onCompleted: { applySessionUi(); Qt.callLater(focusActive) }
}
