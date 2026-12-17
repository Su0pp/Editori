#pragma once
#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QSet>
#include <QVector>

// Flat, lazily expanded file tree for a ListView: each row is one visible entry.
class FileTreeModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString rootPath READ rootPath NOTIFY rootPathChanged)
public:
    enum Roles { NameRole = Qt::UserRole + 1, PathRole, DepthRole, IsDirRole, ExpandedRole, SuffixRole };
    explicit FileTreeModel(QObject *parent = nullptr);

    QString rootPath() const { return m_root; }
    void setRootPath(const QString &path);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE void toggle(int row);
    Q_INVOKABLE void collapseAll();
    Q_INVOKABLE int reveal(const QString &path);
    Q_INVOKABLE int rowOf(const QString &path) const;
    Q_INVOKABLE QString pathAt(int row) const;

signals:
    void rootPathChanged();

private:
    struct Node { QString path; QString name; int depth; bool isDir; };
    QVector<Node> listChildren(const QString &dir, int depth) const;
    void appendSubtree(QVector<Node> &out, const QString &dir, int depth) const;
    void refreshDir(const QString &dir);
    int subtreeEnd(int row) const;
    void watch(const QString &dir);

    QString m_root;
    QVector<Node> m_rows;
    QSet<QString> m_expanded;
    QFileSystemWatcher m_watcher;
};
