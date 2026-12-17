#include "fuzzy.h"

static bool isSeparator(QChar c)
{
    return c == QLatin1Char('/') || c == QLatin1Char('_') || c == QLatin1Char('-')
        || c == QLatin1Char('.') || c == QLatin1Char(' ');
}

static bool isWordStart(QStringView s, int i, int rangeStart)
{
    if (i == rangeStart) return true;
    const QChar prev = s.at(i - 1), cur = s.at(i);
    return isSeparator(prev) || (prev.isLower() && cur.isUpper());
}

// Matches query inside s[rangeStart..]; prefers a contiguous occurrence, else greedy.
static FuzzyMatch matchIn(QStringView q, QStringView s, int rangeStart)
{
    FuzzyMatch m;
    const QStringView range = s.mid(rangeStart);
    int sub = -1;
    for (int from = 0;;) {  // contiguous occurrence, preferring one at a word start
        const int i = range.indexOf(q, from, Qt::CaseInsensitive);
        if (i < 0) break;
        if (sub < 0) sub = i;
        if (isWordStart(s, rangeStart + i, rangeStart)) { sub = i; break; }
        from = i + 1;
    }
    if (sub >= 0) {
        for (int k = 0; k < q.size(); ++k) m.positions << rangeStart + sub + k;
    } else {
        int j = rangeStart;
        for (QChar qc : q) {
            const QChar lq = qc.toLower();
            while (j < s.size() && s.at(j).toLower() != lq) ++j;
            if (j >= s.size()) return m;
            m.positions << j++;
        }
    }
    int score = 0, prev = -2;
    for (int k = 0; k < m.positions.size(); ++k) {
        const int p = m.positions.at(k);
        score += 1;
        if (p == prev + 1) score += 10;
        else if (isWordStart(s, p, rangeStart)) score += 8;
        if (s.at(p) == q.at(k)) score += 1;
        prev = p;
    }
    m.ok = true;
    m.score = score;
    return m;
}

FuzzyMatch fuzzyMatch(QStringView query, QStringView path)
{
    if (query.isEmpty()) return FuzzyMatch{true, 0, {}};
    const int nameStart = int(path.lastIndexOf(QLatin1Char('/'))) + 1;
    FuzzyMatch m = matchIn(query, path, nameStart);
    if (m.ok) m.score += 100;
    else m = matchIn(query, path, 0);
    if (m.ok) m.score -= int(path.size()) / 4;
    return m;
}
