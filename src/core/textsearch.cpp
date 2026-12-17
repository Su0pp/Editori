#include "textsearch.h"
#include "document.h"
#include <QElapsedTimer>
#include <QTimer>
#include <algorithm>

QRegularExpression SearchQuery::compile(QString *error) const
{
    error->clear();
    if (pattern.isEmpty()) return QRegularExpression();
    QString p = regex ? pattern : QRegularExpression::escape(pattern);
    if (wholeWord) p = QStringLiteral("\\b(?:") + p + QStringLiteral(")\\b");
    QRegularExpression::PatternOptions opts = QRegularExpression::UseUnicodePropertiesOption;
    if (!caseSensitive) opts |= QRegularExpression::CaseInsensitiveOption;
    QRegularExpression re(p, opts);
    if (!re.isValid()) {
        *error = re.errorString();
        return QRegularExpression(QStringLiteral("(")) ;  // stays invalid
    }
    re.optimize();
    return re;
}

QVector<QPair<int, int>> findInLine(const QString &line, const QRegularExpression &re, int cap)
{
    QVector<QPair<int, int>> out;
    if (!re.isValid() || re.pattern().isEmpty() || cap <= 0) return out;
    auto it = re.globalMatch(line);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        if (m.capturedLength(0) == 0) continue;  // zero-width matches are skipped
        out.append({int(m.capturedStart(0)), int(m.capturedLength(0))});
        if (out.size() >= cap) break;
    }
    return out;
}

QString expandReplacement(const QRegularExpressionMatch &m, const QString &repl, bool regex)
{
    if (!regex) return repl;
    QString out;
    const int groups = m.lastCapturedIndex();
    for (int i = 0; i < repl.size(); ++i) {
        const QChar c = repl.at(i);
        const QChar n = i + 1 < repl.size() ? repl.at(i + 1) : QChar();
        if (c == QLatin1Char('$') && !n.isNull()) {
            if (n == QLatin1Char('$')) { out += QLatin1Char('$'); ++i; continue; }
            if (n == QLatin1Char('&')) { out += m.captured(0); ++i; continue; }
            if (n.isDigit()) {
                int g = n.digitValue(), used = 1;
                const QChar n2 = i + 2 < repl.size() ? repl.at(i + 2) : QChar();
                if (n2.isDigit() && g * 10 + n2.digitValue() <= groups) { g = g * 10 + n2.digitValue(); used = 2; }
                if (g <= groups) { out += m.captured(g); i += used; continue; }
            }
        }
        if (c == QLatin1Char('\\') && !n.isNull()) {
            if (n == QLatin1Char('n')) { out += QLatin1Char('\n'); ++i; continue; }
            if (n == QLatin1Char('t')) { out += QLatin1Char('\t'); ++i; continue; }
            if (n == QLatin1Char('\\')) { out += QLatin1Char('\\'); ++i; continue; }
        }
        out += c;
    }
    return out;
}

// ---------- FindController ----------

FindController::FindController(QObject *parent) : QObject(parent) {}

QObject *FindController::documentObject() const { return m_doc; }

void FindController::setDocumentObject(QObject *o)
{
    auto *d = qobject_cast<Document *>(o);
    if (d == m_doc) return;
    if (m_doc) disconnect(m_doc, nullptr, this, nullptr);
    m_doc = d;
    if (m_doc) {
        connect(m_doc, &Document::contentsChanged, this, &FindController::onEdited);
        connect(m_doc, &Document::reset, this, &FindController::onEdited);
        connect(m_doc, &Document::cursorsChanged, this, &FindController::matchesChanged);  // current changes
    }
    emit documentChanged();
    rescan();
}

void FindController::setQuery(const SearchQuery &q)
{
    if (q.pattern == m_query.pattern && q.caseSensitive == m_query.caseSensitive
        && q.wholeWord == m_query.wholeWord && q.regex == m_query.regex && m_re.isValid() == !q.pattern.isEmpty())
        return;
    m_query = q;
    m_re = m_query.compile(&m_error);
    emit queryChanged();
    rescan();
}

void FindController::setActive(bool a)
{
    if (a == m_active) return;
    m_active = a;
    emit activeChanged();
    if (m_active && m_stale) startScan(kQueryBudgetMs);
    emit matchesChanged();  // repaint (highlights show only while active)
}

void FindController::onEdited()
{
    if (!m_doc) return;
    if (!m_active) { m_stale = true; return; }
    startScan(kEditBudgetMs);
}

void FindController::rescan() { startScan(kQueryBudgetMs); }

void FindController::startScan(int budgetMs)
{
    const bool wasScanning = isScanning();
    ++m_scanGen;
    m_stale = false;
    m_pending.clear();
    m_pendingLimited = false;
    if (!m_doc || !m_re.isValid() || !m_error.isEmpty() || m_query.pattern.isEmpty()) {
        m_scanLine = -1;
        m_matches.clear();
        m_limited = false;
        emit matchesChanged();
        if (wasScanning) emit scanningChanged();
        return;
    }
    m_scanLine = 0;
    if (!wasScanning) emit scanningChanged();
    runSlice(m_scanGen, budgetMs);
}

// Scans lines until the budget runs out, then continues from the event loop, so a
// pathological regex never blocks the UI for more than about one line's match time.
void FindController::runSlice(int generation, int budgetMs)
{
    if (generation != m_scanGen || m_scanLine < 0 || !m_doc) return;
    QElapsedTimer t;
    t.start();
    const int lines = m_doc->lineCount();
    while (m_scanLine < lines) {
        const int l = m_scanLine++;
        const auto hits = findInLine(m_doc->line(l), m_re, kMaxMatches - int(m_pending.size()));
        for (const auto &h : hits) m_pending.append(TextRange{{l, h.first}, {l, h.first + h.second}});
        if (m_pending.size() >= kMaxMatches) { m_pendingLimited = true; break; }
        if (budgetMs >= 0 && t.elapsed() >= budgetMs && m_scanLine < lines) {
            QTimer::singleShot(0, this, [this, generation] { runSlice(generation, kSliceMs); });
            return;
        }
    }
    m_matches = m_pending;
    m_limited = m_pendingLimited;
    m_pending.clear();
    m_scanLine = -1;
    emit matchesChanged();
    emit scanningChanged();
}

void FindController::ensureComplete()
{
    if (m_stale) { startScan(-1); return; }
    if (isScanning()) runSlice(m_scanGen, -1);
}

int FindController::current() const
{
    if (!m_doc || m_matches.isEmpty()) return 0;
    const Cursor &c = m_doc->primary();
    const TextRange sel{c.start(), c.end()};
    auto it = std::lower_bound(m_matches.begin(), m_matches.end(), sel.a,
                               [](const TextRange &r, TextPos p) { return r.a < p; });
    if (it != m_matches.end() && *it == sel) return int(it - m_matches.begin()) + 1;
    return 0;
}

QPair<int, int> FindController::matchesInLines(int firstLine, int lastLine) const
{
    auto lo = std::lower_bound(m_matches.begin(), m_matches.end(), firstLine,
                               [](const TextRange &r, int l) { return r.a.line < l; });
    auto hi = std::upper_bound(m_matches.begin(), m_matches.end(), lastLine,
                               [](int l, const TextRange &r) { return l < r.a.line; });
    return {int(lo - m_matches.begin()), int(hi - m_matches.begin())};
}

void FindController::select(int index)
{
    if (!m_doc || index < 0 || index >= m_matches.size()) return;
    const TextRange &r = m_matches.at(index);
    m_doc->setCursors({Cursor{r.b, r.a, -1}});
}

void FindController::next()
{
    ensureComplete();
    if (!m_doc || m_matches.isEmpty()) return;
    const int cur = current();
    if (cur > 0) { select(cur % m_matches.size()); return; }
    const TextPos from = m_doc->primary().end();
    auto it = std::lower_bound(m_matches.begin(), m_matches.end(), from,
                               [](const TextRange &r, TextPos p) { return r.a < p; });
    select(it == m_matches.end() ? 0 : int(it - m_matches.begin()));
}

void FindController::previous()
{
    ensureComplete();
    if (!m_doc || m_matches.isEmpty()) return;
    const int cur = current();
    const int n = m_matches.size();
    if (cur > 0) { select((cur - 2 + n) % n); return; }
    const TextPos from = m_doc->primary().start();
    auto it = std::lower_bound(m_matches.begin(), m_matches.end(), from,
                               [](const TextRange &r, TextPos p) { return r.a < p; });
    const int idx = int(it - m_matches.begin()) - 1;
    select(idx < 0 ? n - 1 : idx);
}

QString FindController::replacementFor(const TextRange &r, const QString &replacement) const
{
    if (!m_query.regex) return replacement;
    const QString &line = m_doc->line(r.a.line);
    const int len = r.b.col - r.a.col;
    QRegularExpressionMatch m = m_re.match(line, r.a.col, QRegularExpression::NormalMatch,
                                           QRegularExpression::AnchorAtOffsetMatchOption);
    if (!m.hasMatch() || m.capturedLength(0) != len) {
        // Re-find exactly the highlighted match (global matching retries past empty matches).
        auto it = m_re.globalMatch(line);
        while (it.hasNext()) {
            const QRegularExpressionMatch g = it.next();
            if (g.capturedStart(0) == r.a.col && g.capturedLength(0) == len) { m = g; break; }
            if (g.capturedStart(0) > r.a.col) break;
        }
    }
    return m.hasMatch() && m.capturedLength(0) == len ? expandReplacement(m, replacement, true) : replacement;
}

void FindController::replaceCurrent(const QString &replacement)
{
    if (!m_doc) return;
    ensureComplete();
    const int cur = current();
    if (cur == 0) { next(); return; }
    const TextRange r = m_matches.at(cur - 1);
    const QString text = replacementFor(r, replacement);
    m_doc->replaceRanges({r}, {text});  // triggers a rescan
    // Select the next match after the replaced text.
    const TextPos after = Document::mapThroughEdit(r.b, r.a, r.b, Document::posAfterText(r.a, text));
    m_doc->setCursor(after);
    next();
}

int FindController::replaceAll(const QString &replacement)
{
    ensureComplete();
    if (!m_doc || m_matches.isEmpty()) return 0;
    QStringList texts;
    texts.reserve(m_matches.size());
    for (const TextRange &r : m_matches) texts << replacementFor(r, replacement);
    const QVector<TextRange> ranges = m_matches;
    m_doc->replaceRanges(ranges, texts);
    return ranges.size();
}

void FindController::selectAll()
{
    ensureComplete();
    if (!m_doc || m_matches.isEmpty()) return;
    QVector<Cursor> cs;
    cs.reserve(m_matches.size());
    for (const TextRange &r : m_matches) cs.append(Cursor{r.b, r.a, -1});
    m_doc->setCursors(cs, 0);
}

void FindController::markOrigin()
{
    if (m_doc) m_origin = m_doc->primary().start();
}

void FindController::jumpFromOrigin()
{
    if (!m_doc) return;
    ensureComplete();
    if (m_matches.isEmpty()) { m_doc->setCursor(m_origin); return; }
    auto it = std::lower_bound(m_matches.begin(), m_matches.end(), m_origin,
                               [](const TextRange &r, TextPos p) { return r.a < p; });
    select(it == m_matches.end() ? 0 : int(it - m_matches.begin()));
}

#include "moc_textsearch.cpp"
