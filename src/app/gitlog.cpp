#include "gitlog.h"
#include "gitrepo.h"
#include <QDateTime>
#include <QFileInfo>

QString agoText(qint64 secs)
{
    const qint64 d = qMax<qint64>(0, QDateTime::currentSecsSinceEpoch() - secs);
    auto n = [](qint64 v, const char *unit) { return QStringLiteral("%1 %2%3 ago").arg(v).arg(QLatin1String(unit), v == 1 ? QString() : QStringLiteral("s")); };
    if (d < 60) return QStringLiteral("just now");
    if (d < 3600) return n(d / 60, "minute");
    if (d < 86400) return n(d / 3600, "hour");
    if (d < 7 * 86400) return n(d / 86400, "day");
    if (d < 30 * 86400) return n(d / (7 * 86400), "week");
    if (d < 365 * 86400) return n(d / (30 * 86400), "month");
    return n(d / (365 * 86400), "year");
}

QObject *GitLog::repo() const { return m_repo; }

void GitLog::setRepo(QObject *o)
{
    auto *r = qobject_cast<GitRepo *>(o);
    if (r == m_repo) return;
    if (m_repo) disconnect(m_repo, nullptr, this, nullptr);
    m_repo = r;
    m_file.clear();
    if (r) {
        connect(r, &GitRepo::stateChanged, this, [this] { if (m_active && m_repo && m_repo->headOid() != m_head) reload(); });
        connect(r, &GitRepo::commitFilesReady, this, [this](const QString &oid, const QVariantList &files) {
            for (int i = 0; i < m_rows.size(); ++i) {
                if (m_rows.at(i).file || m_rows.at(i).oid != oid) continue;
                if (!m_rows.at(i).expanded || (i + 1 < m_rows.size() && m_rows.at(i + 1).file) || files.isEmpty()) return;
                beginInsertRows({}, i + 1, i + files.size());
                for (int f = 0; f < files.size(); ++f) {
                    const QVariantMap m = files.at(f).toMap();
                    Row row;
                    row.file = true;
                    row.oid = oid;
                    row.rel = m.value(QStringLiteral("rel")).toString();
                    row.orig = m.value(QStringLiteral("orig")).toString();
                    row.status = m.value(QStringLiteral("status")).toString();
                    m_rows.insert(i + 1 + f, row);
                }
                endInsertRows();
                return;
            }
        });
    }
    reload();
    emit sourceChanged();
}

void GitLog::setFile(const QString &f) { if (f != m_file) { m_file = f; reload(); emit sourceChanged(); } }

void GitLog::setActive(bool on)
{
    if (on == m_active) return;
    m_active = on;
    if (on && m_repo && (m_rows.isEmpty() || m_repo->headOid() != m_head)) reload();
    emit sourceChanged();
}

void GitLog::setLoading(bool on) { if (on != m_loading) { m_loading = on; emit loadingChanged(); } }

void GitLog::reload()
{
    ++m_generation;
    setLoading(false);
    beginResetModel();
    m_rows.clear();
    m_commits = 0;
    m_head = m_repo ? m_repo->headOid() : QString();
    m_atEnd = m_head.isEmpty();
    endResetModel();   // a view may ask for the first page right here; load() only runs once at a time
    if (m_active) load();
}

void GitLog::load()
{
    if (m_loading || m_atEnd || !m_repo) return;
    setLoading(true);
    // From the commit it started at, so a new one doesn't shift the pages.
    QStringList args{QStringLiteral("log"), QStringLiteral("-z"), QStringLiteral("--format=%x1e%H%x1f%h%x1f%an%x1f%at%x1f%D%x1f%s"),
                     QStringLiteral("-n")};
    // Git counts skipped commits wrongly when following a file, so there the earlier ones are read again.
    const int skipHere = m_file.isEmpty() ? 0 : m_commits;
    args << QString::number(m_page + skipHere);
    if (m_file.isEmpty()) args << QStringLiteral("--skip=%1").arg(m_commits);
    else args << QStringLiteral("--follow") << QStringLiteral("--name-status") << QStringLiteral("-M");
    args << m_head << QStringLiteral("--");
    if (!m_file.isEmpty()) args << m_file;
    m_repo->read(args, {}, [this, skipHere, gen = m_generation, guard = QPointer<GitLog>(this)](bool, const QByteArray &out) {
        if (!guard || gen != m_generation) return;
        QVector<Row> rows;
        const QList<QByteArray> t = out.split('\0');
        for (int i = 0; i < t.size(); ++i) {
            const QByteArray rec = t.at(i).trimmed();
            if (rec.startsWith('\x1e')) {
                const QStringList f = QString::fromUtf8(rec.mid(1)).split(QChar(0x1f));
                if (f.size() < 6) continue;
                Row r;
                r.oid = f.at(0); r.shortOid = f.at(1); r.author = f.at(2); r.when = f.at(3).toLongLong();
                r.refs = f.at(4).split(QStringLiteral(", "), Qt::SkipEmptyParts);
                r.subject = QStringList(f.mid(5)).join(QChar(0x1f));
                r.rel = m_file;
                rows << r;
            } else if (!rec.isEmpty() && !rows.isEmpty()) {   // the file's name back then
                const bool two = rec.at(0) == 'R' || rec.at(0) == 'C';
                Row &r = rows.last();
                r.status = QLatin1Char(rec.at(0));
                if (two) r.orig = QString::fromUtf8(t.value(++i));
                r.rel = QString::fromUtf8(t.value(++i));
            }
        }
        rows.remove(0, qMin(skipHere, int(rows.size())));
        m_atEnd = rows.size() < m_page;
        m_commits += rows.size();
        if (!rows.isEmpty()) {
            beginInsertRows({}, m_rows.size(), m_rows.size() + rows.size() - 1);
            m_rows += rows;
            endInsertRows();
        }
        setLoading(false);
    });
}

void GitLog::toggle(int row)
{
    if (row < 0 || row >= m_rows.size() || m_rows.at(row).file || !m_file.isEmpty()) return;
    Row &r = m_rows[row];
    r.expanded = !r.expanded;
    emit dataChanged(index(row), index(row), {ExpandedRole});
    if (r.expanded) { if (m_repo) m_repo->listCommitFiles(r.oid); return; }
    int end = row + 1;
    while (end < m_rows.size() && m_rows.at(end).file) ++end;
    if (end == row + 1) return;
    beginRemoveRows({}, row + 1, end - 1);
    m_rows.remove(row + 1, end - row - 1);
    endRemoveRows();
}

int GitLog::reveal(const QString &oid)
{
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).file || m_rows.at(i).oid != oid) continue;
        if (!m_rows.at(i).expanded) toggle(i);
        return i;
    }
    return -1;
}

QVariant GitLog::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() >= m_rows.size()) return {};
    const Row &r = m_rows.at(i.row());
    switch (role) {
    case KindRole: return r.file ? QStringLiteral("file") : QStringLiteral("commit");
    case OidRole: return r.oid;
    case ShortRole: return r.shortOid;
    case AuthorRole: return r.author;
    case WhenRole: return agoText(r.when);
    case SubjectRole: return r.subject;
    case RefsRole: return r.refs;
    case ExpandedRole: return r.expanded;
    case RelRole: return r.rel;
    case NameRole: return r.rel.section(QLatin1Char('/'), -1);
    case DirRole: return r.rel.contains(QLatin1Char('/')) ? r.rel.section(QLatin1Char('/'), 0, -2) : QString();
    case OrigRole: return r.orig;
    case StatusRole: return r.status;
    case SuffixRole: return QFileInfo(r.rel).suffix().toLower();
    }
    return {};
}

QHash<int, QByteArray> GitLog::roleNames() const
{
    return {{KindRole, "kind"}, {OidRole, "oid"}, {ShortRole, "shortOid"}, {AuthorRole, "author"}, {WhenRole, "when"}, {SubjectRole, "subject"},
            {RefsRole, "refs"}, {ExpandedRole, "expanded"}, {RelRole, "rel"}, {NameRole, "name"}, {DirRole, "dir"}, {OrigRole, "orig"},
            {StatusRole, "status"}, {SuffixRole, "suffix"}};
}

#include "moc_gitlog.cpp"
