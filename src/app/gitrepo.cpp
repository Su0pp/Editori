#include "gitrepo.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QDateTime>
#include <unistd.h>

// ---------- GitChanges ----------

QVariant GitChanges::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_entries.size()) return {};
    const Entry &e = m_entries.at(index.row());
    switch (role) {
    case RelRole: return e.rel;
    case PathRole: return m_root + QLatin1Char('/') + e.rel;
    case NameRole: return e.rel.section(QLatin1Char('/'), -1);
    case DirRole: return e.rel.contains(QLatin1Char('/')) ? e.rel.section(QLatin1Char('/'), 0, -2) : QString();
    case StatusRole: return e.status;
    case StagedRole: return e.staged;
    case SectionRole: return e.staged ? QStringLiteral("Staged Changes") : QStringLiteral("Changes");
    case SuffixRole: return QFileInfo(e.rel).suffix().toLower();
    case OrigRole: return e.orig;
    default: return {};
    }
}

QHash<int, QByteArray> GitChanges::roleNames() const
{
    return {{RelRole, "rel"}, {PathRole, "path"}, {NameRole, "name"}, {DirRole, "dir"}, {StatusRole, "status"},
            {StagedRole, "staged"}, {SectionRole, "section"}, {SuffixRole, "suffix"}, {OrigRole, "orig"}};
}

void GitChanges::setEntries(const QString &root, const QVector<Entry> &entries)
{
    if (root == m_root && entries.size() == m_entries.size()) {
        bool same = true;
        for (int i = 0; same && i < entries.size(); ++i) {
            const Entry &a = entries.at(i), &b = m_entries.at(i);
            same = a.rel == b.rel && a.status == b.status && a.staged == b.staged && a.orig == b.orig;
        }
        if (same) return;   // keeps the list's scroll position and any open row dialog
    }
    beginResetModel();
    m_root = root;
    m_entries = entries;
    endResetModel();
}

// ---------- GitRepo ----------

GitRepo::GitRepo(QObject *parent) : QObject(parent), m_changes(new GitChanges(this))
{
    m_git = QStandardPaths::findExecutable(QStringLiteral("git"));
    m_refreshTimer.setSingleShot(true);
    m_refreshTimer.setInterval(300);
    connect(&m_refreshTimer, &QTimer::timeout, this, &GitRepo::refresh);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_refreshTimer, qOverload<>(&QTimer::start));
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_refreshTimer, qOverload<>(&QTimer::start));
}

int GitRepo::stagedCount() const
{
    int n = 0;
    for (const auto &e : m_changes->entries()) n += e.staged;
    return n;
}

int GitRepo::changeCount() const { return m_changes->entries().size() - stagedCount(); }

QString GitRepo::fileStatus(const QString &rel) const { return m_status.value(rel); }

QString GitRepo::folderStatus(const QString &relDir) const { return m_folderStatus.value(relDir); }

void GitRepo::initRepo()
{
    if (m_isRepo || m_git.isEmpty() || m_folder.isEmpty()) return;
    enqueue(Job{{QStringLiteral("init"), QStringLiteral("-q")}, [this](int code, const QByteArray &, const QByteArray &err) {
                    if (code != 0) { emit operationFinished(false, QString::fromUtf8(err).trimmed()); return; }
                    setRoot(m_folder);
                }, false, QString()});
}

QString GitRepo::relativePath(const QString &absPath) const
{
    if (m_root.isEmpty() || absPath.isEmpty()) return {};
    for (const QString &r : {m_alias, m_root})
        if (!r.isEmpty() && absPath.startsWith(r + QLatin1Char('/'))) return absPath.mid(r.size() + 1);
    // Reached through some other symlink: compare real paths.
    QFileInfo fi(absPath);
    QString real = fi.exists() ? fi.canonicalFilePath() : QString();
    if (real.isEmpty()) {
        const QString dir = QFileInfo(fi.absolutePath()).canonicalFilePath();
        if (!dir.isEmpty()) real = dir + QLatin1Char('/') + fi.fileName();
    }
    if (real.startsWith(m_root + QLatin1Char('/'))) return real.mid(m_root.size() + 1);
    return {};
}

void GitRepo::setRoot(const QString &folder)
{
    m_folder = folder;
    m_ready = false;
    m_isRepo = false;
    ++m_generation;           // results of the previous folder's jobs are dropped
    m_lanes[0].queue.clear(); // and its queued commands never run here
    m_lanes[1].queue.clear();
    m_root.clear();
    m_alias.clear();
    m_gitDir.clear();
    m_indexFingerprint.clear();
    m_branch.clear();
    m_status.clear();
    m_folderStatus.clear();
    ++m_revision;
    m_changes->setEntries(QString(), {});
    if (!m_watcher.files().isEmpty()) m_watcher.removePaths(m_watcher.files());
    if (!m_watcher.directories().isEmpty()) m_watcher.removePaths(m_watcher.directories());
    emit stateChanged();
    emit statusChanged();
    emit indexChanged();
    emit busyChanged();
    if (m_git.isEmpty() || folder.isEmpty() || !QFileInfo(folder).isDir()) {
        m_ready = true;
        emit stateChanged();
        return;
    }
    enqueue(Job{{QStringLiteral("rev-parse"), QStringLiteral("--show-toplevel"), QStringLiteral("--absolute-git-dir")},
                [this](int code, const QByteArray &out, const QByteArray &) {
                    const QStringList lines = QString::fromUtf8(out).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                    m_isRepo = code == 0 && lines.size() >= 2;
                    if (m_isRepo) {
                        const QString top = QDir::cleanPath(lines.at(0));
                        m_root = QFileInfo(top).canonicalFilePath();
                        if (m_root.isEmpty()) m_root = top;
                        m_gitDir = QDir::cleanPath(lines.at(1));
                        // Where the top level sits under the path the user opened (it may be a symlink).
                        const QString folder = QDir::cleanPath(m_folder);
                        const QString realFolder = QFileInfo(folder).canonicalFilePath();
                        m_alias = m_root;
                        if (!realFolder.isEmpty() && (realFolder == m_root || realFolder.startsWith(m_root + QLatin1Char('/')))) {
                            const int depth = realFolder.mid(m_root.size()).count(QLatin1Char('/'));
                            QString a = folder;
                            for (int i = 0; i < depth; ++i) a = QFileInfo(a).path();
                            m_alias = a;
                        }
                    }
                    m_ready = true;
                    emit stateChanged();
                    if (m_isRepo) { watchGitDir(); refresh(); }
                }, false, QString()});
}

void GitRepo::watchGitDir()
{
    const QString gitDir = m_gitDir.isEmpty() ? m_root + QStringLiteral("/.git") : m_gitDir;
    for (const QString &f : {QStringLiteral("/index"), QStringLiteral("/HEAD")})
        if (QFileInfo::exists(gitDir + f)) m_watcher.addPath(gitDir + f);
    if (QFileInfo(gitDir + QStringLiteral("/refs/heads")).isDir()) m_watcher.addPath(gitDir + QStringLiteral("/refs/heads"));
    if (QFileInfo(gitDir).isDir()) m_watcher.addPath(gitDir);  // index.lock / atomic index replace
}

void GitRepo::enqueue(Job job)
{
    job.cwd = m_root.isEmpty() ? m_folder : m_root;
    job.generation = m_generation;
    const int lane = job.network ? 1 : 0;
    m_lanes[lane].queue.append(std::move(job));
    if (!m_lanes[lane].running) runNext(lane);
    emit busyChanged();
}

void GitRepo::runNext(int lane)
{
    Lane &L = m_lanes[lane];
    if (L.running || L.queue.isEmpty()) { emit busyChanged(); return; }
    Job job = L.queue.takeFirst();
    L.running = true;
    auto *p = new QProcess(this);
    p->setWorkingDirectory(job.cwd);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    env.insert(QStringLiteral("GIT_OPTIONAL_LOCKS"), QStringLiteral("0"));
    env.insert(QStringLiteral("GIT_LITERAL_PATHSPECS"), QStringLiteral("1"));  // "f[1].txt" is a name, not a glob
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    p->setProcessEnvironment(env);
    // No controlling terminal: ssh and pinentry can't stall on a tty Editori was started from.
    p->setChildProcessModifier([] { ::setsid(); });
    auto finished = std::make_shared<bool>(false);
    auto finish = [this, p, job, lane, finished](int code, const QByteArray &out, const QByteArray &err) {
        if (*finished) return;
        *finished = true;
        p->deleteLater();
        m_lanes[lane].running = false;
        const bool current = job.generation == m_generation;
        if (current && job.done) job.done(code, out, err);
        if (current && job.mutating) refresh();
        runNext(lane);
    };
    connect(p, &QProcess::finished, this, [p, finish](int code, QProcess::ExitStatus st) {
        finish(st == QProcess::NormalExit ? code : -1, p->readAllStandardOutput(), p->readAllStandardError());
    });
    connect(p, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) finish(-1, QByteArray(), QByteArrayLiteral("git could not be started"));
    });
    if (job.network) {
        auto *t = new QTimer(p);
        t->setSingleShot(true);
        connect(t, &QTimer::timeout, this, [this, p, finish] {
            p->disconnect(this);
            p->kill();
            finish(-1, QByteArray(), tr("Timed out after %1 s (waiting for a password or an unreachable remote?)")
                                         .arg(m_networkTimeout / 1000).toUtf8());
        });
        t->start(m_networkTimeout);
    }
    QStringList args{QStringLiteral("-c"), QStringLiteral("core.quotepath=off"), QStringLiteral("-c"), QStringLiteral("color.ui=false")};
    p->start(m_git, args + job.args);
}

void GitRepo::refresh()
{
    if (!m_isRepo) return;
    for (const Job &j : m_lanes[0].queue) if (j.label == QLatin1String("status")) return;  // one pending is enough
    runStatus();
}

void GitRepo::runStatus()
{
    enqueue(Job{{QStringLiteral("status"), QStringLiteral("--porcelain=v2"), QStringLiteral("--branch"),
                 QStringLiteral("-z"), QStringLiteral("-uall")},
                [this](int code, const QByteArray &out, const QByteArray &) { if (code == 0) parseStatus(out); },
                false, QStringLiteral("status")});
}

void GitRepo::parseStatus(const QByteArray &out)
{
    QVector<GitChanges::Entry> staged, work;
    QHash<QString, QString> status;
    QString branch;
    int ahead = 0, behind = 0;
    bool upstream = false, hasHead = true;
    QString oid;
    const QList<QByteArray> recs = out.split('\0');
    auto letter = [](char c) { return c == '.' ? QString() : QString(QChar(c == 'T' ? 'M' : c)); };
    for (int i = 0; i < recs.size(); ++i) {
        const QByteArray &r = recs.at(i);
        if (r.isEmpty()) continue;
        if (r.startsWith("# branch.head ")) {
            branch = QString::fromUtf8(r.mid(14));
        } else if (r.startsWith("# branch.oid ")) {
            oid = QString::fromUtf8(r.mid(13));
            hasHead = oid != QLatin1String("(initial)");
        } else if (r.startsWith("# branch.upstream ")) {
            upstream = true;
        } else if (r.startsWith("# branch.ab ")) {
            const QList<QByteArray> ab = r.mid(12).split(' ');
            if (ab.size() == 2) { ahead = ab[0].mid(1).toInt(); behind = ab[1].mid(1).toInt(); }
        } else if (r.startsWith("1 ") || r.startsWith("2 ") || r.startsWith("u ")) {
            const bool renamed = r.startsWith("2 ");
            const bool conflict = r.startsWith("u ");
            // fields before the path: 1 -> 8, 2 -> 9, u -> 10
            const int skip = renamed ? 9 : conflict ? 10 : 8;
            int pos = 0;
            for (int f = 0; f < skip && pos >= 0; ++f) pos = r.indexOf(' ', pos) + 1;
            const QString path = QString::fromUtf8(r.mid(pos));
            QString orig;
            if (renamed && i + 1 < recs.size()) orig = QString::fromUtf8(recs.at(++i));
            const char x = r.at(2), y = r.at(3);
            if (conflict) {
                work.append({path, QString(), QStringLiteral("C"), false});
                status.insert(path, QStringLiteral("C"));
                continue;
            }
            if (x != '.') staged.append({path, orig, letter(x), true});
            if (y != '.') work.append({path, QString(), letter(y), false});
            status.insert(path, y != '.' ? letter(y) : letter(x));
        } else if (r.startsWith("? ")) {
            const QString path = QString::fromUtf8(r.mid(2));
            work.append({path, QString(), QStringLiteral("U"), false});
            status.insert(path, QStringLiteral("U"));
        }
    }
    auto byPath = [](const GitChanges::Entry &a, const GitChanges::Entry &b) { return a.rel < b.rel; };
    std::sort(staged.begin(), staged.end(), byPath);
    std::sort(work.begin(), work.end(), byPath);
    m_changes->setEntries(m_alias.isEmpty() ? m_root : m_alias, staged + work);
    m_status = status;
    // Roll file statuses up to their folders: conflicts > deletions > modifications > untracked/added.
    auto rank = [](const QString &s) { return s == QLatin1String("C") ? 4 : s == QLatin1String("D") ? 3 : s == QLatin1String("M") || s == QLatin1String("R") ? 2 : 1; };
    m_folderStatus.clear();
    for (auto it = status.cbegin(); it != status.cend(); ++it) {
        QString dir = it.key();
        while (dir.contains(QLatin1Char('/'))) {
            dir = dir.section(QLatin1Char('/'), 0, -2);
            const QString cur = m_folderStatus.value(dir);
            if (cur.isEmpty() || rank(it.value()) > rank(cur)) m_folderStatus.insert(dir, it.value());
        }
    }
    ++m_revision;
    m_branch = branch == QLatin1String("(detached)") ? QStringLiteral("detached") : branch;
    m_ahead = ahead;
    m_behind = behind;
    m_hasUpstream = upstream;
    m_hasHead = hasHead;
    // Index file stamp + HEAD commit: when neither moved, gutter bases are still current.
    const QFileInfo idx((m_gitDir.isEmpty() ? m_root + QStringLiteral("/.git") : m_gitDir) + QStringLiteral("/index"));
    const QString fp = oid + QLatin1Char('|') + QString::number(idx.exists() ? idx.lastModified().toMSecsSinceEpoch() : 0)
                       + QLatin1Char('|') + QString::number(idx.size());
    const bool indexMoved = fp != m_indexFingerprint;
    if (indexMoved) { m_indexFingerprint = fp; ++m_indexRevision; }
    emit stateChanged();
    emit statusChanged();
    if (indexMoved) emit indexChanged();
}

// ---------- operations ----------

static QStringList withPaths(QStringList args, const QStringList &rels)
{
    args << QStringLiteral("--");
    args += rels;
    return args;
}

void GitRepo::stage(const QStringList &rels)
{
    if (!m_isRepo || rels.isEmpty()) return;
    enqueue(Job{withPaths({QStringLiteral("add"), QStringLiteral("-A")}, rels),
                [this](int code, const QByteArray &, const QByteArray &err) {
                    if (code != 0) emit operationFinished(false, QString::fromUtf8(err).trimmed());
                }, true, QString()});
}

void GitRepo::unstage(const QStringList &rels)
{
    if (!m_isRepo || rels.isEmpty()) return;
    const QStringList args = m_hasHead ? withPaths({QStringLiteral("reset"), QStringLiteral("-q"), QStringLiteral("HEAD")}, rels)
                                       : withPaths({QStringLiteral("rm"), QStringLiteral("--cached"), QStringLiteral("-r"), QStringLiteral("-q")}, rels);
    enqueue(Job{args, [this](int code, const QByteArray &, const QByteArray &err) {
                    if (code != 0) emit operationFinished(false, QString::fromUtf8(err).trimmed());
                }, true, QString()});
}

void GitRepo::stageAll()
{
    if (!m_isRepo) return;
    enqueue(Job{{QStringLiteral("add"), QStringLiteral("-A")}, nullptr, true, QString()});
}

void GitRepo::unstageAll()
{
    QStringList rels;
    for (const auto &e : m_changes->entries()) {
        if (!e.staged) continue;
        rels << e.rel;
        if (!e.orig.isEmpty()) rels << e.orig;
    }
    unstage(rels);
}

void GitRepo::discard(const QStringList &rels)
{
    if (!m_isRepo || rels.isEmpty()) return;
    QStringList tracked;
    for (const QString &rel : rels) {
        if (m_status.value(rel) == QLatin1String("U")) {
            QFile::remove(m_root + QLatin1Char('/') + rel);   // untracked: delete (confirmed in the UI)
        } else {
            tracked << rel;
        }
    }
    if (tracked.isEmpty()) { refresh(); return; }
    // Restore the working tree from the index (keeps staged changes, like VS Code's discard).
    enqueue(Job{withPaths({QStringLiteral("checkout"), QStringLiteral("-q")}, tracked),
                [this](int code, const QByteArray &, const QByteArray &err) {
                    if (code != 0) emit operationFinished(false, QString::fromUtf8(err).trimmed());
                }, true, QString()});
}

void GitRepo::commit(const QString &message, bool amend)
{
    if (!m_isRepo) return;
    if (message.trimmed().isEmpty() && !amend) {
        emit operationFinished(false, tr("Write a commit message first."));
        return;
    }
    QStringList args{QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), message};
    if (amend) args << QStringLiteral("--amend");
    if (amend && message.trimmed().isEmpty()) { args = {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("--amend"), QStringLiteral("--no-edit")}; }
    enqueue(Job{args, [this](int code, const QByteArray &out, const QByteArray &err) {
                    QString msg = QString::fromUtf8(err + out).trimmed();
                    if (code == 0) msg = tr("Committed");
                    emit operationFinished(code == 0, msg);
                }, true, QString()});
}

void GitRepo::listBranches()
{
    if (!m_isRepo) { emit branchesReady({}, {}); return; }
    enqueue(Job{{QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname)"), QStringLiteral("refs/heads"),
                 QStringLiteral("refs/remotes")},
                [this](int, const QByteArray &out, const QByteArray &) {
                    QStringList local, remote;
                    for (const QByteArray &l : out.split('\n')) {
                        const QString ref = QString::fromUtf8(l.trimmed());
                        if (ref.startsWith(QLatin1String("refs/heads/"))) local << ref.mid(11);
                        else if (ref.startsWith(QLatin1String("refs/remotes/")) && !ref.endsWith(QLatin1String("/HEAD")))
                            remote << ref.mid(13);
                    }
                    emit branchesReady(local, remote);
                }, false, QString()});
}

void GitRepo::checkout(const QString &branch)
{
    if (!m_isRepo || branch.isEmpty()) return;
    auto run = [this, branch](const QStringList &args) {
        enqueue(Job{args, [this, branch](int code, const QByteArray &, const QByteArray &err) {
                        emit operationFinished(code == 0, code == 0 ? tr("Switched to %1").arg(branch) : QString::fromUtf8(err).trimmed());
                    }, true, QString()});
    };
    // The trailing "--" makes git treat the name as a branch only: never restore a file of that name.
    if (!branch.contains(QLatin1Char('/'))) { run({QStringLiteral("checkout"), QStringLiteral("-q"), branch, QStringLiteral("--")}); return; }
    // Could be a local branch with a slash, or a remote-tracking one: ask git which.
    enqueue(Job{{QStringLiteral("show-ref"), QStringLiteral("--verify"), QStringLiteral("-q"), QStringLiteral("refs/heads/") + branch},
                [run, branch](int code, const QByteArray &, const QByteArray &) {
                    if (code == 0) run({QStringLiteral("checkout"), QStringLiteral("-q"), branch, QStringLiteral("--")});
                    else run({QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("--track"), branch, QStringLiteral("--")});
                }, false, QString()});
}

void GitRepo::createBranch(const QString &name)
{
    if (!m_isRepo || name.trimmed().isEmpty()) return;
    enqueue(Job{{QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("-b"), name.trimmed()},
                [this, name](int code, const QByteArray &, const QByteArray &err) {
                    emit operationFinished(code == 0, code == 0 ? tr("Created branch %1").arg(name) : QString::fromUtf8(err).trimmed());
                }, true, QString()});
}

void GitRepo::pull()
{
    if (!m_isRepo) return;
    enqueue(Job{{QStringLiteral("pull"), QStringLiteral("--no-edit")},
                [this](int code, const QByteArray &out, const QByteArray &err) {
                    emit operationFinished(code == 0, code == 0 ? tr("Pulled") : QString::fromUtf8(err + out).trimmed());
                }, true, QStringLiteral("pull"), true});
}

void GitRepo::push()
{
    if (!m_isRepo) return;
    QStringList args{QStringLiteral("push")};
    if (!m_hasUpstream) args << QStringLiteral("-u") << QStringLiteral("origin") << QStringLiteral("HEAD");
    enqueue(Job{args, [this](int code, const QByteArray &out, const QByteArray &err) {
                    emit operationFinished(code == 0, code == 0 ? tr("Pushed") : QString::fromUtf8(err + out).trimmed());
                }, true, QStringLiteral("push"), true});
}

void GitRepo::readBlob(const QString &spec, std::function<void(bool, const QByteArray &)> done)
{
    if (!m_isRepo) { done(false, QByteArray()); return; }
    enqueue(Job{{QStringLiteral("show"), spec}, [done](int code, const QByteArray &out, const QByteArray &) {
                    done(code == 0, out);
                }, false, QString()});
}

#include "moc_gitrepo.cpp"
