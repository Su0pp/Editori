#pragma once
#include <QByteArray>
#include <QPair>
#include <QSet>
#include <QStringList>
#include <QVector>
#include "linediff.h"

#include <QMetaType>

// Applying only part of a change from a (old) to b (new).
namespace GitParts {

// The lines picked, 0-based: `removed` in the old text, `added` in the new one.
struct Selection { QSet<int> removed, added; bool isEmpty() const { return removed.isEmpty() && added.isEmpty(); } };

// The lines of the result as (from new?, line). Forward: old with the picked changes made (staging).
// Reverse: new with the picked changes undone (unstaging, discarding).
QVector<QPair<bool, int>> compose(const QVector<DiffHunk> &hunks, int oldCount, int newCount, const Selection &sel, bool reverse);
bool selectsAll(const QVector<DiffHunk> &hunks, const Selection &sel);

// Lines without their endings, the way diffs show them.
QStringList textLines(QString text);
// The same on raw file contents: line endings and undecodable bytes survive.
// Taking everything gives exactly the other text, unless `keepRest`: then lines that only differ
// in their endings stay as they are.
QByteArray composeBytes(const QByteArray &oldText, const QByteArray &newText, const Selection &sel, bool reverse, bool keepRest = false);

// The changes touching lines [from, to] of the new text: whole, or only the lines inside.
Selection pickInNew(const QVector<DiffHunk> &hunks, int from, int to, bool whole);

// Some changed lines as the user saw them: the choice, and the very texts it was made in.
struct Part {
    QString path;
    bool staged = false;
    QStringList oldLines, newLines;
    Selection sel;
    bool all() const { return selectsAll(diffLines(oldLines, newLines), sel); }
};
}
Q_DECLARE_METATYPE(GitParts::Part)
