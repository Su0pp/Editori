#include "workspace.h"
#include <cerrno>
#include <csignal>
#include <QDateTime>
#include <QSysInfo>
#include "snippet.h"
#include "tokyotheme.h"
#include "document.h"
#include "editorgroup.h"
#include "fileindex.h"
#include "fuzzy.h"
#include "projectsearch.h"
#include "terminallist.h"
#include "gitrepo.h"
#include "gitrepos.h"
#include "gitblame.h"
#include "gitlog.h"
#include "textsearch.h"
#include "gitparts.h"
#include "conflicts.h"
#include "prefs.h"
#include "filepicker.h"
#include "gitclone.h"
#include "colorscheme.h"
#include "shellstate.h"
#include "languageservice.h"
#include "gitgutter.h"
#include "diffinfo.h"
#include <QPointer>
#include "highlighter.h"
#include "openfile.h"
#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/Repository>
#include <QCryptographicHash>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QUrl>
#include <memory>
#include <filesystem>
#ifdef __GLIBC__
#include <malloc.h>
#endif

Workspace::Workspace(QObject *parent)
    : QObject(parent), m_picker(new FilePicker(this)), m_cloner(new GitClone(this)), m_prefs(new Prefs(this)), m_colors(new ColorScheme(this)), m_tree(new FileTreeModel(this)), m_index(new FileIndex(this)),
      m_search(new ProjectSearch(this)), m_terminals(new TerminalList(this)), m_repos(new GitRepos(this)),
      m_blame(new GitBlame(this)), m_gitLog(new GitLog(this)),
      m_lang(new LanguageService([this] { return m_files; }, this)),
      m_groupModel(new GroupListModel(&m_groups, this))
{
#ifdef __GLIBC__
    m_trim.setSingleShot(true);
    m_trim.setInterval(3000);
    connect(&m_trim, &QTimer::timeout, this, [] { ::malloc_trim(0); });
#endif
    connect(m_colors, &ColorScheme::colorsChanged, this, [this] {
        const QVariantMap c = m_colors->colors();
        TokyoTheme::setColors(c);
        QVector<QColor> term;
        for (int i = 0; i < 16; ++i) term << c.value(QStringLiteral("term%1").arg(i)).value<QColor>();
        term << c.value(QStringLiteral("text")).value<QColor>() << c.value(QStringLiteral("bg")).value<QColor>();
        m_terminals->setColors(term);
    });
    connect(m_prefs, &Prefs::indentChanged, this, [this] { for (OpenFile *f : m_files) if (!f->isDiff()) f->applyIndent(m_prefs->indent()); });
    connect(m_prefs, &Prefs::autoCloseChanged, this, [this] { for (OpenFile *f : m_files) f->doc()->setAutoClosing(m_prefs->autoClose()); });
    connect(m_prefs, &Prefs::languageServersChanged, this, [this] { m_lang->setEnabled(m_prefs->languageServers()); });
    connect(m_prefs, &Prefs::terminalShellChanged, this, [this] { m_terminals->setShell(m_prefs->terminalShell()); });
    m_terminals->setResolver([this](const QString &path, bool precise) { return findNamedFile(path, precise); });
    connect(m_terminals, &TerminalList::taskEnded, this, &Workspace::refreshFromDisk);   // it may have changed files
    m_snippets = new Snippets(this);
    connect(m_snippets, &Snippets::failed, this, &Workspace::setNotice);
    const auto useSnippets = [this] { m_lang->setSnippets(m_prefs->snippets() ? m_snippets : nullptr); };
    connect(m_prefs, &Prefs::snippetsChanged, this, useSnippets);
    useSnippets();
    m_lang->setEnabled(m_prefs->languageServers());
    m_terminals->setShell(m_prefs->terminalShell());
    connect(this, &Workspace::activeChanged, this, [this] { m_lang->setActiveFile(currentFile()); });
    connect(m_lang, &LanguageService::notice, this, &Workspace::setNotice);
    m_search->setOpenFiles([this] { return m_files; });
    connect(m_tree, &FileTreeModel::rootPathChanged, this, &Workspace::rootChanged);
    connect(m_tree, &FileTreeModel::rootPathChanged, this, [this] {
        m_index->setRoot(rootPath());
        m_search->setRoot(rootPath());
        m_repos->setRoot(rootPath());
        m_lang->setRoot(rootPath());
        m_snippets->setRoot(rootPath());
        m_tasks.clear();
        m_recentTasks.clear();
    });
    // Index or HEAD moved (stage, commit, checkout...): re-read every gutter base and diff of that repository.
    connect(m_repos, &GitRepos::indexChanged, this, [this](GitRepo *repo) {
        for (OpenFile *f : m_files) {
            GitRepo *of = m_repos->repoFor(f->isDiff() ? f->diffSource() : f->path());
            if (of && of != repo) continue;
            if (f->isDiff()) refreshDiff(f);
            else updateGutter(f);
        }
        m_blame->reload();
    });
    // Any other refresh can only change the working tree side of unstaged diffs.
    connect(m_repos, &GitRepos::statusChanged, this, [this] {
        m_lang->checkFiles();   // a commit, checkout or pull may have come from a terminal
        for (OpenFile *f : m_files)
            if (f->diffKind() == QLatin1String("working")) refreshDiff(f);
    });
    connect(m_repos, &GitRepos::currentChanged, this, [this] { m_gitLog->setRepo(m_repos->current()); emit gitChanged(); });
    connect(m_repos, &GitRepos::listChanged, this, [this] {
        for (OpenFile *f : m_files) if (!f->isDiff()) updateGutter(f);   // may belong to another one now
        OpenFile *f = currentFile();
        m_blame->setFile(f, f ? m_repos->repoFor(f->path()) : nullptr);
    });
    m_gitLog->setRepo(m_repos->current());
    // The git view follows the file being looked at.
    connect(this, &Workspace::activeChanged, this, [this, last = QString()]() mutable {
        OpenFile *f = currentFile();
        const QString path = !f ? QString() : f->isDiff() ? f->diffSource() : f->path();
        GitRepo *repo = path.isEmpty() ? nullptr : m_repos->repoFor(path);
        m_blame->setFile(f, repo);
        if (path == last) return;
        last = path;
        if (repo) m_repos->select(repo);
    });
    m_blame->setEnabled(m_prefs->blame());
    connect(m_prefs, &Prefs::blameChanged, this, [this] { m_blame->setEnabled(m_prefs->blame()); });
    createGroup(0);
}

Workspace::~Workspace() = default;

QString Workspace::rootName() const { return rootPath().isEmpty() ? QString() : QFileInfo(rootPath()).fileName(); }

QVariantList Workspace::groupsVariant() const
{
    QVariantList l;
    for (EditorGroup *g : m_groups) l << QVariant::fromValue<QObject *>(g);
    return l;
}

QObject *Workspace::fileIndex() const { return m_index; }
QObject *Workspace::groupsModel() const { return m_groupModel; }
QObject *Workspace::projectSearch() const { return m_search; }
QObject *Workspace::terminals() const { return m_terminals; }
QObject *Workspace::git() const { return m_repos->current(); }
QObject *Workspace::repos() const { return m_repos; }
QObject *Workspace::blame() const { return m_blame; }
QObject *Workspace::gitLog() const { return m_gitLog; }
QObject *Workspace::lang() const { return m_lang; }
QObject *Workspace::cloner() const { return m_cloner; }
QObject *Workspace::picker() const { return m_picker; }

void Workspace::updateGutter(OpenFile *f)
{
    GitRepo *repo = f->isUntitled() || f->isImage() || QFileInfo(f->path()).isSymLink() ? nullptr : m_repos->repoFor(f->path());
    const QString rel = repo ? repo->relativePath(f->path()) : QString();
    if (!repo || repo->fileStatus(rel) == QLatin1String("U")) {
        f->gutter()->setBase(QString(), false);
        return;
    }
    QPointer<OpenFile> guard(f);
    repo->readBlob(QStringLiteral(":0:") + rel, [guard](bool ok, const QByteArray &data) {
        if (guard) guard->gutter()->setBase(ok ? QString::fromUtf8(data) : QString(), ok);
    });
}

bool Workspace::openDiff(const QString &pathOrUrl, bool staged)
{
    const QString path = toLocalPath(pathOrUrl);
    if (!m_repos->repoFor(path)) return false;
    if (QFileInfo(path).isDir()) {   // a submodule: the change is which commit it's at
        setNotice(tr("%1 is a repository of its own, now at another commit.").arg(QFileInfo(path).fileName()));
        return true;
    }
    if (OpenFile::isImagePath(path)) {   // no line diff for pictures: just show it
        if (QFileInfo::exists(path)) openFile(path, true);
        else setNotice(tr("%1 was deleted.").arg(QFileInfo(path).fileName()));
        return true;
    }
    OpenFile *f = nullptr;
    for (OpenFile *o : m_files) if (o->isDiff() && o->diffSource() == path && o->diffKind() == QLatin1String(staged ? "staged" : "working")) f = o;
    EditorGroup *g = activeGroup();
    if (!f) {
        f = new OpenFile(this);
        f->makeDiff(path, staged);
        m_files.append(f);
    }
    const int existing = g->indexOf(f);
    if (existing >= 0) g->setCurrentIndex(existing);
    else g->insertTab(g->currentIndex() + 1, f, false);
    refreshDiff(f);
    emit activeChanged();
    return true;
}

bool Workspace::openCommitDiff(QObject *repoObject, const QString &oid, const QString &rel, const QString &orig)
{
    auto *repo = qobject_cast<GitRepo *>(repoObject);
    if (!repo || !repo->isRepo()) return false;
    const QString path = repo->shownRoot() + QLatin1Char('/') + rel;
    const QString newSpec = oid + QLatin1Char(':') + rel;
    EditorGroup *g = activeGroup();
    OpenFile *f = nullptr;
    for (OpenFile *o : m_files) if (o->isDiff() && o->newSpec() == newSpec && o->diffSource() == path) f = o;
    const bool fresh = !f;
    if (fresh) {
        f = new OpenFile(this);
        f->makeCommitDiff(path, oid.left(7), oid + QStringLiteral("^:") + (orig.isEmpty() ? rel : orig), newSpec);
        m_files.append(f);
    }
    const int existing = g->indexOf(f);
    if (existing >= 0) g->setCurrentIndex(existing);
    else {
        // Looking through commits reuses one tab, like clicking through files does.
        const int old = g->previewIndex();
        OpenFile *was = old >= 0 && g->fileAt(old)->isDiff() ? g->fileAt(old) : nullptr;
        g->insertTab(was ? old + 1 : g->currentIndex() + 1, f, true);
        if (was) {
            g->removeTab(old);
            g->setCurrentIndex(old);
            release(was);
        }
    }
    if (fresh) refreshDiff(f);
    emit activeChanged();
    return true;
}

void Workspace::refreshDiff(OpenFile *f)
{
    GitRepo *repo = m_repos->repoFor(f->diffSource());
    if (!repo) return;
    const QString rel = repo->relativePath(f->diffSource());
    const QString kind = f->diffKind();
    QPointer<OpenFile> guard(f);
    const QString baseSpec = kind == QLatin1String("commit") ? f->oldSpec() : (kind == QLatin1String("staged") ? QStringLiteral("HEAD:") : QStringLiteral(":0:")) + rel;
    repo->readBlob(baseSpec, [this, guard, rel, kind, repo = QPointer<GitRepo>(repo)](bool, const QByteArray &base) {
        if (!guard || !repo) return;
        auto finish = [guard, base](const QByteArray &now) {
            if (!guard) return;
            if (base.left(8192).contains('\0') || now.left(8192).contains('\0')) {
                guard->setDiffSides({}, {});
                guard->setDiff(InlineDiff{{tr("Binary file")}, {DiffLineKind::Separator}, {0}, {0}});
                return;
            }
            const QStringList a = GitParts::textLines(QString::fromUtf8(base)), b = GitParts::textLines(QString::fromUtf8(now));
            guard->setDiffSides(a, b);
            guard->setDiff(buildInlineDiff(a, b));
        };
        if (kind != QLatin1String("working")) {
            repo->readBlob(kind == QLatin1String("commit") ? guard->newSpec() : QStringLiteral(":0:") + rel, [finish](bool, const QByteArray &now) { finish(now); });
            return;
        }
        for (OpenFile *o : m_files)  // working tree: use the editor buffer when the file is open
            if (!o->isDiff() && !QFileInfo(o->path()).isSymLink() && o->path() == guard->diffSource()) { finish(o->fileBytes()); return; }
        if (QFileInfo(guard->diffSource()).isSymLink()) {   // git keeps where it points, not what's there
            std::error_code ec;
            finish(QByteArray::fromStdString(std::filesystem::read_symlink(guard->diffSource().toStdString(), ec).string()));
            return;
        }
        QFile file(guard->diffSource());
        finish(file.open(QIODevice::ReadOnly) && file.size() < 5 * 1024 * 1024 ? file.readAll() : QByteArray());
    });
}

bool Workspace::markResolved(const QString &path, bool anyway)
{
    GitRepo *repo = m_repos->repoFor(path);
    if (!repo) return true;
    OpenFile *open = nullptr;
    for (OpenFile *o : std::as_const(m_files)) if (!o->isDiff() && o->path() == path) open = o;
    if (!anyway) {
        QStringList lines;
        if (open) lines = open->doc()->buffer().lines();
        else if (QFile f(path); f.open(QIODevice::ReadOnly)) lines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'));
        if (Conflicts::hasLeftovers(lines)) return false;
    }
    if (open && open->isModified() && !saveFile(open)) return true;   // says why itself
    repo->stage({repo->relativePath(path)});
    return true;
}

void Workspace::takeSide(QObject *repoObject, const QString &rel, bool ours)
{
    auto *repo = qobject_cast<GitRepo *>(repoObject);
    if (!repo) return;
    const QString path = repo->shownRoot() + QLatin1Char('/') + rel;
    // Counted as saved, its tab picks up the chosen version from disk like any outside change.
    for (OpenFile *o : std::as_const(m_files)) if (!o->isDiff() && o->path() == path && o->isModified()) o->doc()->markSaved();
    repo->takeSide(rel, ours);
}

QVariant Workspace::pickPart(QObject *obj, int from, int to, bool whole)
{
    auto *f = qobject_cast<OpenFile *>(obj);
    if (!f || f->isImage() || f->diffKind() == QLatin1String("commit")) return {};
    GitParts::Part part;
    part.path = f->isDiff() ? f->diffSource() : f->path();
    part.staged = f->diffKind() == QLatin1String("staged");
    GitRepo *repo = part.path.isEmpty() ? nullptr : m_repos->repoFor(part.path);
    if (!repo) { setNotice(tr("This file isn't inside a git repository.")); return {}; }
    if (repo->fileStatus(repo->relativePath(part.path)) == QLatin1String("C")) { setNotice(tr("Resolve this file's conflicts first.")); return {}; }
    if (!part.staged && QFileInfo(part.path).isSymLink()) { setNotice(tr("This is a link to another file. Stage or discard it as a whole.")); return {}; }
    if (from > to) qSwap(from, to);
    if (f->isDiff()) {
        const auto *info = qobject_cast<DiffInfo *>(f->diffInfoObject());
        part.oldLines = f->diffOld();
        part.newLines = f->diffNew();
        if (whole) {
            while (info->isChange(from) && info->isChange(from - 1)) --from;
            while (info->isChange(to) && info->isChange(to + 1)) ++to;
        }
        for (int row = from; row <= to; ++row) {
            if (info->kindAt(row) == DiffLineKind::Added) part.sel.added.insert(info->newNumberAt(row) - 1);
            else if (info->kindAt(row) == DiffLineKind::Removed) part.sel.removed.insert(info->oldNumberAt(row) - 1);
        }
    } else {
        if (!f->gutter()->hasBase() && repo->fileStatus(repo->relativePath(part.path)) != QLatin1String("U")) {
            setNotice(tr("Git is still reading this file. Try again in a moment."));
            return {};
        }
        part.oldLines = GitParts::textLines(f->gutter()->base().join(QLatin1Char('\n')));
        part.newLines = GitParts::textLines(f->doc()->text());
        part.sel = GitParts::pickInNew(diffLines(part.oldLines, part.newLines), from, to, whole);
    }
    if (part.sel.isEmpty()) { setNotice(f->isDiff() ? tr("Select some changed lines first.") : tr("There's no unstaged change here.")); return {}; }
    return QVariant::fromValue(part);
}

void Workspace::changePart(const QString &action, const QVariant &picked)
{
    if (!picked.canConvert<GitParts::Part>()) return;
    const auto part = picked.value<GitParts::Part>();
    const QString path = part.path;
    GitRepo *repo = m_repos->repoFor(path);
    if (!repo) return;
    const QString rel = repo->relativePath(path);
    // Line numbers only mean something in the very texts they were picked from.
    const GitRepo::Pick pick = [part](const QStringList &a, const QStringList &b, GitParts::Selection *out) {
        *out = part.sel;
        return a == part.oldLines && b == part.newLines;
    };
    if (action == QLatin1String("unstage")) {
        if (part.staged) repo->unstagePart(rel, pick);
        return;
    }
    if (part.staged) return;
    auto openTab = [this, path]() -> OpenFile * {
        for (OpenFile *o : std::as_const(m_files)) if (!o->isDiff() && o->path() == path) return o;
        return nullptr;
    };
    if (action == QLatin1String("stage")) {
        OpenFile *open = openTab();
        const QFileInfo fi(path);
        if (!fi.exists() && !open && part.all()) { repo->stage({rel}); return; }   // stages that it's gone, not an empty file
        QByteArray text;
        if (open) text = open->fileBytes();   // what the diff shows, saved or not
        else if (QFile file(path); file.open(QIODevice::ReadOnly)) text = file.readAll();
        repo->stagePart(rel, text, fi.isExecutable(), pick);
        return;
    }
    if (action != QLatin1String("discard")) return;
    // Put the staged version of those lines back.
    QPointer<Workspace> self(this);
    repo->readForDiscard(rel, [self, path, part, openTab](const QByteArray &index) {
        if (!self) return;
        OpenFile *target = openTab();
        const QFileInfo fi(path);
        if (!target && !fi.exists()) { self->setNotice(tr("The file was deleted. Discard the whole change to bring it back.")); return; }
        if (fi.isSymLink()) return;
        QByteArray disk;
        if (!target) {
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)) { self->setNotice(tr("Couldn't open %1: %2").arg(fi.fileName(), file.errorString())); return; }
            disk = file.readAll();
        }
        const QStringList a = GitParts::textLines(QString::fromUtf8(index)), b = GitParts::textLines(target ? target->doc()->text() : QString::fromUtf8(disk));
        if (a != part.oldLines || b != part.newLines) {
            self->setNotice(tr("The file has changed in the meantime. Look at the updated changes and try again."));
            self->refreshFromDisk();
            return;
        }
        if (!target) {
            // Not open: straight on its bytes, so nothing but those lines is touched.
            const int crlf = disk.count("\r\n"), all = disk.count('\n');
            QByteArray old = index;
            if (crlf * 2 > all && !old.contains('\r')) old.replace("\n", "\r\n");
            QSaveFile out(path);
            const QByteArray text = GitParts::composeBytes(old, disk, part.sel, true, crlf > 0 && crlf < all);
            if (!out.open(QIODevice::WriteOnly) || out.write(text) != text.size() || !out.commit()) self->setNotice(tr("Couldn't save %1: %2").arg(fi.fileName(), out.errorString()));
        } else {
            QStringList result;
            for (const auto &l : GitParts::compose(diffLines(a, b), a.size(), b.size(), part.sel, true)) result << (l.first ? b.at(l.second) : a.at(l.second));
            // Only the lines that differ are replaced, so the caret and the undo history stay useful.
            const QStringList lines = target->doc()->buffer().lines();
            if (lines.size() > b.size()) result << QString();   // the line break at the end
            QVector<TextRange> ranges;
            QStringList texts;
            for (const DiffHunk &h : diffLines(lines, result)) {
                const bool atEnd = h.aStart + h.aCount >= lines.size();
                QString text = result.mid(h.bStart, h.bCount).join(QLatin1Char('\n'));
                TextPos start{h.aStart, 0}, end{h.aStart + h.aCount, 0};
                if (atEnd) {
                    end = {int(lines.size()) - 1, int(lines.last().size())};
                    if (h.aStart > 0) { start = {h.aStart - 1, int(lines.at(h.aStart - 1).size())}; if (h.bCount > 0) text.prepend(QLatin1Char('\n')); }
                } else if (h.bCount > 0) text += QLatin1Char('\n');
                ranges << TextRange{start, end};
                texts << text;
            }
            const bool clean = !target->isModified();
            QString error;
            target->doc()->replaceRanges(ranges, texts);
            if (clean && !target->save(&error)) self->setNotice(error);
        }
        self->m_repos->refreshAll();
        for (OpenFile *o : std::as_const(self->m_files)) if (o->diffSource() == path && o->diffKind() == QLatin1String("working")) self->refreshDiff(o);
    });
}

void Workspace::watchFile(OpenFile *f)
{
    connect(f, &OpenFile::saved, this, [this, f] { if (GitRepo *r = m_repos->repoFor(f->path())) r->refresh(); });
    updateGutter(f);
}

// ---------- tasks ----------

QVariantList Workspace::tasks(int line)
{
    Tasks::Context ctx;
    ctx.root = rootPath();
    ctx.line = qMax(1, line);
    OpenFile *f = currentFile();
    if (f && !f->isUntitled() && !f->isDiff()) ctx.file = f->path();
    m_tasks.clear();
    const Tasks::Task own = Tasks::forFile(ctx);
    if (!own.id.isEmpty()) m_tasks << own;
    QStringList dirs;
    if (!ctx.root.isEmpty()) dirs << ctx.root;
    for (GitRepo *r : m_repos->all())
        if (r->isRepo() && r->root().startsWith(ctx.root + QLatin1Char('/')) && !dirs.contains(r->root()) && dirs.size() < 30) dirs << r->root();
    QString error;
    for (const QString &dir : std::as_const(dirs)) m_tasks << Tasks::find(dir, ctx, &error);
    if (!error.isEmpty()) setNotice(error);
    std::stable_sort(m_tasks.begin(), m_tasks.end(), [this](const Tasks::Task &a, const Tasks::Task &b) {
        const auto rank = [this](const Tasks::Task &t) { const int i = m_recentTasks.indexOf(t.id); return i < 0 ? int(m_recentTasks.size()) : i; };
        return rank(a) < rank(b);
    });
    QVariantList out;
    for (const Tasks::Task &t : std::as_const(m_tasks)) {
        const QString where = t.dir == ctx.root || t.id.startsWith(QLatin1String("file\n")) ? QString() : relativePath(t.dir);
        out << QVariantMap{{QStringLiteral("id"), t.id}, {QStringLiteral("name"), t.name}, {QStringLiteral("command"), t.shown},
                           {QStringLiteral("where"), where}, {QStringLiteral("problem"), t.problem}};
    }
    return out;
}

QString Workspace::lastTask(int line)
{
    if (m_recentTasks.isEmpty()) return {};
    tasks(line);
    const QString id = m_recentTasks.first();
    for (const Tasks::Task &t : std::as_const(m_tasks)) if (t.id == id) return id;
    if (id.startsWith(QLatin1String("file\n"))) {   // that file again, whichever is open now
        const Tasks::Task t = Tasks::forFile({rootPath(), id.mid(5), 1});
        if (t.id == id && QFileInfo(id.mid(5)).isFile()) { m_tasks << t; return id; }
    }
    return {};
}

bool Workspace::runTask(const QString &id)
{
    const auto it = std::find_if(m_tasks.cbegin(), m_tasks.cend(), [&](const Tasks::Task &t) { return t.id == id; });
    if (it == m_tasks.cend()) return false;
    const Tasks::Task t = *it;
    if (!t.problem.isEmpty()) { setNotice(tr("Can't run \"%1\": %2.").arg(t.name, t.problem)); return false; }
    if (m_prefs->saveBeforeTask()) {
        for (OpenFile *f : std::as_const(m_files))   // nobody pressed save, so don't write over someone else's changes
            if (f->isModified() && !f->isUntitled() && !f->isDiff() && f->differsOnDisk()) {
                setNotice(tr("Not run: %1 also changed on disk. Save it yourself to overwrite that, or close it.").arg(f->name()));
                return false;
            }
        if (!saveAll()) return false;   // says why
    }
    m_recentTasks.removeAll(t.id);
    m_recentTasks.prepend(t.id);
    if (m_recentTasks.size() > 20) m_recentTasks.removeLast();
    m_terminals->runTask(t.slot, {t.name, t.command, t.shown, t.dir, t.env});
    return true;
}

bool Workspace::editTasks()
{
    if (rootPath().isEmpty()) { setNotice(tr("Open a folder first: its tasks are kept in it.")); return false; }
    const QString path = rootPath() + QStringLiteral("/.editori/tasks.json");
    if (!QFileInfo::exists(path)) {
        static const char example[] =
            "{\n"
            "  // Tasks for this folder. Run them with Ctrl+Shift+B, and the last one again with F5.\n"
            "  // \"dir\" (optional) is where the command runs, starting from this folder.\n"
            "  // The command can use ${file}, ${relativeFile}, ${fileDirname}, ${fileBasename}, ${lineNumber} and ${workspaceFolder}.\n"
            "  \"tasks\": [\n"
            "    { \"name\": \"Hello\", \"command\": \"echo Hello from $PWD\" },\n"
            "    // { \"name\": \"Start\", \"command\": \"./run.sh ${file}\", \"dir\": \"scripts\", \"env\": { \"DEBUG\": \"1\" } }\n"
            "  ]\n"
            "}\n";
        QFile f(path);
        if (!QDir().mkpath(QFileInfo(path).path()) || !f.open(QIODevice::WriteOnly | QIODevice::NewOnly)
            || f.write(example, sizeof example - 1) != qint64(sizeof example - 1)) {
            setNotice(tr("Couldn't write %1.").arg(relativePath(path)));
            return false;
        }
        f.close();
        m_tree->refresh(rootPath());
        diskChanged();
    }
    return openFile(path);
}

// ---------- snippets ----------

QVariantList Workspace::snippetList()
{
    QVariantList out;
    m_listed.clear();
    OpenFile *f = currentFile();
    if (!f || f->isDiff() || f->isImage()) return out;
    m_listed = m_snippets->forFile(f);
    for (const Snippets::Entry &e : std::as_const(m_listed))
        out << QVariantMap{{QStringLiteral("name"), e.name}, {QStringLiteral("prefix"), e.prefix}, {QStringLiteral("detail"), e.detail}};
    return out;
}

bool Workspace::insertSnippet(int index)
{
    OpenFile *f = currentFile();
    if (!f || f->doc()->isReadOnly() || index < 0 || index >= m_listed.size()) return false;
    const Cursor c = f->doc()->primary();
    f->doc()->snippetRun()->insert(c.start(), c.end(), Snippet::parse(m_listed.at(index).body, Snippets::variables(f, rootPath())));
    return true;
}

static QString snippetFile(const OpenFile *f, bool all)
{
    if (all || !f) return Snippets::userDir() + QStringLiteral("/global.code-snippets");
    const QStringList l = Snippets::languagesOf(f);
    QString name = l.isEmpty() ? QStringLiteral("plain text") : l.first();
    return Snippets::userDir() + QLatin1Char('/') + name + QStringLiteral(".json");
}

bool Workspace::editSnippets(bool allLanguages)
{
    OpenFile *f = currentFile();
    if (!allLanguages && (!f || f->isDiff() || f->isImage())) { setNotice(tr("Open a file first: these are the snippets for its language.")); return false; }
    const QString path = snippetFile(f, allLanguages);
    if (!QFileInfo::exists(path)) {
        QByteArray text =
            "{\n"
            "\t// Type a snippet's prefix and pick it from the list. Tab goes to the next place to fill in:\n"
            "\t// $1, $2, ${3:with a default}, and $0 at the end. The same number twice is written at once.\n"
            "\t// $TM_FILENAME, $CURRENT_YEAR, $CLIPBOARD and the rest of VS Code's variables work too.\n";
        if (allLanguages) text += "\t// These are for every language. \"scope\": \"python,cpp\" limits one to some.\n";
        text += "\t\"Example\": {\n\t\t\"prefix\": \"example\",\n\t\t\"body\": [\n\t\t\t\"Hello ${1:name},\",\n\t\t\t\"$0\"\n\t\t],\n"
                "\t\t\"description\": \"An example to change or remove\"\n\t}\n}\n";
        QDir().mkpath(QFileInfo(path).path());
        QFile out(path);
        if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly) || out.write(text) != text.size()) { setNotice(tr("Couldn't write %1.").arg(path)); return false; }
    }
    return openFile(path);
}

bool Workspace::saveSnippet(const QString &prefix)
{
    OpenFile *f = currentFile();
    if (!f || f->isDiff() || f->isImage()) return false;
    const Cursor c = f->doc()->primary();
    if (!c.hasSelection()) { setNotice(tr("Select the text for the snippet first.")); return false; }
    const QString word = prefix.trimmed();
    if (word.isEmpty()) { setNotice(tr("A snippet needs a word to type for it.")); return false; }
    if (!std::all_of(word.cbegin(), word.cend(), [](QChar x) { return Document::isWordChar(x); })) {   // it would never be offered
        setNotice(tr("Use one word of letters, digits and _ for a snippet."));
        return false;
    }
    // Without the indentation all its lines share, and tabs for the rest, which follow each file's own.
    QStringList lines = f->doc()->buffer().text(c.start(), c.end()).split(QLatin1Char('\n'));
    const QString lead = f->doc()->line(c.start().line).left(c.start().col);
    if (lead.trimmed().isEmpty()) lines[0].prepend(lead);
    while (lines.size() > 1 && lines.last().trimmed().isEmpty()) lines.removeLast();
    const int width = f->doc()->tabWidth();
    const auto indentOf = [width](const QString &l, int *chars) {
        int cols = 0, i = 0;
        for (; i < l.size() && (l.at(i) == QLatin1Char(' ') || l.at(i) == QLatin1Char('\t')); ++i)
            cols += l.at(i) == QLatin1Char('\t') ? width - cols % width : 1;
        *chars = i;
        return cols;
    };
    int least = INT_MAX, chars = 0;
    for (const QString &l : std::as_const(lines)) if (!l.trimmed().isEmpty()) least = qMin(least, indentOf(l, &chars));
    for (QString &l : lines) {
        if (l.trimmed().isEmpty()) { l.clear(); continue; }
        const int cols = indentOf(l, &chars) - least;
        l = QString(cols / width, QLatin1Char('\t')) + QString(cols % width, QLatin1Char(' ')) + Snippets::escaped(l.mid(chars));
    }
    const QString path = snippetFile(f, false);
    for (OpenFile *o : std::as_const(m_files))
        if (o->path() == path && o->isModified()) { setNotice(tr("Save %1 first: it has unsaved changes.").arg(o->name())); return false; }
    const QString error = Snippets::add(path, word, word, lines.join(QLatin1Char('\n')));
    m_snippets->setRoot(rootPath());   // look again right away
    setNotice(error.isEmpty() ? tr("Saved. Type “%1” to use it.").arg(word) : error);
    return error.isEmpty();
}

QString Workspace::findNamedFile(const QString &path, bool precise) const
{
    QStringList dirs;
    if (!rootPath().isEmpty()) dirs << rootPath();
    for (GitRepo *r : m_repos->all()) if (r->isRepo() && !dirs.contains(r->root())) dirs << r->root();
    for (const QString &dir : std::as_const(dirs)) {
        const QFileInfo fi(dir + QLatin1Char('/') + path);
        if (fi.isFile()) return QDir::cleanPath(fi.absoluteFilePath());
    }
    if (!precise || rootPath().isEmpty()) return {};
    // Named from some other folder ("../src/main.cpp" from a build folder): the one file with that ending.
    QString tail = path;
    while (tail.startsWith(QLatin1String("../")) || tail.startsWith(QLatin1String("./"))) tail = tail.mid(tail.indexOf(QLatin1Char('/')) + 1);
    if (tail.isEmpty()) return {};
    QString hit = m_index->onlyFileEnding(tail);
    if (hit.isEmpty()) return {};
    hit = rootPath() + QLatin1Char('/') + hit;
    return QFileInfo(hit).isFile() ? hit : QString();
}

int Workspace::newTerminal() { return m_terminals->newTerminal(rootPath()); }

QVariantList Workspace::fuzzyFilter(const QStringList &items, const QString &query) const
{
    struct Hit { int index; int score; QVector<int> pos; };
    QVector<Hit> hits;
    for (int i = 0; i < items.size(); ++i) {
        // Match against the whole label (not just the part after '/')
        const QString label = items.at(i);
        FuzzyMatch m = fuzzyMatch(query, QString(label).replace(QLatin1Char('/'), QLatin1Char(' ')));
        if (m.ok) hits.append(Hit{i, m.score, m.positions});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.score > b.score; });
    QVariantList out;
    for (const Hit &h : hits) {
        const QString &t = items.at(h.index);
        QString html;
        for (int i = 0; i < t.size(); ++i) {
            const QString ch = QString(t.at(i)).toHtmlEscaped();
            html += h.pos.contains(i) ? TokyoTheme::accentTag() + ch + QStringLiteral("</b></font>") : ch;
        }
        out << QVariantMap{{QStringLiteral("index"), h.index}, {QStringLiteral("html"), html}};
    }
    return out;
}

QObject *Workspace::activeGroupObject() const { return activeGroup(); }
OpenFile *Workspace::currentFile() const { return activeGroup() ? activeGroup()->currentFile() : nullptr; }
QObject *Workspace::currentFileObject() const { return currentFile(); }

void Workspace::setActiveGroupIndex(int i)
{
    i = qBound(0, i, int(m_groups.size()) - 1);
    if (i == m_active) return;
    m_active = i;
    emit activeChanged();
}

QString Workspace::toLocalPath(const QString &pathOrUrl)
{
    if (pathOrUrl.startsWith(QLatin1String("file:"))) return QUrl(pathOrUrl).toLocalFile();
    return QDir::cleanPath(QFileInfo(pathOrUrl).absoluteFilePath());
}

QString Workspace::relativePath(const QString &path) const
{
    if (path.isEmpty()) return {};
    if (!rootPath().isEmpty() && path.startsWith(rootPath() + QLatin1Char('/')))
        return QDir(rootPath()).relativeFilePath(path);
    return QDir::home().relativeFilePath(path).startsWith(QLatin1String(".."))
        ? path : QStringLiteral("~/") + QDir::home().relativeFilePath(path);
}

void Workspace::setNotice(const QString &n)
{
    if (n == m_notice) return;
    m_notice = n;
    emit noticeChanged();
}

void Workspace::refreshFromDisk()
{
    m_repos->refreshAll();
    m_repos->rescan();
    m_lang->checkFiles();
}

void Workspace::clearNotice() { setNotice(QString()); }

// ---------- folder ----------

// The folders on record, last opened first. Older versions kept none, but every folder's session names it.
QStringList Workspace::storedFolders()
{
    QSettings s;
    if (s.contains(QStringLiteral("recentFolders"))) return s.value(QStringLiteral("recentFolders")).toStringList();
    QStringList out;
    const QFileInfoList sessions = QDir(ShellState::root() + QStringLiteral("/editori/sessions")).entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Time);
    for (const QFileInfo &fi : sessions.mid(0, 20)) {
        QFile f(fi.filePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QString folder = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("folder")).toString();
        if (!folder.isEmpty() && !out.contains(folder)) out << folder;
    }
    return out;
}

QVariantList Workspace::recentFolders() const
{
    QVariantList out;
    for (const QString &path : storedFolders()) {
        if (path == rootPath() || !QFileInfo(path).isDir()) continue;   // one that's away for now may come back
        const QFileInfo fi(path);
        const QString home = QDir::homePath();
        QString where = fi.path();
        if (where == home || where.startsWith(home + QLatin1Char('/'))) where = QLatin1Char('~') + where.mid(home.size());
        out << QVariantMap{{QStringLiteral("path"), path}, {QStringLiteral("name"), fi.fileName().isEmpty() ? path : fi.fileName()}, {QStringLiteral("where"), where}};
        if (out.size() == 6) break;
    }
    return out;
}

void Workspace::openFolder(const QString &pathOrUrl, bool remember)
{
    const QString path = toLocalPath(pathOrUrl);
    if (!QFileInfo(path).isDir()) { setNotice(tr("Couldn't open folder %1").arg(path)); return; }
    const bool same = path == rootPath() && m_sessionActive;
    m_tree->setRootPath(path);
    if (!same) {
        takeSessionLock();
        m_sessionLoaded = false;
    }
    QSettings settings;
    settings.setValue(QStringLiteral("lastFolder"), path);
    if (remember) {
        QStringList folders = storedFolders();   // as stored now: another window may have added some
        folders.removeAll(path);
        folders.prepend(path);
        settings.setValue(QStringLiteral("recentFolders"), folders.mid(0, 20));
    }
    emit recentFoldersChanged();
}

// With a folder open in two windows, the second doesn't touch the first one's tabs and unsaved work.
void Workspace::takeSessionLock()
{
    const QString path = sessionFile() + QStringLiteral(".lock");
    QDir().mkpath(QFileInfo(path).path());
    m_sessionLock.reset();
    m_sessionLock = std::make_unique<QLockFile>(path);
    m_sessionLock->setStaleLockTime(0);   // only a crashed window's lock is taken over
    bool mine = m_sessionLock->tryLock(0);
    if (!mine && m_sessionLock->error() == QLockFile::LockFailedError) {
        // Left by a crash, in a way QLockFile doesn't dare to judge: cut short, or from before the computer was renamed.
        qint64 pid = 0;
        QString host, app;
        const bool readable = m_sessionLock->getLockInfo(&pid, &host, &app);
        const bool dead = pid > 0 && ::kill(pid_t(pid), 0) != 0 && errno == ESRCH;
        if (!readable || (host != QSysInfo::machineHostName() && dead)) {
            QFile::remove(path);
            mine = m_sessionLock->tryLock(0);
        }
    }
    m_lockedOut = !mine && m_sessionLock->error() == QLockFile::LockFailedError;
    m_sessionActive = !m_lockedOut;
}

QString Workspace::lastFolder() const
{
    const QString p = QSettings().value(QStringLiteral("lastFolder")).toString();
    return QFileInfo(p).isDir() ? p : QString();
}

void Workspace::openFromCommandLine(const QString &arg)
{
    const QString path = toLocalPath(arg);
    const QFileInfo fi(path);
    if (fi.isDir()) { openFolder(path); return; }
    if (rootPath().isEmpty() || !path.startsWith(rootPath() + QLatin1Char('/')))
        openFolder(fi.absolutePath(), false);
    m_sessionActive = false;
    m_lockedOut = false;
    m_sessionLock.reset();
    openFile(path);
}

// ---------- files on disk ----------

void Workspace::diskChanged()
{
    m_index->refresh();
    m_repos->refreshAll();
    m_repos->rescan();
    m_lang->checkFiles();
}

static QString badName(const QString &name)
{
    if (name.trimmed().isEmpty()) return Workspace::tr("A name is needed.");
    if (name == QLatin1String(".") || name == QLatin1String("..") || name.contains(QChar(0))) return Workspace::tr("“%1” can't be used as a name.").arg(name);
    if (name.toUtf8().size() > 255) return Workspace::tr("That name is too long.");
    return {};
}

bool Workspace::heldByTab(const QString &path, const QString &except)
{
    // Happens when a file was deleted while its tab had unsaved edits. Two tabs for one path
    // would overwrite each other.
    for (OpenFile *f : std::as_const(m_files)) {
        const QString p = f->path();
        if (f->isDiff() || (p != path && !p.startsWith(path + QLatin1Char('/')))) continue;
        if (!except.isEmpty() && (p == except || p.startsWith(except + QLatin1Char('/')))) continue;
        setNotice(tr("%1 is still open in a tab, though it's gone from disk. Save or close that tab first.").arg(f->name()));
        return true;
    }
    return false;
}

QString Workspace::createEntry(const QString &dir, const QString &wanted, bool folder)
{
    QStringList parts = wanted.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.isEmpty()) parts << QString();
    for (const QString &p : std::as_const(parts)) {
        const QString bad = badName(p);
        if (!bad.isEmpty()) { setNotice(bad); return {}; }
    }
    const QString path = dir + QLatin1Char('/') + parts.join(QLatin1Char('/'));
    if (QFileInfo::exists(path) || QFileInfo(path).isSymLink()) { setNotice(tr("%1 already exists.").arg(parts.last())); return {}; }
    if (heldByTab(path)) return {};
    const QString parent = QFileInfo(path).path();
    bool ok = QDir().mkpath(folder ? path : parent);
    if (ok && !folder) {
        QFile f(path);
        ok = f.open(QIODevice::WriteOnly | QIODevice::NewOnly);
    }
    if (!ok) { setNotice(tr("Couldn't create %1.").arg(parts.last())); return {}; }
    m_tree->refresh(dir);
    diskChanged();
    return path;
}

QString Workspace::renameEntry(const QString &path, const QString &newName)
{
    const QFileInfo fi(path);
    if (newName == fi.fileName()) return path;
    QString bad = badName(newName);
    if (bad.isEmpty() && newName.contains(QLatin1Char('/'))) bad = tr("A name can't contain a slash. Drag the file to move it.");
    if (!bad.isEmpty()) { setNotice(bad); return {}; }
    return relocate(path, fi.path() + QLatin1Char('/') + newName);
}

QString Workspace::moveEntry(const QString &path, const QString &toDir)
{
    const QFileInfo fi(path);
    if (fi.path() == toDir) return path;
    if (toDir == path || toDir.startsWith(path + QLatin1Char('/'))) { setNotice(tr("A folder can't be moved into itself.")); return {}; }
    if (!QFileInfo(toDir).isDir()) return {};
    return relocate(path, toDir + QLatin1Char('/') + fi.fileName());
}

QString Workspace::relocate(const QString &from, const QString &to)
{
    const QFileInfo target(to), source(from);
    // On a file system that ignores case, "a.txt" to "A.txt" finds itself.
    const bool sameFile = from.compare(to, Qt::CaseInsensitive) == 0 && target.exists() && target.canonicalFilePath() == source.canonicalFilePath() && !source.isSymLink();
    if ((target.exists() || target.isSymLink()) && !sameFile) { setNotice(tr("%1 already exists there.").arg(target.fileName())); return {}; }
    if (heldByTab(to, from)) return {};
    if (!QDir().rename(from, to)) {
        setNotice(tr("Couldn't move %1. It may be on another drive or write-protected.").arg(source.fileName()));
        return {};
    }
    const QString under = from + QLatin1Char('/');
    const auto files = m_files;
    for (OpenFile *f : files) {
        const QString p = f->isDiff() ? f->diffSource() : f->path();
        if (p != from && !p.startsWith(under)) continue;
        const QString now = to + p.mid(from.size());
        // A diff of the old name is meaningless, and a picture can't turn into text in place.
        if (f->isDiff() || (f->isImage() != OpenFile::isImagePath(now) && !f->isModified())) { closeEverywhere(f); continue; }
        m_lang->detach(f);
        f->relocate(now);
        m_lang->attach(f);
        updateGutter(f);
    }
    m_tree->moved(from, to);
    diskChanged();
    emit activeChanged();
    return to;
}

void Workspace::closeEverywhere(OpenFile *f)
{
    for (int g = m_groups.size() - 1; g >= 0; --g) {
        const int i = m_groups.at(g)->indexOf(f);
        if (i >= 0) closeTab(g, i);
    }
}

int Workspace::unsavedUnder(const QString &path) const
{
    int n = 0;
    for (OpenFile *f : m_files) n += f->isModified() && (f->path() == path || f->path().startsWith(path + QLatin1Char('/')));
    return n;
}

bool Workspace::trashEntry(const QString &path)
{
    const QString name = QFileInfo(path).fileName();
    if (path == rootPath() || !path.startsWith(rootPath() + QLatin1Char('/'))) return false;
    QFile f(path);
    if (!f.moveToTrash()) { setNotice(tr("Couldn't move %1 to the Trash, so it's still there.").arg(name)); return false; }
    const auto files = m_files;
    for (OpenFile *o : files) {   // unsaved edits stay open: saving brings the file back
        const QString p = o->isDiff() ? o->diffSource() : o->path();
        if ((p == path || p.startsWith(path + QLatin1Char('/'))) && !o->isModified()) closeEverywhere(o);
    }
    m_tree->refresh(QFileInfo(path).path());
    diskChanged();
    return true;
}

void Workspace::showInFileManager(const QString &path)
{
    // Opening the folder goes to the default file manager.
    const QFileInfo fi(path);
    QDesktopServices::openUrl(QUrl::fromLocalFile(fi.isDir() ? path : fi.path()));
}

void Workspace::copyText(const QString &text) { QGuiApplication::clipboard()->setText(text); }

// ---------- sessions ----------

QString Workspace::sessionFile() const
{
    if (rootPath().isEmpty()) return {};
    const QByteArray id = QCryptographicHash::hash(rootPath().toUtf8(), QCryptographicHash::Sha1).toHex().left(16);
    return ShellState::root() + QStringLiteral("/editori/sessions/") + QString::fromLatin1(id) + QStringLiteral(".json");
}

QString Workspace::tabKey(const OpenFile *f) { return f->isUntitled() ? QStringLiteral("untitled:") + f->untitledName() : f->path(); }

QString Workspace::storeUnsaved(OpenFile *f, bool ticking)
{
    const QString dir = sessionFile().chopped(5) + QLatin1Char('/');
    const auto it = m_kept.constFind(f);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (it != m_kept.cend() && QFileInfo::exists(dir + it->name)) {
        if (it->revision == f->revision()) return it->name;
        if (ticking && it->size > 4 * 1024 * 1024 && now - it->time < 60000) return it->name;   // a bit behind, for now
    }
    const QByteArray data = f->fileBytes();
    // Named after what's in it, so a file the saved session points to is never written over.
    const QString name = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex());
    if (!QFileInfo::exists(dir + name)) {
        if (!QDir().mkpath(dir)) return {};
        QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QSaveFile out(dir + name);
        if (!out.open(QIODevice::WriteOnly)) return {};
        out.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
        if (out.write(data) != data.size() || !out.commit()) return {};
    }
    m_kept.insert(f, {f->revision(), name, data.size(), now});
    return name;
}

bool Workspace::saveSession(const QVariantList &views, const QVariantMap &ui, bool keepUnsaved, bool ticking)
{
    m_views.clear();   // every restored tab has had its chance to ask by now
    if (rootPath().isEmpty() || !m_sessionActive || !m_prefs->restoreSession()) return modifiedFiles().isEmpty();
    // Restoring tabs was off when the folder was opened. Bring back what's stored before writing over it.
    if (!m_sessionLoaded) restoreSession();
    const bool anyUnsaved = !modifiedFiles().isEmpty();
    keepUnsaved = keepUnsaved && m_prefs->keepUnsaved();
    bool allKept = keepUnsaved || !anyUnsaved;
    QSet<QString> used;
    QJsonArray groups;
    for (int gi = 0; gi < m_groups.size(); ++gi) {
        EditorGroup *g = m_groups.at(gi);
        const QVariantList at = views.value(gi).toList();
        QJsonArray tabs;
        int current = 0;
        for (int i = 0; i < g->count(); ++i) {
            OpenFile *f = g->fileAt(i);
            const bool unsaved = f->isModified();
            if (f->isGuest() && unsaved) allKept = false;   // it belongs to another folder
            if (f->isDiff() || f->isGuest()) continue;
            const QString stored = unsaved && keepUnsaved ? storeUnsaved(f, ticking) : QString();
            if (unsaved && stored.isEmpty()) allKept = false;
            if (f->isUntitled() && stored.isEmpty()) continue;
            if (i <= g->currentIndex()) current = tabs.size();
            QJsonObject t = QJsonObject::fromVariantMap(at.value(i).toMap());
            if (f->isUntitled()) {
                t.insert(QStringLiteral("untitled"), f->untitledName());
                t.insert(QStringLiteral("language"), f->languageName());
            } else {
                t.insert(QStringLiteral("path"), f->path());
            }
            if (!stored.isEmpty()) {
                t.insert(QStringLiteral("unsaved"), stored);
                t.insert(QStringLiteral("base"), f->isStale() ? QString() : QString::fromLatin1(f->savedHash()));
                used << stored;
            }
            if (g->isPreview(i)) t.insert(QStringLiteral("preview"), true);
            tabs.append(t);
        }
        groups.append(QJsonObject{{QStringLiteral("tabs"), tabs}, {QStringLiteral("current"), current}});
    }
    const QJsonObject o{{QStringLiteral("folder"), rootPath()}, {QStringLiteral("groups"), groups},
                        {QStringLiteral("active"), m_active}, {QStringLiteral("ui"), QJsonObject::fromVariantMap(ui)}};
    const QByteArray data = QJsonDocument(o).toJson(QJsonDocument::Compact);
    const QString path = sessionFile();
    if (data == m_lastSession && QFileInfo::exists(path)) return allKept;
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);   // losing a session isn't worth a message
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) return !anyUnsaved;
    m_lastSession = data;
    // Nothing points to the others any more.
    QDir kept(path.chopped(5));
    const QStringList files = kept.entryList(QDir::Files);
    for (const QString &name : files) if (name.size() == 40 && !used.contains(name)) kept.remove(name);
    return allKept;
}

QString Workspace::freeUntitledName(const QString &wanted) const
{
    QString name = wanted;
    const auto taken = [&] { return std::any_of(m_files.cbegin(), m_files.cend(), [&](OpenFile *f) { return f->isUntitled() && f->untitledName() == name; }); };
    static const QRegularExpression numbered(QStringLiteral("^Untitled-\\d+$"));
    if (taken() && numbered.match(wanted).hasMatch()) return QStringLiteral("Untitled-%1").arg(nextUntitledNumber());
    for (int n = 2; taken(); ++n) name = wanted + QStringLiteral(" %1").arg(n);
    return name;
}

// Opens a tab's file with the text it had when the session was saved. Null if that text can't be read; it's then
// moved to where nothing deletes it. `done`: those already brought back, for a file in two groups.
OpenFile *Workspace::restoreUnsaved(const QJsonObject &tab, QStringList *changed, QHash<QString, OpenFile *> *done)
{
    const QString path = tab.value(QStringLiteral("path")).toString();
    const QString untitled = tab.value(QStringLiteral("untitled")).toString();
    const QString stored = tab.value(QStringLiteral("unsaved")).toString();
    static const QRegularExpression hash(QStringLiteral("^[0-9a-f]{40}$"));
    if (!hash.match(stored).hasMatch()) return nullptr;
    const QString key = path + QLatin1Char('\n') + untitled + QLatin1Char('\n') + stored;
    if (OpenFile *f = done->value(key)) return f;
    const QString dir = sessionFile().chopped(5) + QLatin1Char('/');
    QFile in(dir + stored);
    if (!in.open(QIODevice::ReadOnly)) {
        if (in.exists() && QFile::rename(dir + stored, dir + QStringLiteral("unread-") + stored))
            changed->prepend(tr("the unsaved text of %1 couldn't be read and is now in %2").arg(path.isEmpty() ? untitled : QFileInfo(path).fileName(), dir + QStringLiteral("unread-") + stored));
        return nullptr;
    }
    const QByteArray data = in.readAll();
    QString error;
    if (!path.isEmpty()) {
        OpenFile *f = fileForPath(path, &error);
        if (f && f->fileBytes() == data) { done->insert(key, f); return f; }
        if (f && !f->isModified()) {
            const bool stale = QString::fromLatin1(f->savedHash()) != tab.value(QStringLiteral("base")).toString();
            if (f->restoreUnsaved(data, stale)) {
                if (stale && f->isModified()) *changed << f->name();
                done->insert(key, f);
                return f;
            }
        }
    }
    // Gone from disk: the tab keeps its place there. Otherwise (it can't be opened, or was opened and edited
    // here already) the text gets a tab of its own.
    const bool open = std::any_of(m_files.cbegin(), m_files.cend(), [&](OpenFile *f) { return !path.isEmpty() && f->path() == path; });
    const bool gone = !path.isEmpty() && !open && !QFileInfo::exists(path);
    auto *f = new OpenFile(this);
    f->recover(gone ? path : QString(), data);
    if (gone) *changed << f->name();
    else {
        f->setUntitledName(freeUntitledName(path.isEmpty() ? untitled : QFileInfo(path).fileName() + tr(" (recovered)")));
        const QString language = tab.value(QStringLiteral("language")).toString();
        if (!language.isEmpty()) f->setLanguage(language);
    }
    adopt(f);
    done->insert(key, f);
    return f;
}

bool Workspace::restoreSession()
{
    m_views.clear();
    m_sessionUi.clear();
    QFile f(sessionFile());
    if (!m_prefs->restoreSession() || rootPath().isEmpty()) return false;
    m_sessionLoaded = true;
    const QString lockedOut = m_lockedOut ? tr("This folder is open in another Editori window, which keeps its tabs and unsaved work. This window won't remember its own.") : QString();
    if (!f.open(QIODevice::ReadOnly)) {
        if (m_lockedOut) setNotice(lockedOut);
        return false;
    }
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    if (o.isEmpty() && m_sessionActive) {   // damaged: whatever is stored beside it is all there is
        QDir kept(sessionFile().chopped(5));
        for (const QString &name : kept.entryList(QDir::Files)) if (name.size() == 40) kept.rename(name, QStringLiteral("unread-") + name);
    }
    const QJsonArray groups = o.value(QStringLiteral("groups")).toArray();
    m_sessionUi = o.value(QStringLiteral("ui")).toObject().toVariantMap();
    QStringList changed;
    QHash<QString, OpenFile *> done;
    int gi = -1, active = 0;
    for (int i = 0; i < groups.size() && gi + 1 < kMaxGroups; ++i) {
        const QJsonArray all = groups.at(i)[QStringLiteral("tabs")].toArray();
        const int wanted = groups.at(i)[QStringLiteral("current")].toInt();
        EditorGroup *g = nullptr;
        OpenFile *current = nullptr;
        for (int t = 0; t < all.size(); ++t) {   // files that are gone are skipped quietly
            const QJsonObject tab = all.at(t).toObject();
            const QString path = tab.value(QStringLiteral("path")).toString();
            OpenFile *file = m_sessionActive && tab.contains(QStringLiteral("unsaved")) ? restoreUnsaved(tab, &changed, &done) : nullptr;
            if (!file && !QFileInfo(path).isFile()) continue;
            if (!g) {
                ++gi;
                if (i == o.value(QStringLiteral("active")).toInt()) active = gi;
                if (gi >= m_groups.size()) createGroup(gi);
                g = m_groups.at(gi);
            }
            m_views.insert(QString::number(gi) + QLatin1Char('|') + (file ? tabKey(file) : path), tab.toVariantMap());
            if (file) {
                if (g->indexOf(file) < 0) g->insertTab(g->count(), file, false);
            } else if (openFile(path, tab.value(QStringLiteral("preview")).toBool(), gi)) {
                file = g->fileAt(g->currentIndex());
            }
            if (file && (!current || t <= wanted)) current = file;
            if (file) g->setCurrentIndex(g->indexOf(file));   // the next one opens after it
        }
        if (g && current) g->setCurrentIndex(g->indexOf(current));
    }
    for (int i = m_groups.size() - 1; i > 0; --i) if (m_groups.at(i)->count() == 0) dropGroup(i);
    clearNotice();
    if (m_lockedOut) setNotice(lockedOut);
    else if (!changed.isEmpty() && changed.first().contains(QLatin1String("unread-")))
        setNotice(changed.first().at(0).toUpper() + changed.first().mid(1) + QLatin1Char('.'));
    else if (!changed.isEmpty())
        setNotice(tr("Changed or deleted on disk since you edited it here: %1. Your unsaved text is in the tab; saving overwrites the file.").arg(changed.join(QStringLiteral(", "))));
    m_active = qBound(0, active, int(m_groups.size()) - 1);
    emit activeChanged();
    emit sessionRestored();
    return gi >= 0;
}

QVariantMap Workspace::takeView(int group, QObject *file)
{
    auto *f = qobject_cast<OpenFile *>(file);
    return f ? m_views.take(QString::number(group) + QLatin1Char('|') + tabKey(f)) : QVariantMap();
}

void Workspace::switchFolder(const QString &pathOrUrl, bool unsavedKept)
{
    const QString path = toLocalPath(pathOrUrl);
    if (!QFileInfo(path).isDir()) { openFolder(path); return; }   // shows why not
    if (path == rootPath()) return;
    if (m_prefs->restoreSession()) {
        for (int g = m_groups.size() - 1; g >= 0; --g)
            for (int i = m_groups.at(g)->count() - 1; i >= 0; --i)
                if (unsavedKept || !m_groups.at(g)->fileAt(i)->isModified()) {
                    const bool last = m_groups.at(g)->count() == 1;
                    closeTab(g, i);
                    if (last) break;   // closing it may have removed the group
                }
    }
    openFolder(path);
    for (OpenFile *f : std::as_const(m_files)) f->setGuest(!f->path().startsWith(path + QLatin1Char('/')));
    m_lastSession.clear();
    restoreSession();
}

// ---------- groups ----------

EditorGroup *Workspace::createGroup(int at)
{
    auto *g = new EditorGroup(this);
    connect(g, &EditorGroup::currentChanged, this, [this, g] {
        if (activeGroup() == g) emit activeChanged();
    });
    m_groupModel->beginInsert(at);
    m_groups.insert(at, g);
    m_groupModel->endInsert();
    emit groupsChanged();
    return g;
}

void Workspace::dropGroup(int i)
{
    if (m_groups.size() <= 1 || i < 0 || i >= m_groups.size()) return;
    m_groupModel->beginRemove(i);
    EditorGroup *g = m_groups.takeAt(i);
    m_groupModel->endRemove();
    g->deleteLater();
    emit groupsChanged();
}

void Workspace::focusGroup(int index)
{
    if (index >= 0 && index < m_groups.size()) setActiveGroupIndex(index);
}

void Workspace::splitRight()
{
    if (m_groups.size() >= kMaxGroups) return;
    OpenFile *f = currentFile();
    if (!f) return;
    EditorGroup *g = createGroup(m_active + 1);
    g->insertTab(0, f, false);
    m_active = m_active + 1;
    emit activeChanged();
}

void Workspace::moveTab(int direction)
{
    EditorGroup *src = activeGroup();
    OpenFile *f = currentFile();
    if (!src || !f || direction == 0) return;
    const int from = m_active;
    int to = from + (direction > 0 ? 1 : -1);
    if (to < 0) return;
    if (to >= m_groups.size()) {
        if (m_groups.size() >= kMaxGroups || src->count() < 2) return;
        createGroup(to);
    }
    EditorGroup *dst = m_groups.at(to);
    const int existing = dst->indexOf(f);
    if (existing >= 0) dst->setCurrentIndex(existing);
    else dst->insertTab(dst->currentIndex() + 1, f, false);
    src->removeTab(src->indexOf(f));
    if (src->count() == 0 && m_groups.size() > 1) {
        dropGroup(from);
        if (to > from) --to;
    }
    m_active = to;
    emit activeChanged();
}

// ---------- files ----------

int Workspace::refCount(OpenFile *f) const
{
    int n = 0;
    for (EditorGroup *g : m_groups) if (g->indexOf(f) >= 0) ++n;
    return n;
}

void Workspace::release(OpenFile *f)
{
    if (!f || refCount(f) > 0) return;
    m_files.removeAll(f);
    m_kept.remove(f);
    m_lang->detach(f);
    f->deleteLater();
#ifdef __GLIBC__
    m_trim.start();   // a closed file leaves many small pieces, which malloc would keep
#endif
}

void Workspace::adopt(OpenFile *f)
{
    connect(f, &OpenFile::diskNotice, this, &Workspace::setNotice);
    watchFile(f);
    connect(f, &OpenFile::modifiedChanged, this, [this, f] {
        if (!f->isModified()) return;
        for (EditorGroup *g : m_groups) {  // editing pins a preview tab
            const int i = g->indexOf(f);
            if (i >= 0) g->setPreview(i, false);
        }
    });
    f->applyIndent(m_prefs->indent());
    f->doc()->setAutoClosing(m_prefs->autoClose());
    m_files.append(f);
    m_lang->attach(f);
}

OpenFile *Workspace::fileForPath(const QString &path, QString *error)
{
    for (OpenFile *f : m_files) if (f->path() == path) return f;
    auto *f = new OpenFile(this);
    if (!f->load(path, error)) { delete f; return nullptr; }
    adopt(f);
    return f;
}

bool Workspace::openFile(const QString &pathOrUrl, bool preview, int group)
{
    const QString path = toLocalPath(pathOrUrl);
    const int gi = group >= 0 && group < m_groups.size() ? group : m_active;
    EditorGroup *g = m_groups.at(gi);
    QString error;
    OpenFile *f = fileForPath(path, &error);
    if (!f) { setNotice(error); return false; }
    if (f->isModified()) preview = false;  // unsaved work never sits in a replaceable tab
    const int existing = g->indexOf(f);
    if (existing >= 0) {
        if (!preview) g->setPreview(existing, false);
        g->setCurrentIndex(existing);
    } else {
        int oldPreview = preview ? g->previewIndex() : -1;
        if (oldPreview >= 0 && g->fileAt(oldPreview)->isModified()) {
            g->setPreview(oldPreview, false);  // keep it; open the new file beside it
            oldPreview = -1;
        }
        if (oldPreview >= 0) {
            OpenFile *old = g->fileAt(oldPreview);
            g->insertTab(oldPreview + 1, f, true);
            g->removeTab(oldPreview);
            g->setCurrentIndex(oldPreview);
            release(old);
        } else {
            g->insertTab(g->currentIndex() + 1, f, preview);
        }
    }
    setActiveGroupIndex(gi);
    emit activeChanged();
    m_index->noteOpened(path);
    clearNotice();
    return true;
}

int Workspace::nextUntitledNumber() const
{
    for (int n = 1;; ++n) {
        const QString name = QStringLiteral("Untitled-%1").arg(n);
        bool used = false;
        for (OpenFile *f : m_files) if (f->isUntitled() && f->untitledName() == name) used = true;
        if (!used) return n;
    }
}

void Workspace::newFile()
{
    auto *f = new OpenFile(this);
    f->setUntitledName(QStringLiteral("Untitled-%1").arg(nextUntitledNumber()));
    adopt(f);
    EditorGroup *g = activeGroup();
    g->insertTab(g->currentIndex() + 1, f, false);
    emit activeChanged();
}

bool Workspace::tabNeedsPrompt(int group, int index) const
{
    EditorGroup *g = m_groups.value(group);
    OpenFile *f = g ? g->fileAt(index) : nullptr;
    return f && f->isModified() && refCount(f) == 1;
}

void Workspace::closeTab(int group, int index)
{
    EditorGroup *g = m_groups.value(group);
    if (!g) return;
    OpenFile *f = g->fileAt(index);
    if (!f) return;
    g->removeTab(index);
    release(f);
    if (g->count() == 0 && m_groups.size() > 1) {
        if (m_active >= group && m_active > 0) --m_active;
        dropGroup(group);
    }
    emit activeChanged();
}

void Workspace::pinTab(int group, int index)
{
    if (EditorGroup *g = m_groups.value(group)) g->setPreview(index, false);
}

void Workspace::activateTab(int group, int index)
{
    if (EditorGroup *g = m_groups.value(group)) {
        g->setCurrentIndex(index);
        setActiveGroupIndex(group);
    }
}

void Workspace::cycleTab(int direction)
{
    EditorGroup *g = activeGroup();
    if (!g || g->count() == 0) return;
    g->setCurrentIndex((g->currentIndex() + direction + g->count()) % g->count());
}

bool Workspace::saveFile(QObject *obj)
{
    auto *f = qobject_cast<OpenFile *>(obj);
    if (!f || f->isUntitled()) return false;
    QString error;
    if (!f->save(&error)) { setNotice(error); return false; }
    return true;
}

void Workspace::saveFormatted(QObject *obj)
{
    auto *f = qobject_cast<OpenFile *>(obj);
    if (!f || f->isUntitled() || f->isDiff() || f->isImage()) return;
    if (!m_prefs->formatOnSave()) { saveFile(f); return; }
    QPointer<OpenFile> file(f);
    m_lang->formatThen(f, [this, file] { if (file && m_files.contains(file)) saveFile(file); });
}

bool Workspace::saveFileAs(QObject *obj, const QString &pathOrUrl)
{
    auto *f = qobject_cast<OpenFile *>(obj);
    if (!f || f->isImage() || f->isDiff()) return false;
    const QString path = toLocalPath(pathOrUrl);
    for (OpenFile *other : m_files) {
        if (other != f && other->path() == path) {
            setNotice(tr("%1 is already open in another tab.").arg(QFileInfo(path).fileName()));
            return false;
        }
    }
    QString error;
    if (!f->saveAs(path, &error)) { setNotice(error); return false; }
    updateGutter(f);
    m_lang->detach(f);   // the name, and so maybe the language, changed
    m_lang->attach(f);
    return true;
}

bool Workspace::saveAll()
{
    bool ok = true;
    for (OpenFile *f : m_files)
        if (f->isModified() && !f->isUntitled()) ok = saveFile(f) && ok;
    return ok;
}

QVariantList Workspace::modifiedFiles() const
{
    QVariantList l;
    for (OpenFile *f : m_files) if (f->isModified()) l << QVariant::fromValue<QObject *>(f);
    return l;
}

QStringList Workspace::languages() const
{
    QStringList names;
    for (const auto &d : Highlighter::repository().definitions())
        if (!d.isHidden()) names << d.name();
    names.sort(Qt::CaseInsensitive);
    return names;
}

#include "moc_workspace.cpp"
