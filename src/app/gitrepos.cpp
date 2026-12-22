#include "gitrepos.h"
#include "gitrepo.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QThreadPool>

static constexpr int kMaxDepth = 4, kMaxFolders = 6000, kMaxRepos = 40;

GitRepos::GitRepos(QObject *parent) : QObject(parent), m_primary(new GitRepo(this)), m_current(m_primary)
{
    m_statusTimer.setSingleShot(true);
    m_statusTimer.setInterval(15);
    connect(&m_statusTimer, &QTimer::timeout, this, [this] { ++m_revision; emit statusChanged(); });
    hook(m_primary);
}

void GitRepos::hook(GitRepo *r)
{
    connect(r, &GitRepo::indexChanged, this, [this, r] { emit indexChanged(r); });
    connect(r, &GitRepo::statusChanged, this, [this] { if (!m_statusTimer.isActive()) m_statusTimer.start(); });
    connect(r, &GitRepo::operationFinished, this, [this, r](bool ok, const QString &m) { emit operationFinished(r, ok, m); });
    connect(r, &GitRepo::stateChanged, this, [this, r, was = false]() mutable {
        if (r->isRepo() == was) return;
        was = r->isRepo();
        // A folder that isn't one itself but holds some: show the first of those.
        if (!m_picked || !m_current || !m_current->isRepo()) setCurrent(all().value(0, m_primary));
        ++m_revision;
        emit listChanged();
        emit statusChanged();
    });
}

QVector<GitRepo *> GitRepos::all() const
{
    QVector<GitRepo *> out;
    if (m_primary->isRepo()) out << m_primary;
    for (GitRepo *r : m_nested) if (r->isTopLevel()) out << r;   // a broken .git leads to the one around it
    return out;
}

QVariantList GitRepos::list() const
{
    QVariantList l;
    for (GitRepo *r : all()) l << QVariant::fromValue<QObject *>(r);
    return l;
}

int GitRepos::totalChanges() const
{
    int n = 0;
    for (GitRepo *r : all()) n += r->stagedCount() + r->changeCount();
    return n;
}

void GitRepos::setCurrent(GitRepo *r) { if (r != m_current) { m_current = r; emit currentChanged(); } }

void GitRepos::select(QObject *o)
{
    auto *r = qobject_cast<GitRepo *>(o);
    if (!r || !r->isRepo()) return;
    m_picked = true;
    setCurrent(r);
}

void GitRepos::setRoot(const QString &folder)
{
    ++m_generation;
    m_root = folder;
    m_picked = false;
    const auto old = m_nested;
    m_nested.clear();
    setCurrent(m_primary);
    emit listChanged();
    for (GitRepo *r : old) r->retire();
    m_primary->setLabel(QFileInfo(folder).fileName());
    m_primary->setRoot(folder);
    m_scanning = m_scanAgain = false;
    rescan();
}

QStringList GitRepos::findNested(const QString &root)
{
    // Places that hold other people's repositories (downloaded sources, build trees).
    auto skipped = [](const QString &n) {
        return n.startsWith(QLatin1Char('.')) || n == QLatin1String("node_modules") || n == QLatin1String("_deps") || n == QLatin1String("target")
               || n.startsWith(QLatin1String("build")) || n.startsWith(QLatin1String("cmake-build"));
    };
    QStringList out, level{root};   // breadth first: the nearest ones count if there are too many
    int seen = 0;
    for (int depth = 1; depth <= kMaxDepth && !level.isEmpty(); ++depth) {
        QStringList next;
        for (const QString &dir : std::as_const(level)) {
            for (const QString &name : QDir(dir).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name)) {
                if (skipped(name)) continue;
                if (++seen > kMaxFolders || out.size() >= kMaxRepos) return out;
                const QString path = dir + QLatin1Char('/') + name;
                const QFileInfo git(path + QStringLiteral("/.git"));   // a file for submodules and worktrees
                if (git.isFile() || (git.isDir() && QFileInfo::exists(git.filePath() + QStringLiteral("/HEAD")))) out << path;
                next << path;
            }
        }
        level = next;
    }
    return out;
}

void GitRepos::rescan()
{
    // A home folder or the root of the system isn't a project to look through.
    if (m_root.isEmpty() || !m_primary->isAvailable() || m_root == QDir::homePath() || m_root == QLatin1String("/")) return;
    if (m_scanning) { m_scanAgain = true; return; }
    m_scanning = true;
    QPointer<GitRepos> self(this);
    QThreadPool::globalInstance()->start([self, root = m_root, gen = m_generation] {
        const QStringList paths = findNested(root);
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, gen, paths] { if (self && gen == self->m_generation) self->found(paths); }, Qt::QueuedConnection);
    });
}

void GitRepos::found(const QStringList &paths)
{
    m_scanning = false;
    QVector<GitRepo *> now, gone = m_nested;
    QStringList sorted = paths;
    sorted.sort(Qt::CaseInsensitive);
    for (const QString &p : std::as_const(sorted)) {
        GitRepo *r = nullptr;
        for (GitRepo *g : std::as_const(gone)) if (g->property("folder").toString() == p) r = g;
        if (r) gone.removeAll(r);
        else {
            r = new GitRepo(this);
            r->setProperty("folder", p);
            r->setLabel(p.mid(m_root.size() + 1));
            hook(r);
            r->setRoot(p);
        }
        now << r;
    }
    m_nested = now;
    if (!gone.isEmpty()) {
        if (gone.contains(m_current.data())) { m_picked = false; setCurrent(all().value(0, m_primary)); }
        ++m_revision;
        emit listChanged();
        emit statusChanged();
        for (GitRepo *r : std::as_const(gone)) r->retire();
    }
    if (m_scanAgain) { m_scanAgain = false; rescan(); }
}

void GitRepos::refreshAll() { for (GitRepo *r : all()) r->refresh(); }

GitRepo *GitRepos::repoFor(const QString &path) const
{
    GitRepo *best = nullptr;
    int length = -1;
    const auto repos = all();
    for (GitRepo *r : repos) {
        const QString top = r->shownRoot();
        if (top.size() > length && path.size() > top.size() && path.at(top.size()) == QLatin1Char('/') && path.startsWith(top)) { best = r; length = top.size(); }
    }
    // Looking through symlinks is slow, and only needed for files from elsewhere.
    if (best || path.startsWith(m_root + QLatin1Char('/'))) return best;
    for (GitRepo *r : repos) {
        const QString rel = r->relativePath(path);
        if (!rel.isEmpty() && r->root().size() > length) { best = r; length = r->root().size(); }
    }
    return best;
}

QObject *GitRepos::repoOf(const QString &path) const { return repoFor(path); }

QString GitRepos::statusOf(const QString &path, bool isDir) const
{
    auto rank = [](const QString &s) { return s.isEmpty() ? 0 : s == QLatin1String("C") ? 4 : s == QLatin1String("D") ? 3 : s == QLatin1String("M") || s == QLatin1String("R") ? 2 : 1; };
    QString best;
    auto take = [&](const QString &s) { if (rank(s) > rank(best)) best = s; };
    if (GitRepo *r = repoFor(path)) take(isDir ? r->folderStatus(r->relativePath(path)) : r->fileStatus(r->relativePath(path)));
    if (isDir)
        for (GitRepo *r : m_nested)   // repositories at or below this folder
            if (r->isTopLevel() && (r->shownRoot() == path || r->shownRoot().startsWith(path + QLatin1Char('/'))))
                for (const auto &e : r->changes()->entries()) take(e.status);
    return best;
}

#include "moc_gitrepos.cpp"
