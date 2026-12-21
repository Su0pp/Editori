#include "diffinfo.h"
#include "linediff.h"

InlineDiff buildInlineDiff(const QStringList &a, const QStringList &b, int context)
{
    InlineDiff d;
    auto add = [&](const QString &text, int kind, int oldNo, int newNo) {
        d.lines << text; d.kinds << kind; d.oldNumbers << oldNo; d.newNumbers << newNo;
    };
    auto separator = [&](int count) {
        add(QStringLiteral("⋯ %1 unchanged line%2").arg(count).arg(count == 1 ? "" : "s"), DiffLineKind::Separator, 0, 0);
    };
    const QVector<DiffHunk> hunks = diffLines(a, b);
    int ai = 0, bi = 0;  // next unshown line in a / b (unchanged regions advance both)
    for (int h = 0; h < hunks.size(); ++h) {
        const DiffHunk &hk = hunks.at(h);
        const int gap = hk.aStart - ai;  // unchanged lines before this hunk
        const int lead = qMin(gap, context);
        const int trailPrev = h == 0 ? 0 : qMin(gap, context);
        // trailing context of the previous hunk
        for (int i = 0; i < trailPrev; ++i) add(a.at(ai + i), DiffLineKind::Context, ai + i + 1, bi + i + 1);
        const int hidden = gap - trailPrev - lead;
        if (hidden > 0) separator(hidden);
        // hidden < 0: the context windows overlap, so the whole gap is shown once below
        const int leadStart = hidden >= 0 ? gap - lead : trailPrev;
        for (int i = leadStart; i < gap; ++i) add(a.at(ai + i), DiffLineKind::Context, ai + i + 1, bi + i + 1);
        for (int i = 0; i < hk.aCount; ++i) add(a.at(hk.aStart + i), DiffLineKind::Removed, hk.aStart + i + 1, 0);
        for (int i = 0; i < hk.bCount; ++i) add(b.at(hk.bStart + i), DiffLineKind::Added, 0, hk.bStart + i + 1);
        ai = hk.aStart + hk.aCount;
        bi = hk.bStart + hk.bCount;
    }
    const int rest = a.size() - ai;
    const int trail = hunks.isEmpty() ? 0 : qMin(rest, context);
    for (int i = 0; i < trail; ++i) add(a.at(ai + i), DiffLineKind::Context, ai + i + 1, bi + i + 1);
    if (rest - trail > 0 && !hunks.isEmpty()) separator(rest - trail);
    if (hunks.isEmpty()) add(QStringLiteral("No changes"), DiffLineKind::Separator, 0, 0);
    return d;
}

#include "moc_diffinfo.cpp"
