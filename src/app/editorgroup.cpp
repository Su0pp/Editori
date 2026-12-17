#include "editorgroup.h"
#include "openfile.h"

EditorGroup::EditorGroup(QObject *parent) : QAbstractListModel(parent) {}

int EditorGroup::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : m_tabs.size(); }

QVariant EditorGroup::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_tabs.size()) return {};
    const Tab &t = m_tabs.at(index.row());
    switch (role) {
    case FileRole: return QVariant::fromValue<QObject *>(t.file);
    case Qt::DisplayRole: case NameRole: return t.file->name();
    case PathRole: return t.file->path();
    case SuffixRole: return t.file->suffix();
    case ModifiedRole: return t.file->isModified();
    case PreviewRole: return t.preview;
    case UntitledRole: return t.file->isUntitled();
    default: return {};
    }
}

QHash<int, QByteArray> EditorGroup::roleNames() const
{
    return {{FileRole, "file"}, {NameRole, "name"}, {PathRole, "path"}, {SuffixRole, "suffix"},
            {ModifiedRole, "modified"}, {PreviewRole, "preview"}, {UntitledRole, "untitled"}};
}

void EditorGroup::setCurrentIndex(int i)
{
    i = m_tabs.isEmpty() ? -1 : qBound(0, i, int(m_tabs.size()) - 1);
    if (i == m_current) return;
    m_current = i;
    emit currentChanged();
}

OpenFile *EditorGroup::currentFile() const { return fileAt(m_current); }
QObject *EditorGroup::currentFileObject() const { return currentFile(); }
OpenFile *EditorGroup::fileAt(int i) const { return i >= 0 && i < m_tabs.size() ? m_tabs.at(i).file : nullptr; }
bool EditorGroup::isPreview(int i) const { return i >= 0 && i < m_tabs.size() && m_tabs.at(i).preview; }

int EditorGroup::previewIndex() const
{
    for (int i = 0; i < m_tabs.size(); ++i) if (m_tabs.at(i).preview) return i;
    return -1;
}

int EditorGroup::indexOf(QObject *file) const
{
    for (int i = 0; i < m_tabs.size(); ++i) if (m_tabs.at(i).file == file) return i;
    return -1;
}

void EditorGroup::watchFile(OpenFile *f)
{
    auto refresh = [this, f](QVector<int> roles) {
        const int i = indexOf(f);
        if (i >= 0) emit dataChanged(index(i), index(i), roles);
    };
    connect(f, &OpenFile::modifiedChanged, this, [refresh] { refresh({ModifiedRole}); });
    connect(f, &OpenFile::identityChanged, this, [refresh] { refresh({NameRole, PathRole, SuffixRole, UntitledRole}); });
}

void EditorGroup::insertTab(int at, OpenFile *file, bool preview)
{
    at = qBound(0, at, int(m_tabs.size()));
    beginInsertRows({}, at, at);
    m_tabs.insert(at, Tab{file, preview});
    endInsertRows();
    watchFile(file);  // a file appears at most once per group
    if (m_current >= at) ++m_current;
    emit countChanged();
    m_current = -2;  // force a change notification
    setCurrentIndex(at);
}

void EditorGroup::removeTab(int i)
{
    if (i < 0 || i >= m_tabs.size()) return;
    OpenFile *f = m_tabs.at(i).file;
    beginRemoveRows({}, i, i);
    m_tabs.remove(i);
    endRemoveRows();
    if (indexOf(f) < 0) disconnect(f, nullptr, this, nullptr);
    emit countChanged();
    int next = m_current;
    if (i < m_current) next = m_current - 1;
    else if (i == m_current) next = qMin(i, int(m_tabs.size()) - 1);
    m_current = -2;
    setCurrentIndex(next);
}

void EditorGroup::setPreview(int i, bool preview)
{
    if (i < 0 || i >= m_tabs.size() || m_tabs[i].preview == preview) return;
    m_tabs[i].preview = preview;
    emit dataChanged(index(i), index(i), {PreviewRole});
}

void EditorGroup::moveTab(int from, int to)
{
    if (from < 0 || from >= m_tabs.size()) return;
    to = qBound(0, to, int(m_tabs.size()) - 1);
    if (from == to) return;
    OpenFile *cur = currentFile();
    beginMoveRows({}, from, from, {}, to > from ? to + 1 : to);
    m_tabs.move(from, to);
    endMoveRows();
    m_current = indexOf(cur);
    emit currentChanged();
}

QVariant GroupListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_groups->size() || role != Qt::UserRole + 1) return {};
    return QVariant::fromValue<QObject *>(m_groups->at(index.row()));
}

#include "moc_editorgroup.cpp"
