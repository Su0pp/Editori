#pragma once
#include <QObject>
#include <QStringList>
#include <QVector>

namespace DiffLineKind { enum : int { Context = 0, Added = 1, Removed = 2, Separator = 3 }; }

// An inline (unified) diff laid out as text lines with a kind and old/new line numbers each.
struct InlineDiff {
    QStringList lines;
    QVector<int> kinds;
    QVector<int> oldNumbers;  // 1-based, 0 = none
    QVector<int> newNumbers;
};

// Shows changed hunks with `context` unchanged lines around them; longer unchanged runs
// collapse into one separator line ("⋯ 12 unchanged lines").
InlineDiff buildInlineDiff(const QStringList &a, const QStringList &b, int context = 3);

// Per-line diff metadata for a read-only diff document (painted by CodeView).
class DiffInfo : public QObject {
    Q_OBJECT
public:
    explicit DiffInfo(QObject *parent = nullptr) : QObject(parent) {}
    void set(const InlineDiff &d) { m_kinds = d.kinds; m_old = d.oldNumbers; m_new = d.newNumbers; emit changed(); }
    int kindAt(int line) const { return m_kinds.value(line, DiffLineKind::Context); }
    int oldNumberAt(int line) const { return m_old.value(line, 0); }
    int newNumberAt(int line) const { return m_new.value(line, 0); }
    bool isEmpty() const { return m_kinds.isEmpty(); }
signals:
    void changed();
private:
    QVector<int> m_kinds, m_old, m_new;
};
