#pragma once
#include <QStringList>
#include <QVector>

// A changed region: a[aStart, aStart+aCount) became b[bStart, bStart+bCount).
struct DiffHunk { int aStart, aCount, bStart, bCount; };

// Line diff (Myers, after trimming common prefix/suffix). If the edit distance of the middle
// exceeds maxCost, the whole middle is reported as one changed hunk (fast, never freezes).
QVector<DiffHunk> diffLines(const QStringList &a, const QStringList &b, int maxCost = 4000);

namespace GutterMark { enum : int { Added = 1, Modified = 2, DeletedAbove = 4, DeletedBelow = 8 }; }

// Per line of `current`: bit flags from GutterMark (0 = unchanged).
QVector<int> gutterMarks(const QStringList &base, const QStringList &current);
