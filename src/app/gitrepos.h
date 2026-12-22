#pragma once
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>
#include <QVector>

class GitRepo;

// The repositories of the open folder: the one it's in, and any in its subfolders.
class GitRepos : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList list READ list NOTIFY listChanged)   // GitRepo objects
    Q_PROPERTY(int count READ count NOTIFY listChanged)
    Q_PROPERTY(int totalChanges READ totalChanges NOTIFY statusChanged)
    Q_PROPERTY(int statusRevision READ statusRevision NOTIFY statusChanged)
public:
    explicit GitRepos(QObject *parent = nullptr);
    void setRoot(const QString &folder);
    void rescan();          // repositories cloned or removed since
    void refreshAll();
    QVariantList list() const;
    int count() const { return all().size(); }
    int totalChanges() const;
    int statusRevision() const { return m_revision; }
    QVector<GitRepo *> all() const;
    GitRepo *current() const { return m_current; }
    Q_INVOKABLE void select(QObject *repo);
    // The innermost repository holding a path, or null.
    GitRepo *repoFor(const QString &absPath) const;
    Q_INVOKABLE QObject *repoOf(const QString &absPath) const;
    // Status letter for the file tree; for a folder, the strongest of anything inside it.
    Q_INVOKABLE QString statusOf(const QString &absPath, bool isDir) const;
    static QStringList findNested(const QString &root);

signals:
    void listChanged();
    void currentChanged();
    void indexChanged(GitRepo *repo);
    void statusChanged();
    void operationFinished(QObject *repo, bool ok, const QString &message);

private:
    void hook(GitRepo *r);
    void setCurrent(GitRepo *r);
    void found(const QStringList &paths);

    QString m_root;
    GitRepo *m_primary;
    QVector<GitRepo *> m_nested;
    QPointer<GitRepo> m_current;
    bool m_picked = false;   // chosen by hand or by the open file; otherwise the first one with something in it
    QTimer m_statusTimer;    // many repositories refresh at once; the tree hears of it once
    bool m_scanning = false, m_scanAgain = false;
    int m_generation = 0, m_revision = 0;
};
