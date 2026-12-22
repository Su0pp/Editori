#include "problemmodel.h"
#include <QFileInfo>
#include <QVariantMap>
#include <algorithm>

QString ProblemModel::relative(const QString &path) const
{
    return !m_root.isEmpty() && path.startsWith(m_root + QLatin1Char('/')) ? path.mid(m_root.size() + 1) : path;
}

void ProblemModel::setRoot(const QString &root)
{
    m_root = root;
    m_folded.clear();
    setProblems({});
}

void ProblemModel::setProblems(const QVector<Problem> &all)
{
    m_all.clear();
    // Hints ("this name is never used") are for the editor to show, not a list of things to do.
    for (const Problem &p : all) if (p.d.severity <= Diagnostic::Info) m_all << p;
    std::stable_sort(m_all.begin(), m_all.end(), [](const Problem &x, const Problem &y) {
        if (x.path != y.path) return x.path < y.path;
        return x.d.severity != y.d.severity ? x.d.severity < y.d.severity : x.d.a < y.d.a;
    });
    rebuild();
}

void ProblemModel::setActive(bool on)
{
    if (on == m_active) return;
    m_active = on;
    emit activeChanged();
}

void ProblemModel::setFilter(const QString &f) { if (f != m_filter) { m_filter = f; rebuild(); emit filterChanged(); } }
void ProblemModel::setOnlyPath(const QString &p) { if (p != m_only) { m_only = p; rebuild(); emit filterChanged(); } }
void ProblemModel::show(int i, bool on) { if (on != m_show[i]) { m_show[i] = on; rebuild(); emit filterChanged(); } }

void ProblemModel::rebuild()
{
    struct Group { int first; int last; int worst; };
    QVector<Row> problems;
    QVector<Group> groups;
    const QStringList words = m_filter.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const Problem &p : std::as_const(m_all)) {
        if (!m_show[p.d.severity - 1] || (!m_only.isEmpty() && p.path != m_only)) continue;
        QStringList detail;
        if (!p.d.source.isEmpty()) detail << p.d.source;
        if (!p.d.code.isEmpty()) detail << p.d.code;
        Row r;
        r.line = p.d.a.line; r.col = p.d.a.col; r.severity = p.d.severity;
        r.path = p.path; r.message = p.d.message.trimmed(); r.detail = detail.join(QStringLiteral(" · "));
        const QString text = relative(r.path) + QLatin1Char(' ') + r.message + QLatin1Char(' ') + r.detail;
        if (!std::all_of(words.begin(), words.end(), [&](const QString &w) { return text.contains(w, Qt::CaseInsensitive); })) continue;
        if (groups.isEmpty() || problems.last().path != r.path) groups.append({int(problems.size()), 0, r.severity});
        problems << r;
        groups.last().last = problems.size();
    }
    // Files with errors come first.
    std::stable_sort(groups.begin(), groups.end(), [](const Group &a, const Group &b) { return a.worst < b.worst; });
    QVector<Row> rows;
    for (const Group &g : std::as_const(groups)) {
        Row f;
        f.file = true; f.path = problems.at(g.first).path; f.count = g.last - g.first; f.severity = g.worst;
        f.expanded = !m_folded.contains(f.path);
        rows << f;
        if (f.expanded) rows += problems.mid(g.first, g.last - g.first);
    }
    const int shown = problems.size();

    // Touch only what differs, so the list keeps its place while the server reports again.
    int head = 0, tail = 0;
    const int before = m_rows.size(), after = rows.size();
    while (head < qMin(before, after) && m_rows.at(head) == rows.at(head)) ++head;
    while (tail < qMin(before, after) - head && m_rows.at(before - 1 - tail) == rows.at(after - 1 - tail)) ++tail;
    const int same = qMin(before, after) - head - tail;   // changed in place
    for (int i = head; i < head + same; ++i) m_rows[i] = rows.at(i);
    if (before > after) {
        beginRemoveRows({}, head + same, before - tail - 1);
        m_rows.remove(head + same, before - after);
        endRemoveRows();
    } else if (after > before) {
        beginInsertRows({}, head + same, after - tail - 1);
        m_rows = rows;
        endInsertRows();
    }
    if (same > 0) emit dataChanged(index(head), index(head + same - 1));
    m_shown = shown;
    emit countsChanged();
}

int ProblemModel::fileRow(int row) const
{
    if (row >= m_rows.size()) return -1;
    while (row >= 0 && !m_rows.at(row).file) --row;
    return row;
}

void ProblemModel::toggle(int row)
{
    row = fileRow(row);
    if (row < 0) return;
    const QString path = m_rows.at(row).path;
    if (!m_folded.remove(path)) m_folded.insert(path);
    rebuild();
}

void ProblemModel::setAllExpanded(bool on)
{
    m_folded.clear();
    if (!on) for (const Problem &p : std::as_const(m_all)) m_folded.insert(p.path);
    rebuild();
}

QVariantMap ProblemModel::at(int row) const
{
    if (row < 0 || row >= m_rows.size()) return {};
    const Row &r = m_rows.at(row);
    return {{QStringLiteral("file"), r.file}, {QStringLiteral("path"), r.path}, {QStringLiteral("line"), r.line},
            {QStringLiteral("col"), r.col}, {QStringLiteral("message"), r.message}, {QStringLiteral("expanded"), r.expanded}};
}

QVariant ProblemModel::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() >= m_rows.size()) return {};
    const Row &r = m_rows.at(i.row());
    switch (role) {
    case KindRole: return r.file ? QStringLiteral("file") : QStringLiteral("problem");
    case PathRole: return r.path;
    case NameRole: return QFileInfo(r.path).fileName();
    case DirRole: { const QString rel = relative(r.path); return rel.left(qMax<qsizetype>(0, rel.lastIndexOf(QLatin1Char('/')))); }
    case SuffixRole: return QFileInfo(r.path).suffix();
    case LineRole: return r.line;
    case ColRole: return r.col;
    case MessageRole: return r.message;
    case DetailRole: return r.detail;
    case SeverityRole: return r.severity;
    case CountRole: return r.count;
    case ExpandedRole: return r.expanded;
    }
    return {};
}

QHash<int, QByteArray> ProblemModel::roleNames() const
{
    return {{KindRole, "kind"}, {PathRole, "path"}, {NameRole, "name"}, {DirRole, "dir"}, {SuffixRole, "suffix"}, {LineRole, "line"},
            {ColRole, "col"}, {MessageRole, "message"}, {DetailRole, "detail"}, {SeverityRole, "severity"}, {CountRole, "count"},
            {ExpandedRole, "expanded"}};
}
