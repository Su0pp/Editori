#pragma once
#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <functional>

// Changed files, staged first then working-tree changes (a file can appear in both).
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
    Q_PROPERTY(int statusRevision READ statusRevision NOTIFY statusChanged)
public:
    explicit GitRepo(QObject *parent = nullptr);

    void setRoot(const QString &folder);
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
    // spec as for `git show`, e.g. ":path" (index) or "HEAD:path"
    void readBlob(const QString &spec, std::function<void(bool, const QByteArray &)> done);

signals:
    void stateChanged();
    void indexChanged();              // index or HEAD moved: gutter bases and diffs need re-reading
    void busyChanged();
    void statusChanged();             // file statuses changed (tree badges, gutters)
    void operationFinished(bool ok, const QString &message);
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
    };
    struct Lane {
        QList<Job> queue;
        bool running = false;
    };
    void enqueue(Job job);
    void runNext(int lane);
    void runStatus();
    void parseStatus(const QByteArray &out);
    void watchGitDir();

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
    Lane m_lanes[2];   // 0: local commands, 1: network (pull/push)
    int m_generation = 0;
    QString m_gitDir;
    QString m_alias;   // repo top level as seen from the folder the user opened
    QString m_indexFingerprint;
    bool m_refreshQueued = false;
    QFileSystemWatcher m_watcher;
    QTimer m_refreshTimer;
};
