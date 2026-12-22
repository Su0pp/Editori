#include "fileindex.h"
#include "tokyotheme.h"
#include "fuzzy.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QPointer>
#include <QProcess>
#include <QThreadPool>
#include <algorithm>

FileIndex::FileIndex(QObject *parent) : QObject(parent) {}

static bool ignoredDir(const QString &name)
{
    static const QStringList ignored = {
        QStringLiteral(".git"), QStringLiteral("node_modules"), QStringLiteral("target"),
        QStringLiteral("__pycache__"), QStringLiteral(".cache"), QStringLiteral(".venv"),
        QStringLiteral(".superpowers"),
    };
    return ignored.contains(name) || name.startsWith(QLatin1String("build"));
}

QStringList FileIndex::scan(const QString &root)
{
    QStringList out;
    if (root.isEmpty()) return out;
    if (QFileInfo::exists(root + QStringLiteral("/.git"))) {
        QProcess git;
        git.start(QStringLiteral("git"), {QStringLiteral("-C"), root, QStringLiteral("ls-files"),
                                           QStringLiteral("--cached"), QStringLiteral("--others"),
                                           QStringLiteral("--exclude-standard"), QStringLiteral("-z")});
        if (git.waitForFinished(20000) && git.exitStatus() == QProcess::NormalExit && git.exitCode() == 0) {
            const QList<QByteArray> parts = git.readAllStandardOutput().split('\0');
            for (const QByteArray &p : parts) {
                if (p.isEmpty()) continue;
                out << QString::fromUtf8(p);
                if (out.size() >= kMaxFiles) break;
            }
            out.removeDuplicates();
            return out;
        }
    }
    // Manual walk, skipping heavy/generated folders.
    QStringList stack{root};
    const QDir rootDir(root);
    while (!stack.isEmpty() && out.size() < kMaxFiles) {
        const QString dir = stack.takeLast();
        const QFileInfoList entries = QDir(dir).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden, QDir::Name);
        for (const QFileInfo &fi : entries) {
            if (fi.isDir()) {
                if (!ignoredDir(fi.fileName()) && !fi.isSymLink()) stack << fi.absoluteFilePath();
            } else {
                out << rootDir.relativeFilePath(fi.absoluteFilePath());
                if (out.size() >= kMaxFiles) break;
            }
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

void FileIndex::setRoot(const QString &root)
{
    m_root = root;
    m_files.clear();
    ++m_filesRevision;
    m_recent.clear();
    m_ready = false;
    emit readyChanged();
    refresh();
}

void FileIndex::refresh()
{
    if (m_root.isEmpty()) return;
    const int gen = ++m_scanGen;
    const QString root = m_root;
    QPointer<FileIndex> self(this);
    QThreadPool::globalInstance()->start([self, gen, root] {
        const QStringList files = scan(root);
        QMetaObject::invokeMethod(qApp, [self, gen, files] {
            if (self) self->finishScan(gen, files);
        }, Qt::QueuedConnection);
    });
}

void FileIndex::finishScan(int generation, const QStringList &files)
{
    if (generation != m_scanGen) return;
    m_files = files;
    ++m_filesRevision;
    m_scannedAt = QDateTime::currentMSecsSinceEpoch();
    if (!m_ready) {
        m_ready = true;
        emit readyChanged();
    }
}

void FileIndex::noteOpened(const QString &absPath)
{
    if (m_root.isEmpty() || !absPath.startsWith(m_root + QLatin1Char('/'))) return;
    const QString rel = QDir(m_root).relativeFilePath(absPath);
    m_recent.removeAll(rel);
    m_recent.prepend(rel);
    while (m_recent.size() > 30) m_recent.removeLast();
}

QVector<FileIndex::Result> FileIndex::rank(const QStringList &files, const QString &query, int limit)
{
    QVector<Result> out;
    QString q = query;
    q.remove(QLatin1Char(' '));
    for (const QString &f : files) {
        const FuzzyMatch m = fuzzyMatch(q, f);
        if (m.ok) out.append(Result{f, m.score, m.positions});
    }
    const auto better = [](const Result &a, const Result &b) {
        if (a.score != b.score) return a.score > b.score;
        if (a.rel.size() != b.rel.size()) return a.rel.size() < b.rel.size();
        return a.rel < b.rel;
    };
    if (out.size() > limit) {
        std::partial_sort(out.begin(), out.begin() + limit, out.end(), better);
        out.resize(limit);
    } else {
        std::sort(out.begin(), out.end(), better);
    }
    return out;
}

static QString highlighted(const QString &text, int offset, const QVector<int> &positions)
{
    QString html;
    for (int i = 0; i < text.size(); ++i) {
        const QString ch = QString(text.at(i)).toHtmlEscaped();
        if (positions.contains(offset + i)) html += TokyoTheme::accentTag() + ch + QStringLiteral("</b></font>");
        else html += ch;
    }
    return html;
}

QVariantList FileIndex::toVariant(const QVector<Result> &results) const
{
    QVariantList list;
    for (const Result &r : results) {
        const int slash = int(r.rel.lastIndexOf(QLatin1Char('/')));
        const QString name = r.rel.mid(slash + 1);
        const QString dir = slash > 0 ? r.rel.left(slash) : QString();
        QVariantMap m;
        m[QStringLiteral("path")] = m_root + QLatin1Char('/') + r.rel;
        m[QStringLiteral("rel")] = r.rel;
        m[QStringLiteral("name")] = name;
        m[QStringLiteral("suffix")] = QFileInfo(name).suffix().toLower();
        m[QStringLiteral("nameHtml")] = highlighted(name, slash + 1, r.positions);
        m[QStringLiteral("dirHtml")] = highlighted(dir, 0, r.positions);
        list << m;
    }
    return list;
}

void FileIndex::search(const QString &query, int limit)
{
    if (QDateTime::currentMSecsSinceEpoch() - m_scannedAt > 8000 && m_ready) refresh();
    if (query.trimmed().isEmpty()) {
        QVector<Result> r;
        for (const QString &rel : m_recent) if (m_files.contains(rel) || QFileInfo::exists(m_root + QLatin1Char('/') + rel)) r.append(Result{rel, 0, {}});
        for (int i = 0; i < m_files.size() && r.size() < limit; ++i)
            if (!m_recent.contains(m_files.at(i))) r.append(Result{m_files.at(i), 0, {}});
        emit results(query, toVariant(r));
        return;
    }
    const int gen = ++m_searchGen;
    const QStringList files = m_files;
    QPointer<FileIndex> self(this);
    QThreadPool::globalInstance()->start([self, gen, files, query, limit] {
        const QVector<Result> r = rank(files, query, limit);
        QMetaObject::invokeMethod(qApp, [self, gen, query, r] {
            if (self && gen == self->m_searchGen) emit self->results(query, self->toVariant(r));
        }, Qt::QueuedConnection);
    });
}

QString FileIndex::onlyFileEnding(const QString &tail) const
{
    if (m_byNameFor != m_filesRevision) {
        m_byName.clear();
        m_byName.reserve(m_files.size());
        for (int i = 0; i < m_files.size(); ++i) m_byName.insert(m_files.at(i).section(QLatin1Char('/'), -1), i);
        m_byNameFor = m_filesRevision;
    }
    const QString ending = QLatin1Char('/') + tail;
    QString hit;
    const auto range = m_byName.equal_range(tail.section(QLatin1Char('/'), -1));
    for (auto it = range.first; it != range.second; ++it) {
        const QString &rel = m_files.at(it.value());
        if (rel != tail && !rel.endsWith(ending)) continue;
        if (!hit.isEmpty()) return {};
        hit = rel;
    }
    return hit;
}

#include "moc_fileindex.cpp"
