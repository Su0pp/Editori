#pragma once
#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QStringList>
#include <QTimer>
#include <functional>
#include "gitparts.h"

// Changed files: conflicts, then staged, then working-tree changes (a file can appear in both).
class GitChanges : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles { RelRole = Qt::UserRole + 1, PathRole, NameRole, DirRole, StatusRole, StagedRole, SectionRole, SuffixRole, OrigRole };
    struct Entry { QString rel; QString orig; QString status; bool staged; };
    explicit GitChanges(QObject *parent = nullptr) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : m_entries.size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void setEntries(const QString &root, const QVector<Entry> &entries);
    const QVector<Entry> &entries() const { return m_entries; }
private:
    QString m_root;
    QVector<Entry> m_entries;
};

// A git working copy driven through the git command-line tool, asynchronously.
// Mutating operations run one at a time and are followed by a status refresh.
class GitRepo : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ isAvailable CONSTANT)
    Q_PROPERTY(bool ready READ isReady NOTIFY stateChanged)
    Q_PROPERTY(bool isRepo READ isRepo NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ isBusy NOTIFY busyChanged)
    Q_PROPERTY(QString root READ root NOTIFY stateChanged)
    Q_PROPERTY(QString branch READ branch NOTIFY stateChanged)
    Q_PROPERTY(int ahead READ ahead NOTIFY stateChanged)
    Q_PROPERTY(int behind READ behind NOTIFY stateChanged)
    Q_PROPERTY(bool hasUpstream READ hasUpstream NOTIFY stateChanged)
    Q_PROPERTY(int stagedCount READ stagedCount NOTIFY stateChanged)
    Q_PROPERTY(int changeCount READ changeCount NOTIFY stateChanged)
    Q_PROPERTY(QObject *changesModel READ changesObject CONSTANT)
    Q_PROPERTY(int conflictCount READ conflictCount NOTIFY stateChanged)
    // What git is in the middle of: "" or "merge", "rebase", "cherry-pick", "revert", "am".
    Q_PROPERTY(QString operation READ operation NOTIFY stateChanged)
    // Between the steps of a longer operation: the next move is "continue" rather than a commit.
    Q_PROPERTY(bool canContinue READ canContinue NOTIFY stateChanged)
    Q_PROPERTY(QString headOid READ headOid NOTIFY stateChanged)
    Q_PROPERTY(QString label READ label NOTIFY stateChanged)     // what to call it among others
    Q_PROPERTY(QVariantList stashes READ stashes NOTIFY stashesChanged)   // [{ref, oid, text, when}]
    // The commit message being written; each repository keeps its own.
    Q_PROPERTY(QString draft READ draft WRITE setDraft NOTIFY draftChanged)
    Q_PROPERTY(bool amending READ isAmending NOTIFY draftChanged)
    Q_PROPERTY(int statusRevision READ statusRevision NOTIFY statusChanged)
public:
    explicit GitRepo(QObject *parent = nullptr);

    void setRoot(const QString &folder);
    // Deletes itself, but not before what git is doing right now is finished.
    void retire();
    // The folder is the top of the repository, not just somewhere inside one.
    bool isTopLevel() const;
    bool isAvailable() const { return !m_git.isEmpty(); }
    bool isReady() const { return m_ready; }
    bool isRepo() const { return m_isRepo; }
    bool isBusy() const { return m_lanes[0].running || !m_lanes[0].queue.isEmpty() || m_lanes[1].running || !m_lanes[1].queue.isEmpty(); }
    void setNetworkTimeout(int ms) { m_networkTimeout = ms; }
    int indexRevision() const { return m_indexRevision; }
    QString root() const { return m_root; }
    QString branch() const { return m_branch; }
    int ahead() const { return m_ahead; }
    int behind() const { return m_behind; }
    bool hasUpstream() const { return m_hasUpstream; }
    int stagedCount() const;
    int changeCount() const;
    int conflictCount() const;
    QString operation() const { return m_operation; }
    bool canContinue() const { return m_canContinue; }
    QString headOid() const { return m_headOid; }
    QString label() const { return m_label; }
    void setLabel(const QString &l) { if (l != m_label) { m_label = l; emit stateChanged(); } }
    QVariantList stashes() const { return m_stashes; }
    QString draft() const { return m_draft; }
    void setDraft(const QString &d) { if (d != m_draft) { m_draft = d; emit draftChanged(); } }
    bool isAmending() const { return m_amending; }
    // The top level as the user reaches it (the opened folder may be a symlink).
    QString shownRoot() const { return m_alias.isEmpty() ? m_root : m_alias; }
    GitChanges *changes() const { return m_changes; }
    QObject *changesObject() const { return m_changes; }

    // Status letter for a path relative to the repo root ("" = clean). Working-tree status wins.
    Q_INVOKABLE QString fileStatus(const QString &rel) const;
    Q_INVOKABLE QString relativePath(const QString &absPath) const;
    // Strongest status of anything inside a folder ("M", "U", "D", "C" or "").
    Q_INVOKABLE QString folderStatus(const QString &relDir) const;
    int statusRevision() const { return m_revision; }
    Q_INVOKABLE void initRepo();

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void stage(const QStringList &rels);
    Q_INVOKABLE void unstage(const QStringList &rels);
    Q_INVOKABLE void stageAll();
    Q_INVOKABLE void unstageAll();
    Q_INVOKABLE void discard(const QStringList &rels);
    Q_INVOKABLE void commit(const QString &message, bool amend);
    Q_INVOKABLE void listBranches();
    Q_INVOKABLE void checkout(const QString &branch);
    Q_INVOKABLE void createBranch(const QString &name);
    Q_INVOKABLE void pull();
    Q_INVOKABLE void push();
    Q_INVOKABLE void fetch();
    Q_INVOKABLE void mergeBranch(const QString &name);
    // Amending: the last commit's message becomes the draft, and commit() replaces that commit.
    Q_INVOKABLE void beginAmend();
    Q_INVOKABLE void cancelAmend();
    Q_INVOKABLE void undoCommit();          // its changes stay staged, its message becomes the draft
    Q_INVOKABLE bool headIsPushed() const { return m_hasUpstream && m_ahead == 0; }
    Q_INVOKABLE void abortOperation();
    Q_INVOKABLE void continueOperation();
    Q_INVOKABLE void takeSide(const QString &rel, bool ours);   // resolves a whole conflicted file
    Q_INVOKABLE void stash(const QString &message);
    // action: "apply", "pop" or "drop". Refused if the list has moved since `oid` was shown.
    Q_INVOKABLE void useStash(const QString &ref, const QString &oid, const QString &action);
    // Files a commit (or stash) changed; answered by commitFilesReady().
    Q_INVOKABLE void listCommitFiles(const QString &oid);
    Q_INVOKABLE void listStashFiles(const QString &oid);   // with the untracked ones, which sit in a commit of their own

    // Stages or unstages part of a file. `pick` is given the two texts' lines as they are now and
    // says which to take; returning false means they aren't what the user was looking at.
    using Pick = std::function<bool(const QStringList &oldLines, const QStringList &newLines, GitParts::Selection *sel)>;
    void stagePart(const QString &rel, const QByteArray &fileText, bool executable, Pick pick);
    void unstagePart(const QString &rel, Pick pick);
    // Slow reads (history, blame): they don't hold up anything else. A new one with the same
    // `replaces` name makes an earlier one pointless and stops it.
    void read(const QStringList &args, const QByteArray &input, std::function<void(bool ok, const QByteArray &out)> done, const QString &replaces = {});
    // The staged text of a file some of whose lines are to be put back.
    void readForDiscard(const QString &rel, std::function<void(const QByteArray &index)> done);
    // spec as for `git show`, e.g. ":path" (index) or "HEAD:path"
    void readBlob(const QString &spec, std::function<void(bool, const QByteArray &)> done);

signals:
    void stateChanged();
    void indexChanged();              // index or HEAD moved: gutter bases and diffs need re-reading
    void busyChanged();
    void statusChanged();             // file statuses changed (tree badges, gutters)
    void operationFinished(bool ok, const QString &message);
    void stashesChanged();
    void draftChanged();
    void commitFilesReady(const QString &oid, const QVariantList &files);   // [{rel, orig, status, oid}]
    void branchesReady(const QStringList &local, const QStringList &remote);

private:
    struct Job {
        QStringList args;
        std::function<void(int exitCode, const QByteArray &out, const QByteArray &err)> done;
        bool mutating = false;
        QString label;
        bool network = false;   // pull/push: own lane, timeout
        QString cwd;            // fixed when queued, so a job never runs in a later folder
        int generation = 0;
        QByteArray input;
        bool front = false;     // the next step of what just ran: nothing may come between
        bool patterns = false;  // git itself uses patterns in this command (stash does)
        bool slow = false;      // history and blame: own lane
    };
    struct Lane {
        QList<Job> queue;
        bool running = false;
        QPointer<QProcess> process;
        QString label;          // of the running job
    };
    void enqueue(Job job);
    void runNext(int lane);
    void runStatus();
    void parseStatus(const QByteArray &out);
    void watchGitDir();
    void loadStashes();
    void listFiles(const QString &oid, std::function<void(const QVariantList &)> done);
    void report(int code, const QByteArray &out, const QByteArray &err, const QString &success);
    void step(const QStringList &args, const QByteArray &input, std::function<void(const QByteArray &out)> next, bool mayFail = false);
    void writeIndex(const QString &rel, const QByteArray &mode, const QByteArray &content);
    using IndexAnswer = std::function<void(const QByteArray &mode, const QByteArray &content)>;
    void refuseFiltered(const QString &rel, std::function<void()> next);
    void runCommit(const QStringList &args, const QString &message, bool amend);
    void readIndexEntry(const QString &rel, IndexAnswer next);
    QString gitPath(const char *file) const { return (m_gitDir.isEmpty() ? m_root + QStringLiteral("/.git") : m_gitDir) + QLatin1Char('/') + QLatin1String(file); }

    QString m_git;
    QString m_folder;
    QString m_root;
    bool m_ready = false;
    bool m_isRepo = false;
    bool m_hasHead = true;
    QString m_branch;
    int m_ahead = 0, m_behind = 0;
    bool m_hasUpstream = false;
    GitChanges *m_changes;
    QHash<QString, QString> m_status;
    QHash<QString, QString> m_folderStatus;
    int m_revision = 0;
    int m_indexRevision = 0;
    int m_networkTimeout = 120000;
    Lane m_lanes[3];   // 0: local commands, 1: network (pull/push), 2: slow reads
    QString m_operation, m_headOid, m_label, m_draft, m_commonDir, m_stashStamp;
    bool m_amending = false, m_canContinue = false, m_retired = false;
    QString m_amendOid, m_draftBefore;   // the commit being amended, and what was being written before
    bool m_mergeDraft = false;   // the draft is git's own message for this merge
    QVariantList m_stashes;
    int m_generation = 0;
    QString m_gitDir;
    QString m_alias;   // repo top level as seen from the folder the user opened
    QString m_indexFingerprint;
    bool m_refreshQueued = false;
    QFileSystemWatcher m_watcher;
    QTimer m_refreshTimer;
};
