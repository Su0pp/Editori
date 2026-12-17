#pragma once
#include <QAbstractListModel>
#include <QPointer>
#include <QVector>

class OpenFile;

// The tabs of one editor group, in display order.
class EditorGroup : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentChanged)
    Q_PROPERTY(QObject *currentFile READ currentFileObject NOTIFY currentChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Roles { FileRole = Qt::UserRole + 1, NameRole, PathRole, SuffixRole, ModifiedRole, PreviewRole, UntitledRole };
    explicit EditorGroup(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return m_tabs.size(); }
    int currentIndex() const { return m_current; }
    void setCurrentIndex(int i);
    OpenFile *currentFile() const;
    QObject *currentFileObject() const;
    OpenFile *fileAt(int i) const;
    bool isPreview(int i) const;
    int previewIndex() const;
    Q_INVOKABLE int indexOf(QObject *file) const;

    void insertTab(int at, OpenFile *file, bool preview);
    void removeTab(int i);
    void setPreview(int i, bool preview);
    Q_INVOKABLE void moveTab(int from, int to);

signals:
    void currentChanged();
    void countChanged();

private:
    struct Tab { OpenFile *file; bool preview; };
    void watchFile(OpenFile *f);
    QVector<Tab> m_tabs;
    int m_current = -1;
};

// List model over the workspace's editor groups so QML can add/remove group panels
// without rebuilding the others (which would reset their editors).
class GroupListModel : public QAbstractListModel {
    Q_OBJECT
public:
    explicit GroupListModel(const QVector<EditorGroup *> *groups, QObject *parent = nullptr)
        : QAbstractListModel(parent), m_groups(groups) {}
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : m_groups->size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override { return {{Qt::UserRole + 1, "group"}}; }
    void beginInsert(int i) { beginInsertRows({}, i, i); }
    void endInsert() { endInsertRows(); }
    void beginRemove(int i) { beginRemoveRows({}, i, i); }
    void endRemove() { endRemoveRows(); }
private:
    const QVector<EditorGroup *> *m_groups;
};
