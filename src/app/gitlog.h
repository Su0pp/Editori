#pragma once
#include <QAbstractListModel>
#include <QPointer>
#include <QVector>

class GitRepo;

// "3 days ago"
QString agoText(qint64 secsSinceEpoch);

// Commits of a repository, or of one file (across renames), loaded a page at a time.
// Without a file, a commit unfolds into the files it changed.
class GitLog : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QObject *repo READ repo WRITE setRepo NOTIFY sourceChanged)
    Q_PROPERTY(QString file READ file WRITE setFile NOTIFY sourceChanged)   // relative to the repository
    Q_PROPERTY(bool active READ isActive WRITE setActive NOTIFY sourceChanged)   // nothing is read until it's looked at
    Q_PROPERTY(bool loading READ isLoading NOTIFY loadingChanged)
public:
    enum Role { KindRole = Qt::UserRole + 1, OidRole, ShortRole, AuthorRole, WhenRole, SubjectRole, RefsRole, ExpandedRole,
                RelRole, NameRole, DirRole, OrigRole, StatusRole, SuffixRole };
    explicit GitLog(QObject *parent = nullptr) : QAbstractListModel(parent) {}
    QObject *repo() const;
    void setRepo(QObject *r);
    QString file() const { return m_file; }
    void setFile(const QString &f);
    bool isActive() const { return m_active; }
    void setActive(bool on);
    bool isLoading() const { return m_loading; }
    Q_INVOKABLE void toggle(int row);
    Q_INVOKABLE int reveal(const QString &oid);   // unfolds a loaded commit; its row, or -1

    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : m_rows.size(); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    bool canFetchMore(const QModelIndex &p) const override { return !p.isValid() && m_active && !m_atEnd && !m_loading && m_repo; }
    void fetchMore(const QModelIndex &) override { load(); }
    void setPageSize(int n) { m_page = n; }

signals:
    void sourceChanged();
    void loadingChanged();

private:
    struct Row {
        bool file = false, expanded = false;
        QString oid, shortOid, author, subject, rel, orig, status;
        QStringList refs;
        qint64 when = 0;
    };
    void reload();
    void load();
    void setLoading(bool on);

    QPointer<GitRepo> m_repo;
    QString m_file, m_head;
    bool m_active = false, m_loading = false, m_atEnd = false;
    int m_commits = 0, m_page = 100, m_generation = 0;
    QVector<Row> m_rows;
};
