#include "filetreemodel.h"
#include <QCollator>
#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <utility>

FileTreeModel::FileTreeModel(QObject *parent) : QAbstractListModel(parent)
{
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &FileTreeModel::refreshDir);
}

void FileTreeModel::watch(const QString &dir)
{
    if (!m_watcher.directories().contains(dir)) m_watcher.addPath(dir);
}

void FileTreeModel::setRootPath(const QString &path)
{
    const QString clean = QDir::cleanPath(path);
    if (m_editing) { m_editing = false; emit interrupted(); }
    m_pending.clear();
    beginResetModel();
    if (!m_watcher.directories().isEmpty()) m_watcher.removePaths(m_watcher.directories());
    if (clean != m_root) m_expanded.clear();
    m_root = clean;
    m_rows.clear();
    if (!m_root.isEmpty()) {
        watch(m_root);
        appendSubtree(m_rows, m_root, 0);
    }
    endResetModel();
    emit rootPathChanged();
}

QVector<FileTreeModel::Node> FileTreeModel::listChildren(const QString &dir, int depth) const
{
    QVector<Node> nodes;
    const QFileInfoList infos = QDir(dir).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
    for (const QFileInfo &fi : infos) {
        if (fi.fileName() == QLatin1String(".git")) continue;
        nodes.append(Node{fi.absoluteFilePath(), fi.fileName(), depth, fi.isDir()});
    }
    QCollator coll;
    coll.setNumericMode(true);
    coll.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(nodes.begin(), nodes.end(), [&](const Node &a, const Node &b) {
        if (a.isDir != b.isDir) return a.isDir;
        return coll.compare(a.name, b.name) < 0;
    });
    return nodes;
}

void FileTreeModel::appendSubtree(QVector<Node> &out, const QString &dir, int depth) const
{
    for (const Node &n : listChildren(dir, depth)) {
        out.append(n);
        if (n.isDir && m_expanded.contains(n.path)) {
            const_cast<FileTreeModel *>(this)->watch(n.path);
            appendSubtree(out, n.path, depth + 1);
        }
    }
}

int FileTreeModel::subtreeEnd(int row) const
{
    int end = row + 1;
    while (end < m_rows.size() && m_rows.at(end).depth > m_rows.at(row).depth) ++end;
    return end;
}

int FileTreeModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_rows.size();
}

QVariant FileTreeModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size()) return {};
    const Node &n = m_rows.at(index.row());
    switch (role) {
    case Qt::DisplayRole: case NameRole: return n.name;
    case PathRole: return n.path;
    case DepthRole: return n.depth;
    case IsDirRole: return n.isDir;
    case ExpandedRole: return n.isDir && m_expanded.contains(n.path);
    case DraftRole: return n.draft;
    case SuffixRole: return QFileInfo(n.name).suffix().toLower();
    default: return {};
    }
}

QHash<int, QByteArray> FileTreeModel::roleNames() const
{
    return {{NameRole, "name"}, {PathRole, "path"}, {DepthRole, "depth"},
            {IsDirRole, "isDir"}, {ExpandedRole, "expanded"}, {SuffixRole, "suffix"}, {DraftRole, "draft"}};
}

void FileTreeModel::toggle(int row)
{
    if (row < 0 || row >= m_rows.size() || !m_rows.at(row).isDir) return;
    const Node n = m_rows.at(row);
    if (m_expanded.contains(n.path)) {
        m_expanded.remove(n.path);
        const int end = subtreeEnd(row);
        if (end > row + 1) {
            beginRemoveRows({}, row + 1, end - 1);
            m_rows.remove(row + 1, end - row - 1);
            endRemoveRows();
        }
    } else {
        m_expanded.insert(n.path);
        watch(n.path);
        QVector<Node> sub;
        appendSubtree(sub, n.path, n.depth + 1);
        if (!sub.isEmpty()) {
            beginInsertRows({}, row + 1, row + int(sub.size()));
            for (int i = 0; i < sub.size(); ++i) m_rows.insert(row + 1 + i, sub.at(i));
            endInsertRows();
        }
    }
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {ExpandedRole});
}

void FileTreeModel::collapseAll()
{
    m_expanded.clear();
    setRootPath(m_root);
}

int FileTreeModel::rowOf(const QString &path) const
{
    const QString clean = QDir::cleanPath(path);
    for (int i = 0; i < m_rows.size(); ++i)
        if (m_rows.at(i).path == clean) return i;
    return -1;
}

QString FileTreeModel::pathAt(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows.at(row).path : QString();
}

int FileTreeModel::reveal(const QString &path)
{
    const QString clean = QDir::cleanPath(path);
    if (m_root.isEmpty() || !clean.startsWith(m_root + QLatin1Char('/'))) return -1;
    QStringList ancestors;
    QString dir = QFileInfo(clean).absolutePath();
    while (dir.size() > m_root.size()) { ancestors.prepend(dir); dir = QFileInfo(dir).absolutePath(); }
    for (const QString &a : ancestors) {
        if (m_expanded.contains(a)) continue;
        const int r = rowOf(a);
        if (r >= 0) toggle(r);
    }
    return rowOf(clean);
}

int FileTreeModel::beginDraft(const QString &dir, bool folder)
{
    endEdit();
    int at = 0, depth = 0;
    if (dir != m_root) {
        int parent = rowOf(dir);
        if (parent < 0) { reveal(dir + QStringLiteral("/x")); parent = rowOf(dir); }
        if (parent < 0) return -1;
        if (!m_expanded.contains(dir)) toggle(parent);
        at = parent + 1;
        depth = m_rows.at(parent).depth + 1;
    }
    if (!folder) while (at < m_rows.size() && m_rows.at(at).depth >= depth && (m_rows.at(at).depth > depth || m_rows.at(at).isDir)) ++at;
    m_editing = true;
    beginInsertRows({}, at, at);
    m_rows.insert(at, Node{QString(), QString(), depth, folder, true});
    endInsertRows();
    return at;
}

void FileTreeModel::hold() { endEdit(); m_editing = true; }

void FileTreeModel::endEdit()
{
    if (!m_editing) return;
    m_editing = false;
    for (int i = m_rows.size() - 1; i >= 0; --i) {
        if (!m_rows.at(i).draft) continue;
        beginRemoveRows({}, i, i);
        m_rows.remove(i);
        endRemoveRows();
    }
    const auto dirs = std::exchange(m_pending, {});
    for (const QString &d : dirs) refreshDir(d);
}

void FileTreeModel::moved(const QString &from, const QString &to)
{
    const auto open = m_expanded;
    for (const QString &d : open) {
        if (d != from && !d.startsWith(from + QLatin1Char('/'))) continue;
        m_expanded.remove(d);
        m_watcher.removePath(d);
        m_expanded.insert(to + d.mid(from.size()));
    }
    refreshDir(QFileInfo(from).path());
    if (QFileInfo(to).path() != QFileInfo(from).path()) refreshDir(QFileInfo(to).path());
}

void FileTreeModel::refreshDir(const QString &dir)
{
    if (m_editing) { m_pending.insert(dir); return; }
    if (!QFileInfo::exists(dir)) {
        m_expanded.remove(dir);
        m_watcher.removePath(dir);
    }
    if (dir == m_root) {
        // Rebuild the whole root level, keeping expansion state.
        QVector<Node> rows;
        appendSubtree(rows, m_root, 0);
        beginResetModel();
        m_rows = rows;
        endResetModel();
        return;
    }
    const int row = rowOf(dir);
    if (row < 0 || !m_expanded.contains(dir)) return;
    const int end = subtreeEnd(row);
    if (end > row + 1) {
        beginRemoveRows({}, row + 1, end - 1);
        m_rows.remove(row + 1, end - row - 1);
        endRemoveRows();
    }
    QVector<Node> sub;
    appendSubtree(sub, dir, m_rows.at(row).depth + 1);
    if (!sub.isEmpty()) {
        beginInsertRows({}, row + 1, row + int(sub.size()));
        for (int i = 0; i < sub.size(); ++i) m_rows.insert(row + 1 + i, sub.at(i));
        endInsertRows();
    }
}

#include "moc_filetreemodel.cpp"
