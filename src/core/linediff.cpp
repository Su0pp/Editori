#include "linediff.h"
#include <QHash>

namespace {
struct Seq {
    const QStringList &s;
    QVector<size_t> h;
    explicit Seq(const QStringList &list) : s(list)
    {
        h.reserve(list.size());
        for (const QString &l : list) h.append(qHash(l));
    }
};
inline bool same(const Seq &a, int i, const Seq &b, int j) { return a.h[i] == b.h[j] && a.s[i] == b.s[j]; }
}

QVector<DiffHunk> diffLines(const QStringList &aList, const QStringList &bList, int maxCost)
{
    const Seq A(aList), B(bList);
    int n = aList.size(), m = bList.size();
    int pre = 0;
    while (pre < n && pre < m && same(A, pre, B, pre)) ++pre;
    int suf = 0;
    while (suf < n - pre && suf < m - pre && same(A, n - 1 - suf, B, m - 1 - suf)) ++suf;
    const int N = n - pre - suf, M = m - pre - suf;
    QVector<DiffHunk> out;
    if (N == 0 && M == 0) return out;
    if (N == 0 || M == 0) { out.append({pre, N, pre, M}); return out; }

    // Myers over the middle, keeping each round's V slice for backtracking.
    const int maxD = qMin(maxCost, N + M);
    const int off = maxD + 1;
    QVector<int> V(2 * maxD + 3, 0);
    QVector<QVector<int>> trace;
    int foundD = -1;
    for (int d = 0; d <= maxD && foundD < 0; ++d) {
        for (int k = -d; k <= d; k += 2) {
            int x = (k == -d || (k != d && V[off + k - 1] < V[off + k + 1])) ? V[off + k + 1] : V[off + k - 1] + 1;
            int y = x - k;
            while (x < N && y < M && same(A, pre + x, B, pre + y)) { ++x; ++y; }
            V[off + k] = x;
            if (x >= N && y >= M) { foundD = d; break; }
        }
        trace.append(V.mid(off - d, 2 * d + 1));
    }
    if (foundD < 0) { out.append({pre, N, pre, M}); return out; }  // too different: one big change

    // Backtrack into single-step operations (reversed).
    enum Op : char { Eq, Ins, Del };
    QVector<char> ops;
    int x = N, y = M;
    for (int d = foundD; d > 0; --d) {
        const QVector<int> &prev = trace.at(d - 1);
        auto Vp = [&](int k) { return prev.at(k + (d - 1)); };
        const int k = x - y;
        const int pk = (k == -d || (k != d && Vp(k - 1) < Vp(k + 1))) ? k + 1 : k - 1;
        const int px = Vp(pk), py = px - pk;
        while (x > px && y > py) { ops.append(Eq); --x; --y; }
        if (x == px) { ops.append(Ins); --y; } else { ops.append(Del); --x; }
    }
    while (x > 0 && y > 0) { ops.append(Eq); --x; --y; }

    int ai = pre, bi = pre;
    DiffHunk cur{-1, 0, -1, 0};
    for (int i = ops.size() - 1; i >= 0; --i) {
        const char op = ops.at(i);
        if (op == Eq) {
            if (cur.aStart >= 0) { out.append(cur); cur = {-1, 0, -1, 0}; }
            ++ai; ++bi;
            continue;
        }
        if (cur.aStart < 0) cur = {ai, 0, bi, 0};
        if (op == Del) { ++cur.aCount; ++ai; } else { ++cur.bCount; ++bi; }
    }
    if (cur.aStart >= 0) out.append(cur);
    return out;
}

QVector<int> gutterMarks(const QStringList &base, const QStringList &current)
{
    QVector<int> marks(current.size(), 0);
    for (const DiffHunk &h : diffLines(base, current)) {
        if (h.bCount == 0) {
            if (h.bStart < current.size()) marks[h.bStart] |= GutterMark::DeletedAbove;
            else if (!current.isEmpty()) marks[current.size() - 1] |= GutterMark::DeletedBelow;
        } else {
            const int kind = h.aCount == 0 ? GutterMark::Added : GutterMark::Modified;
            for (int i = h.bStart; i < h.bStart + h.bCount; ++i) marks[i] |= kind;
        }
    }
    return marks;
}
