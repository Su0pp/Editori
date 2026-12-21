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
    enum Roles { NameRole = Qt::UserRole + 1, PathRole, DepthRole, IsDirRole, ExpandedRole, SuffixRole, DraftRole };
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
    // While a name is being typed the tree holds still, so nothing on disk can interrupt it.
    // beginDraft() adds an empty row for a new entry in `dir` and returns its number.
    Q_INVOKABLE int beginDraft(const QString &dir, bool folder);
    Q_INVOKABLE void hold();   // for renaming in place and dragging; endEdit() lets go
    Q_INVOKABLE void endEdit();
    // Keeps folders open when they, or a folder above them, are renamed.
    void refresh(const QString &dir) { refreshDir(dir); }
    void moved(const QString &from, const QString &to);

signals:
    void rootPathChanged();
    void interrupted();   // the tree is about to be rebuilt: whatever was being typed or dragged is off

private:
    struct Node { QString path; QString name; int depth; bool isDir; bool draft = false; };
    QVector<Node> listChildren(const QString &dir, int depth) const;
    void appendSubtree(QVector<Node> &out, const QString &dir, int depth) const;
    void refreshDir(const QString &dir);
    int subtreeEnd(int row) const;
    void watch(const QString &dir);

    QString m_root;
    QVector<Node> m_rows;
    QSet<QString> m_expanded;
    QFileSystemWatcher m_watcher;
    bool m_editing = false;
    QSet<QString> m_pending;   // folders that changed meanwhile
};
