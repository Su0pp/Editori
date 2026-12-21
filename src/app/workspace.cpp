#include "workspace.h"
#include "tokyotheme.h"
#include "document.h"
#include "editorgroup.h"
#include "fileindex.h"
#include "fuzzy.h"
#include "projectsearch.h"
#include "terminallist.h"
#include "gitrepo.h"
#include "prefs.h"
#include "filepicker.h"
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
#include <QSaveFile>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QUrl>

Workspace::Workspace(QObject *parent)
    : QObject(parent), m_picker(new FilePicker(this)), m_prefs(new Prefs(this)), m_colors(new ColorScheme(this)), m_tree(new FileTreeModel(this)), m_index(new FileIndex(this)),
      m_search(new ProjectSearch(this)), m_terminals(new TerminalList(this)), m_git(new GitRepo(this)),
      m_lang(new LanguageService([this] { return m_files; }, this)),
      m_groupModel(new GroupListModel(&m_groups, this))
{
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
    m_lang->setEnabled(m_prefs->languageServers());
    m_terminals->setShell(m_prefs->terminalShell());
    connect(this, &Workspace::activeChanged, this, [this] { m_lang->setActiveFile(currentFile()); });
    connect(m_lang, &LanguageService::notice, this, &Workspace::setNotice);
    m_search->setOpenFiles([this] { return m_files; });
    connect(m_tree, &FileTreeModel::rootPathChanged, this, &Workspace::rootChanged);
    connect(m_tree, &FileTreeModel::rootPathChanged, this, [this] {
        m_index->setRoot(rootPath());
        m_search->setRoot(rootPath());
        m_git->setRoot(rootPath());
        m_lang->setRoot(rootPath());
    });
    // Index or HEAD moved (stage, commit, checkout...): re-read every gutter base and diff.
    connect(m_git, &GitRepo::indexChanged, this, [this] {
        for (OpenFile *f : m_files) {
            if (f->isDiff()) refreshDiff(f);
            else updateGutter(f);
        }
    });
    // Any other refresh can only change the working tree side of unstaged diffs.
    connect(m_git, &GitRepo::statusChanged, this, [this] {
        m_lang->checkFiles();   // a commit, checkout or pull may have come from a terminal
        for (OpenFile *f : m_files)
            if (f->isDiff() && !f->diffStaged()) refreshDiff(f);
    });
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
QObject *Workspace::git() const { return m_git; }
QObject *Workspace::lang() const { return m_lang; }
QObject *Workspace::picker() const { return m_picker; }

void Workspace::updateGutter(OpenFile *f)
{
    const QString rel = f->isUntitled() || f->isImage() ? QString() : m_git->relativePath(f->path());
    if (rel.isEmpty() || !m_git->isRepo() || m_git->fileStatus(rel) == QLatin1String("U")) {
        f->gutter()->setBase(QString(), false);
        return;
    }
    QPointer<OpenFile> guard(f);
    m_git->readBlob(QStringLiteral(":") + rel, [guard](bool ok, const QByteArray &data) {
        if (guard) guard->gutter()->setBase(ok ? QString::fromUtf8(data) : QString(), ok);
    });
}

bool Workspace::openDiff(const QString &pathOrUrl, bool staged)
{
    const QString path = toLocalPath(pathOrUrl);
    if (!m_git->isRepo() || m_git->relativePath(path).isEmpty()) return false;
    if (OpenFile::isImagePath(path)) {   // no line diff for pictures: just show it
        if (QFileInfo::exists(path)) openFile(path, true);
        else setNotice(tr("%1 was deleted.").arg(QFileInfo(path).fileName()));
        return true;
    }
    OpenFile *f = nullptr;
    for (OpenFile *o : m_files) if (o->isDiff() && o->diffSource() == path && o->diffStaged() == staged) f = o;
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

void Workspace::refreshDiff(OpenFile *f)
{
    const QString rel = m_git->relativePath(f->diffSource());
    if (rel.isEmpty()) return;
    QPointer<OpenFile> guard(f);
    const QString baseSpec = (f->diffStaged() ? QStringLiteral("HEAD:") : QStringLiteral(":")) + rel;
    auto split = [](QString t) {
        t.replace(QLatin1String("\r\n"), QLatin1String("\n"));
        if (t.endsWith(QLatin1Char('\n'))) t.chop(1);
        return t.isEmpty() ? QStringList() : t.split(QLatin1Char('\n'));
    };
    m_git->readBlob(baseSpec, [this, guard, rel, split](bool, const QByteArray &base) {
        if (!guard) return;
        const QStringList a = split(QString::fromUtf8(base));
        auto finish = [guard, a, split](const QString &text) {
            if (guard) guard->setDiff(buildInlineDiff(a, split(text)));
        };
        if (guard->diffStaged()) {
            m_git->readBlob(QStringLiteral(":") + rel, [finish](bool, const QByteArray &idx) { finish(QString::fromUtf8(idx)); });
            return;
        }
        for (OpenFile *o : m_files)  // working tree: use the editor buffer when the file is open
            if (!o->isDiff() && o->path() == guard->diffSource()) { finish(o->doc()->text()); return; }
        QFile file(guard->diffSource());
        finish(file.open(QIODevice::ReadOnly) && file.size() < 5 * 1024 * 1024 ? QString::fromUtf8(file.readAll()) : QString());
    });
}

void Workspace::watchFile(OpenFile *f)
{
    connect(f, &OpenFile::saved, m_git, &GitRepo::refresh);
    updateGutter(f);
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
    m_git->refresh();
    m_lang->checkFiles();
}

void Workspace::clearNotice() { setNotice(QString()); }

// ---------- folder ----------

void Workspace::openFolder(const QString &pathOrUrl)
{
    const QString path = toLocalPath(pathOrUrl);
    if (!QFileInfo(path).isDir()) { setNotice(tr("Couldn't open folder %1").arg(path)); return; }
    m_tree->setRootPath(path);
    m_sessionActive = true;
    QSettings().setValue(QStringLiteral("lastFolder"), path);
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
        openFolder(fi.absolutePath());
    m_sessionActive = false;
    openFile(path);
}

// ---------- files on disk ----------

void Workspace::diskChanged()
{
    m_index->refresh();
    m_git->refresh();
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

void Workspace::saveSession(const QVariantList &views, const QVariantMap &ui)
{
    m_views.clear();   // every restored tab has had its chance to ask by now
    if (rootPath().isEmpty() || !m_sessionActive || !m_prefs->restoreSession()) return;
    QJsonArray groups;
    for (int gi = 0; gi < m_groups.size(); ++gi) {
        EditorGroup *g = m_groups.at(gi);
        const QVariantList at = views.value(gi).toList();
        QJsonArray tabs;
        int current = 0;
        for (int i = 0; i < g->count(); ++i) {
            OpenFile *f = g->fileAt(i);
            if (f->isUntitled() || f->isDiff() || f->isGuest()) continue;
            if (i <= g->currentIndex()) current = tabs.size();
            QJsonObject t = QJsonObject::fromVariantMap(at.value(i).toMap());
            t.insert(QStringLiteral("path"), f->path());
            if (g->isPreview(i)) t.insert(QStringLiteral("preview"), true);
            tabs.append(t);
        }
        groups.append(QJsonObject{{QStringLiteral("tabs"), tabs}, {QStringLiteral("current"), current}});
    }
    const QJsonObject o{{QStringLiteral("folder"), rootPath()}, {QStringLiteral("groups"), groups},
                        {QStringLiteral("active"), m_active}, {QStringLiteral("ui"), QJsonObject::fromVariantMap(ui)}};
    const QByteArray data = QJsonDocument(o).toJson(QJsonDocument::Compact);
    if (data == m_lastSession) return;
    const QString path = sessionFile();
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);   // losing a session isn't worth a message
    if (f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit()) m_lastSession = data;
}

bool Workspace::restoreSession()
{
    m_views.clear();
    m_sessionUi.clear();
    QFile f(sessionFile());
    if (!m_prefs->restoreSession() || rootPath().isEmpty() || !f.open(QIODevice::ReadOnly)) return false;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    const QJsonArray groups = o.value(QStringLiteral("groups")).toArray();
    m_sessionUi = o.value(QStringLiteral("ui")).toObject().toVariantMap();
    QStringList paths;
    int gi = -1, active = 0;
    for (int i = 0; i < groups.size() && gi + 1 < kMaxGroups; ++i) {
        QJsonArray tabs;
        int current = 0;
        const QJsonArray all = groups.at(i)[QStringLiteral("tabs")].toArray();
        for (int t = 0; t < all.size(); ++t) {   // files that are gone are skipped quietly
            if (!QFileInfo(all.at(t)[QStringLiteral("path")].toString()).isFile()) continue;
            if (t <= groups.at(i)[QStringLiteral("current")].toInt()) current = tabs.size();
            tabs.append(all.at(t));
        }
        if (tabs.isEmpty()) continue;
        ++gi;
        if (i == o.value(QStringLiteral("active")).toInt()) active = gi;
        if (gi >= m_groups.size()) createGroup(gi);
        const QString currentPath = tabs.at(current)[QStringLiteral("path")].toString();
        for (const QJsonValue &t : tabs) {
            const QString path = t[QStringLiteral("path")].toString();
            m_views.insert(QString::number(gi) + QLatin1Char('|') + path, t.toObject().toVariantMap());
            openFile(path, t[QStringLiteral("preview")].toBool(), gi);
        }
        for (int t = 0; t < m_groups.at(gi)->count(); ++t)
            if (m_groups.at(gi)->fileAt(t)->path() == currentPath) m_groups.at(gi)->setCurrentIndex(t);
    }
    for (int i = m_groups.size() - 1; i > 0; --i) if (m_groups.at(i)->count() == 0) dropGroup(i);
    clearNotice();
    m_active = qBound(0, active, int(m_groups.size()) - 1);
    emit activeChanged();
    emit sessionRestored();
    return gi >= 0;
}

QVariantMap Workspace::takeView(int group, QObject *file)
{
    auto *f = qobject_cast<OpenFile *>(file);
    return f ? m_views.take(QString::number(group) + QLatin1Char('|') + f->path()) : QVariantMap();
}

void Workspace::switchFolder(const QString &pathOrUrl)
{
    const QString path = toLocalPath(pathOrUrl);
    if (!QFileInfo(path).isDir()) { openFolder(path); return; }   // shows why not
    if (path == rootPath()) return;
    if (m_prefs->restoreSession()) {
        for (int g = m_groups.size() - 1; g >= 0; --g)
            for (int i = m_groups.at(g)->count() - 1; i >= 0; --i)
                if (!m_groups.at(g)->fileAt(i)->isModified()) {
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
    m_lang->detach(f);
    f->deleteLater();
}

OpenFile *Workspace::fileForPath(const QString &path, QString *error)
{
    for (OpenFile *f : m_files) if (f->path() == path) return f;
    auto *f = new OpenFile(this);
    if (!f->load(path, error)) { delete f; return nullptr; }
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
    connect(f, &OpenFile::diskNotice, this, &Workspace::setNotice);
    f->applyIndent(m_prefs->indent());
    f->doc()->setAutoClosing(m_prefs->autoClose());
    m_files.append(f);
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
