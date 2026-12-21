#include "projectsearch.h"
#include "tokyotheme.h"
#include "document.h"
#include "fileindex.h"
#include "openfile.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QStringDecoder>
#include <QThreadPool>

ProjectSearch::ProjectSearch(QObject *parent)
    : QAbstractListModel(parent), m_liveGeneration(std::make_shared<std::atomic<int>>(0)) {}

ProjectSearch::~ProjectSearch() { m_liveGeneration->store(-1); }

void ProjectSearch::setRoot(const QString &root)
{
    m_root = root;
    clear();
}

// ---------- globs ----------

static QRegularExpression globToRegex(const QString &glob)
{
    QString rx;
    for (int i = 0; i < glob.size(); ++i) {
        const QChar c = glob.at(i);
        if (c == QLatin1Char('*')) {
            if (i + 1 < glob.size() && glob.at(i + 1) == QLatin1Char('*')) { rx += QStringLiteral(".*"); ++i; }
            else rx += QStringLiteral("[^/]*");
        } else if (c == QLatin1Char('?')) {
            rx += QStringLiteral("[^/]");
        } else {
            rx += QRegularExpression::escape(QString(c));
        }
    }
    return QRegularExpression(QStringLiteral("\\A(?:") + rx + QStringLiteral(")\\z"));
}

// A glob with '/' matches the whole relative path; without one it matches any path segment.
bool ProjectSearch::globMatches(const QStringList &globs, const QString &rel)
{
    const QStringList segments = rel.split(QLatin1Char('/'));
    for (QString g : globs) {
        g = g.trimmed();
        if (g.isEmpty()) continue;
        if (g.startsWith(QLatin1String("./"))) g = g.mid(2);
        if (g.endsWith(QLatin1Char('/'))) g.chop(1);
        const QRegularExpression re = globToRegex(g);
        if (g.contains(QLatin1Char('/'))) {
            if (re.match(rel).hasMatch()) return true;
            // "src/**" style prefixes also match the folder itself
            if (g.endsWith(QLatin1String("/**")) && rel.startsWith(g.left(g.size() - 2))) return true;
        } else {
            for (const QString &s : segments) if (re.match(s).hasMatch()) return true;
        }
    }
    return false;
}

QString ProjectSearch::previewHtml(const QString &line, int col, int length)
{
    int start = 0;
    while (start < col && line.at(start).isSpace()) ++start;
    if (col - start > 40) start = col - 30;
    int end = qMin(int(line.size()), col + length + 120);
    QString html;
    if (start > 0 && !line.left(start).trimmed().isEmpty()) html += QStringLiteral("…");
    html += line.mid(start, col - start).toHtmlEscaped();
    html += QStringLiteral("<font color=\"#16161e\"><span style=\"background-color:%1\"><b>").arg(TokyoTheme::ui(TokyoTheme::Yellow).name());
    html += line.mid(col, length).toHtmlEscaped();
    html += QStringLiteral("</b></span></font>");
    html += line.mid(col + length, end - col - length).toHtmlEscaped();
    if (end < line.size()) html += QStringLiteral("…");
    html.replace(QLatin1Char('\t'), QStringLiteral("    "));
    return html;
}

// ---------- model ----------

int ProjectSearch::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : m_rows.size(); }

QHash<int, QByteArray> ProjectSearch::roleNames() const
{
    return {{KindRole, "kind"}, {PathRole, "path"}, {RelRole, "rel"}, {NameRole, "name"}, {DirRole, "dir"},
            {LineRole, "line"}, {ColRole, "col"}, {LengthRole, "length"}, {PreviewRole, "preview"},
            {MatchCountRole, "matchCount"}, {ExpandedRole, "expanded"}, {SuffixRole, "suffix"}};
}

QVariant ProjectSearch::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size()) return {};
    const Row &r = m_rows.at(index.row());
    const FileResult &f = m_results.at(r.file);
    switch (role) {
    case KindRole: return r.match < 0 ? QStringLiteral("file") : QStringLiteral("match");
    case PathRole: return f.path;
    case RelRole: return f.rel;
    case NameRole: return f.rel.section(QLatin1Char('/'), -1);
    case DirRole: return f.rel.contains(QLatin1Char('/')) ? f.rel.section(QLatin1Char('/'), 0, -2) : QString();
    case SuffixRole: return QFileInfo(f.rel).suffix().toLower();
    case MatchCountRole: return f.matches.size();
    case ExpandedRole: return !m_collapsed.contains(r.file);
    default: break;
    }
    if (r.match < 0) return {};
    const LineMatch &m = f.matches.at(r.match);
    switch (role) {
    case LineRole: return m.line;
    case ColRole: return m.col;
    case LengthRole: return m.length;
    case PreviewRole: return m.preview;
    default: return {};
    }
}

void ProjectSearch::rebuildRows()
{
    m_rows.clear();
    for (int i = 0; i < m_results.size(); ++i) {
        m_rows.append(Row{i, -1});
        if (!m_collapsed.contains(i))
            for (int j = 0; j < m_results.at(i).matches.size(); ++j) m_rows.append(Row{i, j});
    }
}

void ProjectSearch::toggle(int row)
{
    if (row < 0 || row >= m_rows.size()) return;
    const int file = m_rows.at(row).file;
    const int header = row - (m_rows.at(row).match < 0 ? 0 : m_rows.at(row).match + 1);
    const int n = m_results.at(file).matches.size();
    if (m_collapsed.contains(file)) {
        m_collapsed.remove(file);
        beginInsertRows({}, header + 1, header + n);
        for (int j = 0; j < n; ++j) m_rows.insert(header + 1 + j, Row{file, j});
        endInsertRows();
    } else {
        m_collapsed.insert(file);
        if (n > 0) {
            beginRemoveRows({}, header + 1, header + n);
            m_rows.remove(header + 1, n);
            endRemoveRows();
        }
    }
    emit dataChanged(index(header), index(header), {ExpandedRole});
}

void ProjectSearch::clear()
{
    cancel();
    beginResetModel();
    m_results.clear();
    m_rows.clear();
    m_collapsed.clear();
    m_matchTotal = 0;
    m_limited = false;
    m_error.clear();
    endResetModel();
    emit stateChanged();
}

void ProjectSearch::cancel()
{
    ++m_generation;
    m_liveGeneration->store(m_generation);
    if (m_searching) { m_searching = false; emit stateChanged(); }
}

// ---------- searching ----------

static bool decodeText(const QByteArray &data, QString *text)
{
    if (data.left(8192).contains('\0')) return false;
    QStringDecoder dec(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    *text = dec.decode(data);
    return !dec.hasError();
}

void ProjectSearch::search(const QString &pattern, bool caseSensitive, bool wholeWord, bool regex,
                           const QString &include, const QString &exclude)
{
    clear();
    m_query = SearchQuery{pattern, caseSensitive, wholeWord, regex};
    m_include = include;
    m_exclude = exclude;
    QString error;
    const QRegularExpression re = m_query.compile(&error);
    if (!error.isEmpty()) { m_error = error; emit stateChanged(); return; }
    if (pattern.isEmpty() || m_root.isEmpty()) return;

    // Snapshot open buffers on the UI thread.
    QHash<QString, QString> buffers;
    if (m_openFiles)
        for (OpenFile *f : m_openFiles())
            if (!f->isUntitled()) buffers.insert(f->path(), f->doc()->text());

    const int gen = m_generation;
    m_searching = true;
    emit stateChanged();

    const QString root = m_root;
    const QStringList inc = include.split(QLatin1Char(','), Qt::SkipEmptyParts);
    const QStringList exc = exclude.split(QLatin1Char(','), Qt::SkipEmptyParts);
    auto live = m_liveGeneration;
    QPointer<ProjectSearch> self(this);
    QThreadPool::globalInstance()->start([=] {
        const QStringList files = FileIndex::scan(root);
        QVector<FileResult> batch;
        QElapsedTimer flushTimer;
        flushTimer.start();
        int total = 0;
        bool limited = false;
        const auto flush = [&](bool force) {
            if (batch.isEmpty() || (!force && flushTimer.elapsed() < 80)) return;
            const QVector<FileResult> out = batch;
            batch.clear();
            flushTimer.restart();
            const bool lim = limited;
            QMetaObject::invokeMethod(qApp, [self, gen, out, lim] {
                if (self) self->appendResults(gen, out, lim);
            }, Qt::QueuedConnection);
        };
        for (const QString &rel : files) {
            if (live->load() != gen) return;
            if (!inc.isEmpty() && !globMatches(inc, rel)) continue;
            if (!exc.isEmpty() && globMatches(exc, rel)) continue;
            const QString path = root + QLatin1Char('/') + rel;
            QString text;
            auto it = buffers.constFind(path);
            if (it != buffers.constEnd()) {
                text = it.value();
            } else {
                QFile f(path);
                if (f.size() > kMaxFileSize || !f.open(QIODevice::ReadOnly)) continue;
                if (!decodeText(f.readAll(), &text)) continue;
            }
            FileResult fr{path, rel, {}};
            int lineNo = 0;
            for (QStringView line : QStringView(text).split(QLatin1Char('\n'))) {
                if (live->load() != gen) return;  // cancelled mid-file (e.g. a very slow regex)
                if (line.endsWith(QLatin1Char('\r'))) line.chop(1);
                const QString l = line.toString();
                const auto hits = findInLine(l, re, kMaxMatches - total);
                for (const auto &h : hits) fr.matches.append(LineMatch{lineNo, h.first, h.second, previewHtml(l, h.first, h.second)});
                total += hits.size();
                ++lineNo;
                if (total >= kMaxMatches) { limited = true; break; }
            }
            if (!fr.matches.isEmpty()) batch.append(fr);
            flush(false);
            if (limited) break;
        }
        flush(true);
        QMetaObject::invokeMethod(qApp, [self, gen] { if (self) self->finish(gen); }, Qt::QueuedConnection);
    });
}

void ProjectSearch::appendResults(int generation, const QVector<FileResult> &batch, bool limited)
{
    if (generation != m_generation) return;
    int added = 0;
    for (const FileResult &f : batch) added += 1 + f.matches.size();
    const int first = m_rows.size();
    beginInsertRows({}, first, first + added - 1);
    for (const FileResult &f : batch) {
        const int fi = m_results.size();
        m_results.append(f);
        m_rows.append(Row{fi, -1});
        for (int j = 0; j < f.matches.size(); ++j) m_rows.append(Row{fi, j});
        m_matchTotal += f.matches.size();
    }
    endInsertRows();
    m_limited = m_limited || limited;
    emit stateChanged();
}

void ProjectSearch::finish(int generation)
{
    if (generation != m_generation) return;
    m_searching = false;
    emit stateChanged();
}

// ---------- replace ----------

OpenFile *ProjectSearch::openFileFor(const QString &path) const
{
    if (!m_openFiles) return nullptr;
    for (OpenFile *f : m_openFiles()) if (f->path() == path) return f;
    return nullptr;
}

int ProjectSearch::replaceAll(const QString &replacement)
{
    if (m_query.pattern.isEmpty()) return 0;
    const QVector<FileResult> results = m_results;
    int replaced = 0;
    QStringList failures;
    for (const FileResult &r : results) {
        FindController fc;
        fc.setQuery(m_query);
        if (OpenFile *open = openFileFor(r.path)) {
            fc.setDocumentObject(open->doc());
            replaced += fc.replaceAll(replacement);  // stays in the editor, undoable, unsaved
            continue;
        }
        OpenFile tmp;
        QString err;
        if (!tmp.load(r.path, &err)) { failures << err; continue; }
        fc.setDocumentObject(tmp.doc());
        const int n = fc.replaceAll(replacement);
        if (n > 0 && !tmp.save(&err)) { failures << err; continue; }
        replaced += n;
    }
    m_error = failures.isEmpty() ? QString() : failures.join(QLatin1Char('\n'));
    const QString keepError = m_error;
    search(m_query.pattern, m_query.caseSensitive, m_query.wholeWord, m_query.regex, m_include, m_exclude);
    if (!keepError.isEmpty()) { m_error = keepError; emit stateChanged(); }
    return replaced;
}

#include "moc_projectsearch.cpp"
