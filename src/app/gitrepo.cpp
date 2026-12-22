#include "gitrepo.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QDateTime>
#include <unistd.h>
#include <memory>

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
    case SectionRole: return e.status == QLatin1String("C") ? QStringLiteral("Merge Conflicts") : e.staged ? QStringLiteral("Staged Changes") : QStringLiteral("Changes");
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

int GitRepo::conflictCount() const
{
    int n = 0;
    for (const auto &e : m_changes->entries()) n += e.status == QLatin1String("C");
    return n;
}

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
    m_lanes[2].queue.clear();
    m_operation.clear();
    m_headOid.clear();
    m_commonDir.clear();
    m_stashStamp.clear();
    m_amending = m_mergeDraft = m_canContinue = false;
    m_amendOid.clear();
    m_draftBefore.clear();
    if (!m_draft.isEmpty()) { m_draft.clear(); emit draftChanged(); }
    if (!m_stashes.isEmpty()) { m_stashes.clear(); emit stashesChanged(); }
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
    enqueue(Job{{QStringLiteral("rev-parse"), QStringLiteral("--show-toplevel"), QStringLiteral("--absolute-git-dir"), QStringLiteral("--git-common-dir")},
                [this](int code, const QByteArray &out, const QByteArray &) {
                    const QStringList lines = QString::fromUtf8(out).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                    m_isRepo = code == 0 && lines.size() >= 2;
                    if (m_isRepo) {
                        const QString top = QDir::cleanPath(lines.at(0));
                        m_root = QFileInfo(top).canonicalFilePath();
                        if (m_root.isEmpty()) m_root = top;
                        m_gitDir = QDir::cleanPath(lines.at(1));
                        m_commonDir = lines.size() > 2 ? QDir(m_folder).absoluteFilePath(lines.at(2)) : m_gitDir;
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

bool GitRepo::isTopLevel() const { return m_isRepo && QFileInfo(m_folder).canonicalFilePath() == m_root; }

void GitRepo::retire()
{
    m_retired = true;
    disconnect();
    ++m_generation;
    for (Lane &l : m_lanes) l.queue.clear();
    m_refreshTimer.stop();
    m_watcher.disconnect();
    for (const Lane &l : m_lanes) if (l.running) return;   // see runNext()
    deleteLater();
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
    const int lane = job.slow ? 2 : job.network ? 1 : 0;
    if (job.front) m_lanes[lane].queue.prepend(std::move(job));
    else m_lanes[lane].queue.append(std::move(job));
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
    L.process = p;
    L.label = job.label;
    p->setWorkingDirectory(job.cwd);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    // Nobody is there to use an editor; the message git has ready is fine.
    env.insert(QStringLiteral("GIT_EDITOR"), QStringLiteral("true"));
    env.insert(QStringLiteral("GIT_SEQUENCE_EDITOR"), QStringLiteral("true"));
    env.insert(QStringLiteral("GIT_OPTIONAL_LOCKS"), QStringLiteral("0"));
    if (!job.patterns) env.insert(QStringLiteral("GIT_LITERAL_PATHSPECS"), QStringLiteral("1"));  // "f[1].txt" is a name, not a glob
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
        if (m_retired && !m_lanes[0].running && !m_lanes[1].running && !m_lanes[2].running) deleteLater();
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
    QStringList args{QStringLiteral("-c"), QStringLiteral("core.quotepath=off"), QStringLiteral("-c"), QStringLiteral("color.ui=false"),
                     QStringLiteral("-c"), QStringLiteral("log.showSignature=false")};
    p->start(m_git, args + job.args);
    if (!job.input.isEmpty()) p->write(job.input);
    p->closeWriteChannel();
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
            if (r.startsWith("1 ") && r.mid(5, 4) != "N..." && y == 'M' && r.at(6) == '.') continue;   // a submodule with changes inside: its own repository shows them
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
            if (path.endsWith(QLatin1Char('/'))) continue;   // another repository inside this one
            work.append({path, QString(), QStringLiteral("U"), false});
            status.insert(path, QStringLiteral("U"));
        }
    }
    auto byPath = [](const GitChanges::Entry &a, const GitChanges::Entry &b) { return a.rel < b.rel; };
    std::sort(staged.begin(), staged.end(), byPath);
    std::sort(work.begin(), work.end(), byPath);
    QVector<GitChanges::Entry> conflicts;
    for (const auto &e : std::as_const(work)) if (e.status == QLatin1String("C")) conflicts << e;
    work.erase(std::remove_if(work.begin(), work.end(), [](const GitChanges::Entry &e) { return e.status == QLatin1String("C"); }), work.end());
    m_changes->setEntries(m_alias.isEmpty() ? m_root : m_alias, conflicts + staged + work);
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
    m_headOid = hasHead ? oid : QString();
    auto exists = [this](const char *f) { return QFileInfo::exists(gitPath(f)); };
    const QString before = m_operation;
    m_canContinue = true;
    if (exists("rebase-apply/applying")) m_operation = QStringLiteral("am");
    else if (exists("rebase-merge") || exists("rebase-apply")) m_operation = QStringLiteral("rebase");
    else {
        m_canContinue = false;
        m_operation = exists("MERGE_HEAD") ? QStringLiteral("merge") : exists("CHERRY_PICK_HEAD") ? QStringLiteral("cherry-pick") : exists("REVERT_HEAD") ? QStringLiteral("revert") : QString();
        QFile todo(gitPath("sequencer/todo"));   // more of them to go
        if (m_operation.isEmpty() && todo.open(QIODevice::ReadOnly)) {
            m_operation = todo.readLine().startsWith("revert") ? QStringLiteral("revert") : QStringLiteral("cherry-pick");
            m_canContinue = true;
        }
    }
    if (m_amending && (m_headOid != m_amendOid || !m_operation.isEmpty())) cancelAmend();   // that commit isn't the last one any more, or a merge began
    if (m_operation != before) {
        // Git has a message ready for the commit that ends a merge; offer it, and take it back if it's over.
        if (!m_operation.isEmpty() && !m_canContinue && m_draft.trimmed().isEmpty()) {
            QFile f(gitPath("MERGE_MSG"));
            QStringList lines;
            if (f.open(QIODevice::ReadOnly))
                for (const QString &l : QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'))) if (!l.startsWith(QLatin1Char('#'))) lines << l;
            m_mergeDraft = true;
            setDraft(lines.join(QLatin1Char('\n')).trimmed());
        } else if (m_operation.isEmpty() && m_mergeDraft) {
            m_mergeDraft = false;
            setDraft(QString());
        }
    }
    loadStashes();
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
    // By name rather than "everything": a conflicted file isn't resolved by this, and a repository
    // inside this one doesn't get swallowed.
    QByteArray names;
    for (const auto &e : m_changes->entries())
        if (!e.staged && e.status != QLatin1String("C")) names += e.rel.toUtf8() + '\0';
    if (names.isEmpty()) return;
    Job j{{QStringLiteral("add"), QStringLiteral("-A"), QStringLiteral("--pathspec-from-file=-"), QStringLiteral("--pathspec-file-nul")},
          [this](int code, const QByteArray &, const QByteArray &err) { if (code != 0) emit operationFinished(false, QString::fromUtf8(err).trimmed()); }, true, QString()};
    j.input = names;
    enqueue(j);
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
            if (m_status.value(rel) == QLatin1String("A")) {   // only announced with "add -N": git has no version to go back to
                emit operationFinished(false, tr("%1 is new, so there's nothing to go back to. Delete it in the file tree if you don't need it.").arg(rel));
                continue;
            }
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
    amend = amend || m_amending;
    if (conflictCount() > 0) { emit operationFinished(false, tr("Resolve the conflicts first, then stage those files.")); return; }
    if (message.trimmed().isEmpty() && !amend) {
        emit operationFinished(false, tr("Write a commit message first."));
        return;
    }
    QStringList args{QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), message};
    if (amend) args << QStringLiteral("--amend");
    if (amend && message.trimmed().isEmpty()) { args = {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("--amend"), QStringLiteral("--no-edit")}; }
    if (!m_amending) { runCommit(args, message, amend); return; }
    // Something else may have moved the branch since; never rewrite another commit than the one shown.
    enqueue(Job{{QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("-q"), QStringLiteral("HEAD")},
                [this, args, message, oid = m_amendOid](int, const QByteArray &out, const QByteArray &) {
                    if (QString::fromLatin1(out).trimmed() == oid) { runCommit(args, message, true); return; }
                    cancelAmend();
                    emit operationFinished(false, tr("The last commit isn't the one you were amending any more, so nothing was changed."));
                    refresh();
                }, false, QString()});
}

void GitRepo::runCommit(const QStringList &args, const QString &message, bool amend)
{
    Job j{args, [this, message, amend](int code, const QByteArray &out, const QByteArray &err) {
              if (code == 0) {
                  const QString next = m_amending ? m_draftBefore : QString();
                  m_amending = m_mergeDraft = false;
                  m_draftBefore.clear();
                  if (m_draft == message) m_draft = next;   // unless the next one was begun meanwhile
                  emit draftChanged();
              }
              report(code, out, err, amend ? tr("Amended") : tr("Committed"));
          }, true, QString()};
    j.front = amend;
    enqueue(j);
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


// ---------- more operations ----------

void GitRepo::report(int code, const QByteArray &out, const QByteArray &err, const QString &success)
{
    QString msg = success;
    if (code != 0) {
        msg = QString::fromUtf8(err + out).trimmed();
        if (msg.contains(QLatin1String("CONFLICT")) || msg.contains(QLatin1String("onflicts")))
            msg = tr("There are conflicts to resolve. The files are listed under Merge Conflicts.");
        else if (msg.isEmpty()) msg = tr("Git couldn't do that.");
    }
    emit operationFinished(code == 0, msg);
}

void GitRepo::fetch()
{
    if (!m_isRepo) return;
    enqueue(Job{{QStringLiteral("fetch"), QStringLiteral("--all"), QStringLiteral("-q")},
                [this](int code, const QByteArray &out, const QByteArray &err) { report(code, out, err, tr("Fetched")); },
                true, QStringLiteral("fetch"), true});
}

void GitRepo::mergeBranch(const QString &name)
{
    if (!m_isRepo || name.isEmpty()) return;
    // By its full name: a tag may be called the same.
    enqueue(Job{{QStringLiteral("show-ref"), QStringLiteral("--verify"), QStringLiteral("-q"), QStringLiteral("refs/heads/") + name},
                [this, name](int local, const QByteArray &, const QByteArray &) {
                    // The message git would write for the short name.
                    QString message = (local == 0 ? QStringLiteral("Merge branch '%1'") : QStringLiteral("Merge remote-tracking branch '%1'")).arg(name);
                    if (m_branch != QLatin1String("main") && m_branch != QLatin1String("master") && m_branch != QLatin1String("detached")) message += QStringLiteral(" into ") + m_branch;
                    Job j{{QStringLiteral("merge"), QStringLiteral("-m"), message, (local == 0 ? QStringLiteral("refs/heads/") : QStringLiteral("refs/remotes/")) + name},
                          [this, name](int code, const QByteArray &out, const QByteArray &err) { report(code, out, err, tr("Merged %1").arg(name)); }, true, QString()};
                    j.front = true;
                    enqueue(j);
                }, false, QString()});
}

void GitRepo::beginAmend()
{
    if (!m_isRepo || m_amending) return;
    if (!m_hasHead) { emit operationFinished(false, tr("There's no commit to amend yet.")); return; }
    if (!m_operation.isEmpty()) { emit operationFinished(false, tr("Finish the %1 first.").arg(m_operation)); return; }
    enqueue(Job{{QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%H%n%B")}, [this](int code, const QByteArray &out, const QByteArray &) {
                    const int nl = out.indexOf('\n');
                    if (code != 0 || nl < 0 || m_amending) return;
                    m_amending = true;
                    m_amendOid = QString::fromLatin1(out.left(nl));
                    m_draftBefore = m_draft;
                    m_draft = QString::fromUtf8(out.mid(nl + 1)).trimmed();
                    emit draftChanged();
                }, false, QString()});
}

void GitRepo::cancelAmend()
{
    if (!m_amending) return;
    m_amending = false;
    m_draft = m_draftBefore;
    m_draftBefore.clear();
    emit draftChanged();
}

void GitRepo::undoCommit()
{
    if (!m_isRepo) return;
    cancelAmend();
    if (!m_operation.isEmpty()) { emit operationFinished(false, tr("Finish the %1 first.").arg(m_operation)); return; }
    enqueue(Job{{QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%P%n%B")}, [this](int code, const QByteArray &out, const QByteArray &) {
                    const int nl = out.indexOf('\n');
                    const QString message = QString::fromUtf8(out.mid(nl + 1)).trimmed();
                    if (code != 0 || nl <= 0) { emit operationFinished(false, tr("The first commit can't be undone.")); return; }
                    if (out.left(nl).contains(' ')) { emit operationFinished(false, tr("The last commit is a merge. Undoing it would forget what was merged, so Editori leaves it alone.")); return; }
                    Job reset{{QStringLiteral("reset"), QStringLiteral("--soft"), QStringLiteral("HEAD~1")},
                              [this, message](int c, const QByteArray &o, const QByteArray &e) {
                                  if (c == 0 && m_draft.trimmed().isEmpty()) setDraft(message);
                                  report(c, o, e, tr("Commit undone"));
                              }, true, QString()};
                    reset.front = true;
                    enqueue(reset);
                }, false, QString()});
}

void GitRepo::abortOperation()
{
    if (m_operation.isEmpty()) return;
    enqueue(Job{{m_operation, QStringLiteral("--abort")}, [this, op = m_operation](int code, const QByteArray &out, const QByteArray &err) {
                    report(code, out, err, tr("Stopped the %1").arg(op));
                }, true, QString()});
}

void GitRepo::continueOperation()
{
    if (m_operation.isEmpty()) return;
    if (conflictCount() > 0) { emit operationFinished(false, tr("Resolve the conflicts first, then stage those files.")); return; }
    enqueue(Job{{m_operation, QStringLiteral("--continue")},
                [this](int code, const QByteArray &out, const QByteArray &err) { report(code, out, err, tr("Continued")); }, true, QString()});
}

void GitRepo::takeSide(const QString &rel, bool ours)
{
    if (!m_isRepo || m_status.value(rel) != QLatin1String("C")) return;
    enqueue(Job{{QStringLiteral("checkout"), ours ? QStringLiteral("--ours") : QStringLiteral("--theirs"), QStringLiteral("--"), rel},
                [this, rel](int code, const QByteArray &, const QByteArray &err) {
                    if (code != 0) { emit operationFinished(false, tr("That side deleted the file. Stage it to keep the file, or delete it and stage that.") + QLatin1Char('\n') + QString::fromUtf8(err).trimmed()); return; }
                    stage({rel});
                }, true, QString()});
}

// ---------- stashes ----------

void GitRepo::loadStashes()
{
    const QFileInfo log(m_commonDir + QStringLiteral("/logs/refs/stash"));
    const QFileInfo tables(m_commonDir + QStringLiteral("/reftable/tables.list"));   // the newer way to store branches and stashes
    const QString stamp = tables.exists() ? QString::number(tables.lastModified().toMSecsSinceEpoch()) : log.exists() ? QString::number(log.lastModified().toMSecsSinceEpoch()) + QLatin1Char('|') + QString::number(log.size()) : QStringLiteral("none");
    if (stamp == m_stashStamp) return;
    m_stashStamp = stamp;
    enqueue(Job{{QStringLiteral("stash"), QStringLiteral("list"), QStringLiteral("-z"), QStringLiteral("--format=%gd%x1f%H%x1f%gs%x1f%ct")},
                [this](int, const QByteArray &out, const QByteArray &) {
                    m_stashes.clear();
                    for (const QByteArray &rec : out.split('\0')) {
                        const QStringList f = QString::fromUtf8(rec).split(QChar(0x1f));
                        if (f.size() == 4) m_stashes << QVariantMap{{QStringLiteral("ref"), f.at(0)}, {QStringLiteral("oid"), f.at(1)}, {QStringLiteral("text"), f.at(2)}, {QStringLiteral("when"), f.at(3).toLongLong()}};
                    }
                    emit stashesChanged();
                }, false, QString()});
}

void GitRepo::stash(const QString &message)
{
    if (!m_isRepo) return;
    if (m_changes->entries().isEmpty()) { emit operationFinished(false, tr("There are no changes to stash.")); return; }
    if (!m_hasHead) { emit operationFinished(false, tr("Stashing needs at least one commit.")); return; }
    QStringList args{QStringLiteral("stash"), QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("--include-untracked")};
    if (!message.trimmed().isEmpty()) args << QStringLiteral("-m") << message.trimmed();
    Job j{args, [this](int code, const QByteArray &out, const QByteArray &err) { report(code, out, err, tr("Stashed")); }, true, QString()};
    j.patterns = true;
    enqueue(j);
}

void GitRepo::useStash(const QString &ref, const QString &oid, const QString &action)
{
    if (!m_isRepo) return;
    enqueue(Job{{QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("-q"), ref}, [this, ref, oid, action](int, const QByteArray &out, const QByteArray &) {
                    if (QString::fromUtf8(out).trimmed() != oid) {   // the numbers shift when one is added or removed
                        emit operationFinished(false, tr("The stashes have changed. Try again with the updated list."));
                        m_stashStamp.clear();
                        refresh();
                        return;
                    }
                    Job j{{QStringLiteral("stash"), action, QStringLiteral("-q"), ref}, [this, action](int code, const QByteArray &o, const QByteArray &e) {
                              report(code, o, e, action == QLatin1String("drop") ? tr("Stash deleted") : tr("Stash applied"));
                          }, true, QString()};
                    j.front = true;
                    j.patterns = true;
                    enqueue(j);
                }, false, QString()});
}

void GitRepo::listCommitFiles(const QString &oid)
{
    listFiles(oid, [this, oid](const QVariantList &files) { emit commitFilesReady(oid, files); });
}

void GitRepo::listStashFiles(const QString &oid)
{
    listFiles(oid, [this, oid](QVariantList files) {
        read({QStringLiteral("ls-tree"), QStringLiteral("-r"), QStringLiteral("-z"), QStringLiteral("--name-only"), oid + QStringLiteral("^3")}, {}, [this, oid, files](bool, const QByteArray &out) mutable {
            for (const QByteArray &rel : out.split('\0'))
                if (!rel.isEmpty()) files << QVariantMap{{QStringLiteral("rel"), QString::fromUtf8(rel)}, {QStringLiteral("orig"), QString()}, {QStringLiteral("status"), QStringLiteral("U")}, {QStringLiteral("oid"), oid + QStringLiteral("^3")}};
            emit commitFilesReady(oid, files);
        });
    });
}

void GitRepo::listFiles(const QString &oid, std::function<void(const QVariantList &)> done)
{
    read({QStringLiteral("show"), QStringLiteral("-m"), QStringLiteral("--first-parent"), QStringLiteral("--format="), QStringLiteral("--name-status"),
          QStringLiteral("-z"), QStringLiteral("-M"), oid}, {}, [oid, done](bool, const QByteArray &out) {
        QVariantList files;
        const QList<QByteArray> t = out.split('\0');
        for (int i = 0; i + 1 < t.size();) {
            const QByteArray status = t.at(i++).trimmed();
            if (status.isEmpty()) continue;
            const bool two = status.at(0) == 'R' || status.at(0) == 'C';
            const QString first = QString::fromUtf8(t.value(i++));
            const QString rel = two ? QString::fromUtf8(t.value(i++)) : first;
            files << QVariantMap{{QStringLiteral("rel"), rel}, {QStringLiteral("orig"), two ? first : QString()}, {QStringLiteral("oid"), oid},
                                 {QStringLiteral("status"), QString(QLatin1Char(status.at(0) == 'C' ? 'A' : status.at(0) == 'T' ? 'M' : status.at(0)))}};
        }
        done(files);
    });
}

void GitRepo::read(const QStringList &args, const QByteArray &input, std::function<void(bool, const QByteArray &)> done, const QString &replaces)
{
    if (!m_isRepo) { done(false, {}); return; }
    if (!replaces.isEmpty()) {
        Lane &l = m_lanes[2];
        for (int i = l.queue.size() - 1; i >= 0; --i) if (l.queue.at(i).label == replaces) l.queue.removeAt(i);
        if (l.running && l.label == replaces && l.process) l.process->kill();
    }
    Job j{args, [done](int code, const QByteArray &out, const QByteArray &) { done(code == 0, out); }, false, replaces};
    j.input = input;
    j.slow = true;
    enqueue(j);
}

// ---------- part of a file ----------

void GitRepo::step(const QStringList &args, const QByteArray &input, std::function<void(const QByteArray &)> next, bool mayFail)
{
    Job j{args, [this, next, mayFail](int code, const QByteArray &out, const QByteArray &err) {
              if (code != 0 && !mayFail) { report(code, out, err, {}); return; }
              next(code == 0 ? out : QByteArray());
          }, false, QString()};
    j.input = input;
    j.front = true;
    enqueue(j);
}

void GitRepo::refuseFiltered(const QString &rel, std::function<void()> next)
{
    // What's staged of a file with a filter (LFS, encryption) isn't the text on screen.
    enqueue(Job{withPaths({QStringLiteral("check-attr"), QStringLiteral("-z"), QStringLiteral("filter")}, {rel}), [this, next](int, const QByteArray &out, const QByteArray &) {
                    const QByteArray value = out.split('\0').value(2);
                    if (value.isEmpty() || value == "unspecified" || value == "unset") next();
                    else emit operationFinished(false, tr("This file goes through a git filter (%1), so it can only be staged or discarded as a whole.").arg(QString::fromUtf8(value)));
                }, false, QString()});
}

void GitRepo::readForDiscard(const QString &rel, std::function<void(const QByteArray &)> done)
{
    if (!m_isRepo) return;
    refuseFiltered(rel, [=] {
        readIndexEntry(rel, [=](const QByteArray &mode, const QByteArray &index) {
            if (mode.isEmpty()) emit operationFinished(false, tr("This file isn't in git yet, so there's nothing to go back to."));
            else done(index);
        });
    });
}

void GitRepo::readIndexEntry(const QString &rel, IndexAnswer next)
{
    Job j{withPaths({QStringLiteral("ls-files"), QStringLiteral("-s"), QStringLiteral("-z")}, {rel}),
                [this, next](int code, const QByteArray &out, const QByteArray &err) {
                    if (code != 0) { report(code, out, err, {}); return; }
                    if (out.isEmpty()) { next({}, {}); return; }
                    const QList<QByteArray> f = out.left(out.indexOf('\t')).split(' ');
                    if (f.value(2) != "0") { emit operationFinished(false, tr("Resolve this file's conflicts first.")); return; }
                    if (!f.value(0).startsWith("100")) { emit operationFinished(false, tr("Only whole files can be staged here.")); return; }
                    step({QStringLiteral("cat-file"), QStringLiteral("blob"), QString::fromLatin1(f.value(1))}, {},
                         [next, mode = f.value(0)](const QByteArray &blob) { next(mode, blob); });
                }, false, QString()};
    j.front = true;   // always the step after refuseFiltered()
    enqueue(j);
}

void GitRepo::writeIndex(const QString &rel, const QByteArray &mode, const QByteArray &content)
{
    // An empty stdin has to stay possible: an empty file is a fine thing to stage.
    step({QStringLiteral("hash-object"), QStringLiteral("-w"), QStringLiteral("--no-filters"), QStringLiteral("--stdin")}, content, [this, rel, mode](const QByteArray &oid) {
        Job j{{QStringLiteral("update-index"), QStringLiteral("-z"), QStringLiteral("--index-info")},
              [this](int code, const QByteArray &out, const QByteArray &err) { if (code != 0) report(code, out, err, {}); }, true, QString()};
        j.input = mode + ' ' + oid.trimmed() + '\t' + rel.toUtf8() + '\0';
        j.front = true;
        enqueue(j);
    });
}

static QString staleText() { return GitRepo::tr("The file has changed in the meantime. Look at the updated changes and try again."); }

void GitRepo::stagePart(const QString &rel, const QByteArray &fileText, bool executable, Pick pick)
{
    if (!m_isRepo) return;
    refuseFiltered(rel, [=] {
        readIndexEntry(rel, [=](const QByteArray &indexMode, const QByteArray &index) {
            // Through git's own conversion first (line endings), so both sides are alike.
            step({QStringLiteral("hash-object"), QStringLiteral("-w"), QStringLiteral("--stdin"), QStringLiteral("--path=") + rel}, fileText, [=](const QByteArray &oid) {
                step({QStringLiteral("cat-file"), QStringLiteral("blob"), QString::fromLatin1(oid.trimmed())}, {}, [=](const QByteArray &work) {
                    GitParts::Selection sel;
                    if (!pick(GitParts::textLines(QString::fromUtf8(index)), GitParts::textLines(QString::fromUtf8(work)), &sel)) { emit operationFinished(false, staleText()); refresh(); return; }
                    if (sel.isEmpty()) return;
                    const QByteArray mode = !indexMode.isEmpty() ? indexMode : executable ? "100755" : "100644";
                    writeIndex(rel, mode, GitParts::composeBytes(index, work, sel, false));
                });
            });
        });
    });
}

void GitRepo::unstagePart(const QString &rel, Pick pick)
{
    if (!m_isRepo) return;
    refuseFiltered(rel, [=] {
        readIndexEntry(rel, [=](const QByteArray &indexMode, const QByteArray &index) {
            step(withPaths({QStringLiteral("ls-tree"), QStringLiteral("-z"), QStringLiteral("HEAD")}, {rel}), {}, [=](const QByteArray &entry) {
                const QByteArray headMode = entry.left(entry.indexOf(' '));
                if (!entry.isEmpty() && !headMode.startsWith("100")) { emit operationFinished(false, tr("Only whole files can be staged here.")); return; }
                step({QStringLiteral("cat-file"), QStringLiteral("blob"), QStringLiteral("HEAD:") + rel}, {}, [=](const QByteArray &head) {
                    GitParts::Selection sel;
                    const QStringList a = GitParts::textLines(QString::fromUtf8(head)), b = GitParts::textLines(QString::fromUtf8(index));
                    if (!pick(a, b, &sel)) { emit operationFinished(false, staleText()); refresh(); return; }
                    if (sel.isEmpty()) return;
                    if (GitParts::selectsAll(diffLines(a, b), sel)) { unstage({rel}); return; }   // also right for new and deleted files
                    writeIndex(rel, !indexMode.isEmpty() ? indexMode : !headMode.isEmpty() ? headMode : QByteArray("100644"), GitParts::composeBytes(head, index, sel, true));
                }, true);
            }, true);
        });
    });
}

#include "moc_gitrepo.cpp"
