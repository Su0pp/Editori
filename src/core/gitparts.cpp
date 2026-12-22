#include "gitparts.h"

namespace GitParts {

QVector<QPair<bool, int>> compose(const QVector<DiffHunk> &hunks, int oldCount, int newCount, const Selection &sel, bool reverse)
{
    QVector<QPair<bool, int>> out;
    int ai = 0, bi = 0;
    for (const DiffHunk &h : hunks) {
        for (; ai < h.aStart; ++ai, ++bi) out.append({reverse, reverse ? bi : ai});
        // Old and new lines are matched up by position, so taking the first of two changed lines
        // keeps their order. New lines wait until the old ones beside them are out.
        QVector<int> waiting;
        auto flush = [&] { for (int w : std::as_const(waiting)) out.append({true, w}); waiting.clear(); };
        for (int i = 0; i < qMax(h.aCount, h.bCount); ++i) {
            const int a = h.aStart + i, b = h.bStart + i;
            const bool old = i < h.aCount && sel.removed.contains(a) == reverse;
            const bool now = i < h.bCount && sel.added.contains(b) != reverse;
            if (old) { if (!now) flush(); out.append({false, a}); }
            if (now) { if (old || !waiting.isEmpty()) waiting << b; else out.append({true, b}); }
        }
        flush();
        ai = h.aStart + h.aCount;
        bi = h.bStart + h.bCount;
    }
    for (; ai < oldCount && bi < newCount; ++ai, ++bi) out.append({reverse, reverse ? bi : ai});
    return out;
}

bool selectsAll(const QVector<DiffHunk> &hunks, const Selection &sel)
{
    for (const DiffHunk &h : hunks) {
        for (int i = 0; i < h.aCount; ++i) if (!sel.removed.contains(h.aStart + i)) return false;
        for (int i = 0; i < h.bCount; ++i) if (!sel.added.contains(h.bStart + i)) return false;
    }
    return true;
}

QStringList textLines(QString text)
{
    text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    if (text.isEmpty()) return {};
    if (text.endsWith(QLatin1Char('\n'))) text.chop(1);
    return text.split(QLatin1Char('\n'));
}

static QVector<QByteArray> rawLines(const QByteArray &t)
{
    QVector<QByteArray> out;
    for (int from = 0; from < t.size();) {
        const int nl = t.indexOf('\n', from);
        const int to = nl < 0 ? t.size() : nl + 1;
        out << t.mid(from, to - from);
        from = to;
    }
    return out;
}

QByteArray composeBytes(const QByteArray &oldText, const QByteArray &newText, const Selection &sel, bool reverse, bool keepRest)
{
    const QVector<DiffHunk> hunks = diffLines(textLines(QString::fromUtf8(oldText)), textLines(QString::fromUtf8(newText)));
    if (!keepRest && selectsAll(hunks, sel)) return reverse ? oldText : newText;
    const QVector<QByteArray> a = rawLines(oldText), b = rawLines(newText);
    QByteArray out;
    for (const auto &l : compose(hunks, a.size(), b.size(), sel, reverse)) {
        if (!out.isEmpty() && !out.endsWith('\n')) out += '\n';   // was the last line, isn't any more
        out += l.first ? b.at(l.second) : a.at(l.second);
    }
    return out;
}

Selection pickInNew(const QVector<DiffHunk> &hunks, int from, int to, bool whole)
{
    Selection s;
    for (const DiffHunk &h : hunks) {
        const int last = h.bStart + h.bCount - 1;
        // Lines that were only deleted sit between two lines of the new text: either one will do.
        const bool touches = h.bCount > 0 ? from <= last && to >= h.bStart : from <= h.bStart && to >= h.bStart - 1;
        if (!touches) continue;
        int picked = 0;
        for (int i = 0; i < h.bCount; ++i)
            if (whole || (h.bStart + i >= from && h.bStart + i <= to)) { s.added.insert(h.bStart + i); ++picked; }
        for (int i = 0; i < h.aCount; ++i)
            if (picked == h.bCount || (i < h.bCount && s.added.contains(h.bStart + i))) s.removed.insert(h.aStart + i);
    }
    return s;
}
}
