#include "document.h"
#include "snippet.h"
#include "textsearch.h"
#include <QDateTime>
#include <algorithm>

Document::Document(QObject *parent) : QObject(parent), m_snippetRun(new SnippetRun(this))
{
    m_cursors = {Cursor{}};
}

void Document::setText(const QString &text)
{
    const bool wasModified = isModified();
    m_buf.setText(text);
    m_cursors = {Cursor{}};
    m_primary = 0;
    m_undo.clear();
    m_undoPos = m_savedPos = 0;
    emit reset();
    emit contentsChanged();
    emit cursorsChanged();
    if (wasModified) emit modifiedChanged(false);
}

int Document::visualCol(int line, int col) const
{
    const QString &s = m_buf.line(line);
    int v = 0;
    for (int i = 0; i < col && i < s.size(); ++i) {
        if (s.at(i) == QLatin1Char('\t')) v += m_tabWidth - (v % m_tabWidth);
        else if (!s.at(i).isLowSurrogate()) ++v;
    }
    return v;
}

int Document::colForVisual(int line, int vcol) const
{
    const QString &s = m_buf.line(line);
    int v = 0;
    for (int i = 0; i < s.size(); ++i) {
        if (s.at(i).isLowSurrogate()) continue;
        int w = s.at(i) == QLatin1Char('\t') ? m_tabWidth - (v % m_tabWidth) : 1;
        if (v + w > vcol) return (vcol - v) * 2 >= w ? (s.at(i).isHighSurrogate() ? i + 2 : i + 1) : i;
        v += w;
    }
    return s.size();
}

// ---------- cursors ----------

void Document::normalize()
{
    for (Cursor &c : m_cursors) { c.pos = m_buf.clamp(c.pos); c.anchor = m_buf.clamp(c.anchor); }
    if (m_cursors.isEmpty()) m_cursors = {Cursor{}};
    m_primary = qBound(0, m_primary, int(m_cursors.size()) - 1);
    const Cursor prim = m_cursors.at(m_primary);
    std::stable_sort(m_cursors.begin(), m_cursors.end(), [](const Cursor &x, const Cursor &y) {
        return x.start() < y.start();
    });
    QVector<Cursor> out;
    for (const Cursor &c : m_cursors) {
        if (!out.isEmpty()) {
            Cursor &p = out.last();
            const bool overlap = c.start() < p.end()
                || (c.start() == p.end() && (!c.hasSelection() || !p.hasSelection()));
            if (overlap) {
                const TextPos s = qMin(p.start(), c.start());
                const TextPos e = qMax(p.end(), c.end());
                const bool forward = !(p.pos < p.anchor);
                p.anchor = forward ? s : e;
                p.pos = forward ? e : s;
                continue;
            }
        }
        out.append(c);
    }
    m_cursors = out;
    m_primary = 0;
    for (int i = 0; i < m_cursors.size(); ++i) {
        const Cursor &c = m_cursors.at(i);
        if (c.start() <= prim.pos && prim.pos <= c.end()) { m_primary = i; break; }
    }
}

void Document::setCursors(const QVector<Cursor> &cursors, int primary)
{
    m_cursors = cursors;
    m_primary = primary < 0 ? int(cursors.size()) - 1 : primary;
    normalize();
    m_breakMerge = true;
    emit cursorsChanged();
}

void Document::setCursor(TextPos p)
{
    p = m_buf.clamp(p);
    setCursors({Cursor{p, p, -1}});
}

void Document::addCursor(TextPos p)
{
    p = m_buf.clamp(p);
    QVector<Cursor> cs = m_cursors;
    // Alt+click on an existing caret removes it (if more than one).
    for (int i = 0; i < cs.size(); ++i) {
        if (!cs[i].hasSelection() && cs[i].pos == p && cs.size() > 1) {
            cs.removeAt(i);
            setCursors(cs, int(cs.size()) - 1);
            return;
        }
    }
    cs.append(Cursor{p, p, -1});
    setCursors(cs, int(cs.size()) - 1);
}

void Document::collapseToPrimary()
{
    Cursor c = primary();
    if (m_cursors.size() == 1 && c.hasSelection()) c.anchor = c.pos;
    setCursors({c});
}

TextPos Document::prevCharPos(TextPos p) const
{
    if (p.col == 0) return p.line == 0 ? p : TextPos{p.line - 1, int(m_buf.line(p.line - 1).size())};
    const QString &s = m_buf.line(p.line);
    int c = p.col - 1;
    if (c > 0 && s.at(c).isLowSurrogate() && s.at(c - 1).isHighSurrogate()) --c;
    return {p.line, c};
}

TextPos Document::nextCharPos(TextPos p) const
{
    const QString &s = m_buf.line(p.line);
    if (p.col >= s.size()) return p.line + 1 >= m_buf.lineCount() ? p : TextPos{p.line + 1, 0};
    int c = p.col + 1;
    if (c < s.size() && s.at(c).isLowSurrogate() && s.at(c - 1).isHighSurrogate()) ++c;
    return {p.line, c};
}

TextPos Document::moved(const Cursor &cur, Move m, int &pref) const
{
    TextPos p = cur.pos;
    const auto vertical = [&](int dl) {
        if (pref < 0) pref = visualCol(p.line, p.col);
        int l = p.line + dl;
        if (l < 0) return TextPos{0, 0};
        if (l >= m_buf.lineCount()) return m_buf.endPos();
        return TextPos{l, colForVisual(l, pref)};
    };
    switch (m) {
    case Left: pref = -1; return prevCharPos(p);
    case Right: pref = -1; return nextCharPos(p);
    case Up: return vertical(-1);
    case Down: return vertical(1);
    case PageUp: return vertical(-m_pageLines);
    case PageDown: return vertical(m_pageLines);
    case WordLeft: {
        pref = -1;
        if (p.col == 0) return prevCharPos(p);
        const QString &s = m_buf.line(p.line);
        int c = p.col;
        while (c > 0 && !isWordChar(s.at(c - 1))) --c;
        while (c > 0 && isWordChar(s.at(c - 1))) --c;
        return {p.line, c};
    }
    case WordRight: {
        pref = -1;
        const QString &s = m_buf.line(p.line);
        if (p.col >= s.size()) return nextCharPos(p);
        int c = p.col;
        while (c < s.size() && !isWordChar(s.at(c))) ++c;
        while (c < s.size() && isWordChar(s.at(c))) ++c;
        return {p.line, c};
    }
    case LineStart: {
        pref = -1;
        const QString &s = m_buf.line(p.line);
        int fnw = 0;
        while (fnw < s.size() && s.at(fnw).isSpace()) ++fnw;
        return {p.line, p.col == fnw ? 0 : fnw};
    }
    case LineEnd: pref = -1; return {p.line, int(m_buf.line(p.line).size())};
    case DocStart: pref = -1; return {0, 0};
    case DocEnd: pref = -1; return m_buf.endPos();
    }
    return p;
}

void Document::moveCursors(Move m, bool select)
{
    for (Cursor &c : m_cursors) {
        if (!select && c.hasSelection() && (m == Left || m == Right)) {
            c.pos = c.anchor = (m == Left ? c.start() : c.end());
            c.preferredCol = -1;
            continue;
        }
        int pref = c.preferredCol;
        c.pos = moved(c, m, pref);
        c.preferredCol = pref;
        if (!select) c.anchor = c.pos;
    }
    normalize();
    m_breakMerge = true;
    emit cursorsChanged();
}

void Document::selectAll()
{
    setCursors({Cursor{m_buf.endPos(), {0, 0}, -1}});
}

QPair<int, int> Document::wordRange(int line, int col) const
{
    const QString &s = m_buf.line(line);
    int a = qBound(0, col, int(s.size())), b = a;
    const bool onWord = (a < s.size() && isWordChar(s.at(a))) || (a > 0 && isWordChar(s.at(a - 1)));
    if (onWord) {
        while (a > 0 && isWordChar(s.at(a - 1))) --a;
        while (b < s.size() && isWordChar(s.at(b))) ++b;
    } else if (a < s.size()) {
        const bool sp = s.at(a).isSpace();
        while (a > 0 && s.at(a - 1).isSpace() == sp && !isWordChar(s.at(a - 1))) --a;
        while (b < s.size() && s.at(b).isSpace() == sp && !isWordChar(s.at(b))) ++b;
    }
    return {a, b};
}

void Document::selectWordAt(TextPos p, bool add)
{
    p = m_buf.clamp(p);
    const auto r = wordRange(p.line, p.col);
    Cursor c{{p.line, r.second}, {p.line, r.first}, -1};
    if (add) { QVector<Cursor> cs = m_cursors; cs.append(c); setCursors(cs); }
    else setCursors({c});
}

void Document::selectLines(int fromLine, int toLine)
{
    const int a = qMin(fromLine, toLine), b = qMax(fromLine, toLine);
    TextPos end = b + 1 < m_buf.lineCount() ? TextPos{b + 1, 0} : TextPos{b, int(m_buf.line(b).size())};
    if (toLine < fromLine) setCursors({Cursor{{a, 0}, end, -1}});
    else setCursors({Cursor{end, {a, 0}, -1}});
}

QString Document::selectedText() const
{
    QStringList parts;
    for (const Cursor &c : m_cursors)
        if (c.hasSelection()) parts << m_buf.text(c.start(), c.end());
    return parts.join(QLatin1Char('\n'));
}

static int posToOffset(const TextBuffer &b, TextPos p)
{
    int o = 0;
    for (int l = 0; l < p.line; ++l) o += b.line(l).size() + 1;
    return o + p.col;
}

static TextPos offsetToPos(const TextBuffer &b, int o)
{
    for (int l = 0; l < b.lineCount(); ++l) {
        if (o <= b.line(l).size()) return {l, o};
        o -= b.line(l).size() + 1;
    }
    return b.endPos();
}

void Document::addCursorAtNextOccurrence()
{
    const Cursor prim = primary();
    if (!prim.hasSelection()) {
        const auto r = wordRange(prim.pos.line, prim.pos.col);
        if (r.first == r.second) return;
        QVector<Cursor> cs = m_cursors;
        cs[m_primary] = Cursor{{prim.pos.line, r.second}, {prim.pos.line, r.first}, -1};
        setCursors(cs, m_primary);
        return;
    }
    const QString needle = m_buf.text(prim.start(), prim.end());
    const QString hay = m_buf.lines().join(QLatin1Char('\n'));
    int from = posToOffset(m_buf, prim.end());
    for (int pass = 0; pass < 2; ++pass) {
        int idx = hay.indexOf(needle, from);
        while (idx >= 0) {
            const TextPos s = offsetToPos(m_buf, idx), e = offsetToPos(m_buf, idx + needle.size());
            bool exists = false;
            for (const Cursor &c : m_cursors) if (c.start() == s && c.end() == e) exists = true;
            if (!exists) {
                QVector<Cursor> cs = m_cursors;
                cs.append(Cursor{e, s, -1});
                setCursors(cs, int(cs.size()) - 1);
                return;
            }
            if (pass == 1 && idx >= posToOffset(m_buf, prim.start())) return;
            idx = hay.indexOf(needle, idx + 1);
        }
        from = 0;
    }
}

void Document::addCursorAbove()
{
    const Cursor top = m_cursors.first();
    if (top.pos.line == 0) return;
    int pref = top.preferredCol >= 0 ? top.preferredCol : visualCol(top.pos.line, top.pos.col);
    TextPos p{top.pos.line - 1, colForVisual(top.pos.line - 1, pref)};
    QVector<Cursor> cs = m_cursors;
    cs.append(Cursor{p, p, pref});
    setCursors(cs, int(cs.size()) - 1);
}

void Document::addCursorBelow()
{
    const Cursor bottom = m_cursors.last();
    if (bottom.pos.line + 1 >= m_buf.lineCount()) return;
    int pref = bottom.preferredCol >= 0 ? bottom.preferredCol : visualCol(bottom.pos.line, bottom.pos.col);
    TextPos p{bottom.pos.line + 1, colForVisual(bottom.pos.line + 1, pref)};
    QVector<Cursor> cs = m_cursors;
    cs.append(Cursor{p, p, pref});
    setCursors(cs, int(cs.size()) - 1);
}

// ---------- editing ----------

TextPos Document::posAfter(TextPos a, const QString &text)
{
    const int nl = text.count(QLatin1Char('\n'));
    if (!nl) return {a.line, a.col + int(text.size())};
    return {a.line + nl, int(text.size() - text.lastIndexOf(QLatin1Char('\n')) - 1)};
}

TextPos Document::shifted(TextPos p, TextPos b, TextPos e)
{
    if (p < b) return p;
    if (p.line == b.line) return {e.line, e.col + (p.col - b.col)};
    return {p.line + (e.line - b.line), p.col};
}

TextPos Document::mapThroughEdit(TextPos p, TextPos a, TextPos b, TextPos e)
{
    if (p < a) return p;
    if (p < b) return a;
    return shifted(p, b, e);
}

void Document::setModifiedState(bool before)
{
    if (before != isModified()) emit modifiedChanged(isModified());
}

void Document::pushGroup(Group &g, Kind kind)
{
    g.after = m_cursors;
    g.primaryAfter = m_primary;
    m_undo.resize(m_undoPos);
    if (m_savedPos > m_undoPos) m_savedPos = -1;
    bool merged = false;
    if (!m_undo.isEmpty() && !m_breakMerge && m_undoPos != m_savedPos && kind != KindOther) {
        Group &last = m_undo.last();
        const bool noNewline = std::all_of(g.ops.begin(), g.ops.end(), [](const Op &o) {
            return !o.inserted.contains(QLatin1Char('\n')) && !o.removed.contains(QLatin1Char('\n'));
        });
        if (last.kind == kind && last.after == g.before && g.time - last.time < 2000 && noNewline) {
            last.ops += g.ops;
            last.after = g.after;
            last.primaryAfter = g.primaryAfter;
            last.time = g.time;
            merged = true;
        }
    }
    if (!merged) { m_undo.append(g); ++m_undoPos; }
    m_breakMerge = (kind == KindOther);
    emit contentsChanged();
}

void Document::applyEdits(const QVector<Edit> &rawEdits, Kind kind)
{
    if (m_readOnly) return;
    // Edits that reach outside their own cursor (pair delete, soft-tab backspace)
    // may overlap a neighbour's edit; clip each one to start after the previous.
    QVector<Edit> edits = rawEdits;
    for (int i = 0; i < edits.size(); ++i) {
        edits[i].a = m_buf.clamp(edits[i].a);
        edits[i].b = m_buf.clamp(edits[i].b);
        if (i > 0 && edits[i].a < edits[i - 1].b) {
            edits[i].a = edits[i - 1].b;
            if (edits[i].b < edits[i].a) edits[i].b = edits[i].a;
        }
    }
    const bool wasModified = isModified();
    Group g;
    g.before = m_cursors;
    g.primaryBefore = m_primary;
    g.kind = kind;
    g.time = QDateTime::currentMSecsSinceEpoch();

    QVector<Cursor> after = m_cursors;
    bool any = false;
    for (int i = edits.size() - 1; i >= 0; --i) {
        const Edit &ed = edits.at(i);
        const TextPos a = m_buf.clamp(ed.a), b = m_buf.clamp(ed.b);
        if (a == b && ed.text.isEmpty()) {
            after[i].pos = after[i].anchor = stepBack(a, ed.caretBack);
            after[i].preferredCol = -1;
            continue;
        }
        any = true;
        Op op{a, m_buf.remove(a, b), ed.text};
        const TextPos e = m_buf.insert(a, ed.text);
        g.ops.append(op);
        emit linesReplaced(a.line, b.line - a.line + 1, e.line - a.line + 1);
        emit textEdited(a, b, e);
        const TextPos caret = stepBack(e, ed.caretBack);
        after[i].pos = caret;
        after[i].anchor = ed.anchorBack >= 0 ? stepBack(e, ed.anchorBack) : caret;
        after[i].preferredCol = -1;
        for (int j = i + 1; j < after.size(); ++j) {
            after[j].pos = shifted(after[j].pos, b, e);
            after[j].anchor = shifted(after[j].anchor, b, e);
        }
    }
    m_cursors = after;
    normalize();
    if (any) pushGroup(g, kind);
    emit cursorsChanged();
    setModifiedState(wasModified);
}

void Document::applyRaw(const QVector<Edit> &edits, Kind kind, const QVector<Cursor> *explicitAfter)
{
    if (edits.isEmpty() || m_readOnly) return;
    const bool wasModified = isModified();
    Group g;
    g.before = m_cursors;
    g.primaryBefore = m_primary;
    g.kind = kind;
    g.time = QDateTime::currentMSecsSinceEpoch();
    QVector<Cursor> after = m_cursors;
    for (int i = edits.size() - 1; i >= 0; --i) {
        const TextPos a = m_buf.clamp(edits[i].a), b = m_buf.clamp(edits[i].b);
        Op op{a, m_buf.remove(a, b), edits[i].text};
        const TextPos e = m_buf.insert(a, edits[i].text);
        g.ops.append(op);
        emit linesReplaced(a.line, b.line - a.line + 1, e.line - a.line + 1);
        emit textEdited(a, b, e);
        for (Cursor &c : after) {
            const TextPos selStart = c.start();
            const auto map = [&](TextPos p) {
                if (p < a) return p;
                if (a == b && p == a && p.col == 0 && c.hasSelection() && p == selStart) return p;
                if (p < b) return a;
                return shifted(p, b, e);
            };
            c.pos = map(c.pos);
            c.anchor = map(c.anchor);
            c.preferredCol = -1;
        }
    }
    m_cursors = explicitAfter ? *explicitAfter : after;
    normalize();
    pushGroup(g, kind);
    emit cursorsChanged();
    setModifiedState(wasModified);
}

void Document::editEach(const std::function<Edit(const Cursor &)> &f, Kind kind)
{
    QVector<Edit> edits;
    edits.reserve(m_cursors.size());
    for (const Cursor &c : m_cursors) edits.append(f(c));
    applyEdits(edits, kind);
}

static QChar closerFor(QChar c)
{
    switch (c.unicode()) {
    case '(': return QLatin1Char(')');
    case '[': return QLatin1Char(']');
    case '{': return QLatin1Char('}');
    case '"': case '\'': case '`': return c;
    default: return QChar();
    }
}

static bool isCloser(QChar c)
{
    return c == QLatin1Char(')') || c == QLatin1Char(']') || c == QLatin1Char('}');
}

void Document::type(const QString &text)
{
    if (!m_autoClose || text.size() != 1) {
        editEach([&](const Cursor &c) { return Edit{c.start(), c.end(), text}; },
                 text.contains(QLatin1Char('\n')) ? KindOther : KindTyping);
        return;
    }
    const QChar ch = text.at(0);
    const QChar closer = closerFor(ch);
    const bool quote = closer == ch;
    editEach([&](const Cursor &c) {
        const QString &l = m_buf.line(c.pos.line);
        const QChar next = c.pos.col < l.size() ? l.at(c.pos.col) : QChar();
        const QChar prev = c.pos.col > 0 ? l.at(c.pos.col - 1) : QChar();
        if (c.hasSelection() && !closer.isNull()) {
            const QString inner = m_buf.text(c.start(), c.end());
            return Edit{c.start(), c.end(), ch + inner + closer, 1, int(inner.size()) + 1};
        }
        if (!c.hasSelection() && (isCloser(ch) || quote) && next == ch)
            return Edit{c.pos, nextCharPos(c.pos), QString(ch)};  // overtype
        if (!c.hasSelection() && !closer.isNull()) {
            const bool nextOk = next.isNull() || next.isSpace() || isCloser(next)
                || next == QLatin1Char(',') || next == QLatin1Char(';');
            const bool prevOk = !quote || prev.isNull() || !(isWordChar(prev) || prev == ch);
            if (nextOk && prevOk) return Edit{c.pos, c.pos, QString(ch) + closer, 1};
        }
        return Edit{c.start(), c.end(), text};
    }, KindTyping);
}

void Document::newline()
{
    editEach([&](const Cursor &c) {
        const QString &l = m_buf.line(c.start().line);
        int ws = 0;
        while (ws < l.size() && ws < c.start().col && (l.at(ws) == QLatin1Char(' ') || l.at(ws) == QLatin1Char('\t'))) ++ws;
        const QString indentStr = l.left(ws);
        const QString before = l.left(c.start().col).trimmed();
        const QString &endLine = m_buf.line(c.end().line);
        const QChar next = c.end().col < endLine.size() ? endLine.at(c.end().col) : QChar();
        const QChar last = before.isEmpty() ? QChar() : before.back();
        const bool opener = last == QLatin1Char('{') || last == QLatin1Char('[') || last == QLatin1Char('(')
            || last == QLatin1Char(':');
        if (opener && !next.isNull() && next == closerFor(last)) {
            const QString tail = QStringLiteral("\n") + indentStr;
            return Edit{c.start(), c.end(), QStringLiteral("\n") + indentStr + indentUnit() + tail, int(tail.size())};
        }
        return Edit{c.start(), c.end(), QStringLiteral("\n") + indentStr + (opener ? indentUnit() : QString())};
    }, KindOther);
}

void Document::backspace()
{
    editEach([&](const Cursor &c) {
        if (c.hasSelection()) return Edit{c.start(), c.end(), QString()};
        const QString &l = m_buf.line(c.pos.line);
        const int col = c.pos.col;
        if (m_autoClose && col > 0 && col < l.size()) {
            const QChar cl = closerFor(l.at(col - 1));
            if (!cl.isNull() && l.at(col) == cl) return Edit{{c.pos.line, col - 1}, {c.pos.line, col + 1}, QString()};
        }
        if (col > 0) {
            bool allSpaces = true;
            for (int i = 0; i < col; ++i) if (l.at(i) != QLatin1Char(' ')) { allSpaces = false; break; }
            if (allSpaces) {
                const int target = ((col - 1) / m_tabWidth) * m_tabWidth;
                return Edit{{c.pos.line, target}, c.pos, QString()};
            }
        }
        return Edit{prevCharPos(c.pos), c.pos, QString()};
    }, KindDelete);
}

void Document::del()
{
    editEach([&](const Cursor &c) {
        if (c.hasSelection()) return Edit{c.start(), c.end(), QString()};
        return Edit{c.pos, nextCharPos(c.pos), QString()};
    }, KindDelete);
}

void Document::replaceRanges(const QVector<TextRange> &ranges, const QStringList &texts)
{
    QVector<Edit> edits;
    edits.reserve(ranges.size());
    for (int i = 0; i < ranges.size() && i < texts.size(); ++i)
        edits.append(Edit{ranges.at(i).a, ranges.at(i).b, texts.at(i)});
    m_breakMerge = true;
    applyRaw(edits, KindOther);
}

void Document::deleteSelections()
{
    editEach([&](const Cursor &c) { return Edit{c.start(), c.end(), QString()}; }, KindOther);
}

void Document::paste(const QString &raw)
{
    QString text = raw;
    text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    const QStringList parts = text.split(QLatin1Char('\n'));
    const bool distribute = m_cursors.size() > 1 && parts.size() == m_cursors.size();
    QVector<Edit> edits;
    for (int i = 0; i < m_cursors.size(); ++i)
        edits.append(Edit{m_cursors[i].start(), m_cursors[i].end(), distribute ? parts.at(i) : text});
    m_breakMerge = true;
    applyEdits(edits, KindOther);
}

QVector<QPair<int, int>> Document::lineBlocks() const
{
    QVector<QPair<int, int>> blocks;
    for (const Cursor &c : m_cursors) {
        int a = c.start().line, b = c.end().line;
        if (b > a && c.end().col == 0) --b;
        if (!blocks.isEmpty() && a <= blocks.last().second + 1) blocks.last().second = qMax(blocks.last().second, b);
        else blocks.append({a, b});
    }
    return blocks;
}

void Document::setIndent(bool spaces, int width)
{
    width = qBound(1, width, 16);
    if (spaces == m_insertSpaces && width == m_tabWidth) return;
    m_insertSpaces = spaces;
    m_tabWidth = width;
    emit indentChanged();
}

void Document::indent()
{
    const bool multiLine = std::any_of(m_cursors.begin(), m_cursors.end(), [](const Cursor &c) {
        return c.start().line != c.end().line;
    });
    if (!multiLine) {
        editEach([&](const Cursor &c) {
            if (!m_insertSpaces) return Edit{c.start(), c.end(), QStringLiteral("\t")};
            const int v = visualCol(c.start().line, c.start().col);
            return Edit{c.start(), c.end(), QString(m_tabWidth - v % m_tabWidth, QLatin1Char(' '))};
        }, KindTyping);
        return;
    }
    QVector<Edit> edits;
    for (const auto &blk : lineBlocks())
        for (int l = blk.first; l <= blk.second; ++l)
            if (!m_buf.line(l).isEmpty()) edits.append(Edit{{l, 0}, {l, 0}, indentUnit()});
    applyRaw(edits, KindOther);
}

void Document::outdent()
{
    QVector<Edit> edits;
    for (const auto &blk : lineBlocks()) {
        for (int l = blk.first; l <= blk.second; ++l) {
            const QString &s = m_buf.line(l);
            int n = 0;
            if (!s.isEmpty() && s.at(0) == QLatin1Char('\t')) n = 1;
            else while (n < m_tabWidth && n < s.size() && s.at(n) == QLatin1Char(' ')) ++n;
            if (n) edits.append(Edit{{l, 0}, {l, n}, QString()});
        }
    }
    applyRaw(edits, KindOther);
}

void Document::toggleLineComment(const QString &marker)
{
    if (marker.isEmpty()) return;
    QVector<Edit> edits;
    const auto blocks = lineBlocks();
    bool allCommented = true;
    int minIndent = INT_MAX;
    for (const auto &blk : blocks) {
        for (int l = blk.first; l <= blk.second; ++l) {
            const QString t = m_buf.line(l);
            int ws = 0;
            while (ws < t.size() && t.at(ws).isSpace()) ++ws;
            if (ws == t.size()) continue;
            minIndent = qMin(minIndent, ws);
            if (!t.mid(ws).startsWith(marker)) allCommented = false;
        }
    }
    if (minIndent == INT_MAX) return;
    for (const auto &blk : blocks) {
        for (int l = blk.first; l <= blk.second; ++l) {
            const QString t = m_buf.line(l);
            int ws = 0;
            while (ws < t.size() && t.at(ws).isSpace()) ++ws;
            if (ws == t.size()) continue;
            if (allCommented) {
                int n = marker.size();
                if (ws + n < t.size() && t.at(ws + n) == QLatin1Char(' ')) ++n;
                edits.append(Edit{{l, ws}, {l, ws + n}, QString()});
            } else {
                edits.append(Edit{{l, minIndent}, {l, minIndent}, marker + QLatin1Char(' ')});
            }
        }
    }
    applyRaw(edits, KindOther);
}

void Document::moveLines(int dir)
{
    const auto blocks = lineBlocks();
    if (dir < 0 && blocks.first().first == 0) return;
    if (dir > 0 && blocks.last().second >= m_buf.lineCount() - 1) return;
    QVector<Edit> edits;
    for (const auto &blk : blocks) {
        QStringList body;
        for (int l = blk.first; l <= blk.second; ++l) body << m_buf.line(l);
        if (dir < 0) {
            const int o = blk.first - 1;
            edits.append(Edit{{o, 0}, {blk.second, int(m_buf.line(blk.second).size())},
                              body.join(QLatin1Char('\n')) + QLatin1Char('\n') + m_buf.line(o)});
        } else {
            const int o = blk.second + 1;
            edits.append(Edit{{blk.first, 0}, {o, int(m_buf.line(o).size())},
                              m_buf.line(o) + QLatin1Char('\n') + body.join(QLatin1Char('\n'))});
        }
    }
    QVector<Cursor> after = m_cursors;
    for (Cursor &c : after) { c.pos.line += dir; c.anchor.line += dir; }
    applyRaw(edits, KindOther, &after);
}

void Document::duplicateLines(int dir)
{
    QVector<Edit> edits;
    QVector<Cursor> after = m_cursors;
    int shift = 0;
    const auto blocks = lineBlocks();
    for (const auto &blk : blocks) {
        QStringList body;
        for (int l = blk.first; l <= blk.second; ++l) body << m_buf.line(l);
        const TextPos at{blk.second, int(m_buf.line(blk.second).size())};
        edits.append(Edit{at, at, QLatin1Char('\n') + body.join(QLatin1Char('\n'))});
        const int n = blk.second - blk.first + 1;
        for (Cursor &c : after) {
            if (c.start().line >= blk.first && c.end().line <= blk.second + 1) {
                const int add = shift + (dir > 0 ? n : 0);
                c.pos.line += add; c.anchor.line += add;
            }
        }
        shift += n;
    }
    applyRaw(edits, KindOther, &after);
}

void Document::deleteLines()
{
    QVector<Edit> edits;
    QVector<Cursor> after;
    int removed = 0;
    for (const auto &blk : lineBlocks()) {
        TextPos a{blk.first, 0}, b;
        if (blk.second + 1 < m_buf.lineCount()) b = {blk.second + 1, 0};
        else if (blk.first > 0) { a = {blk.first - 1, int(m_buf.line(blk.first - 1).size())}; b = {blk.second, int(m_buf.line(blk.second).size())}; }
        else b = {blk.second, int(m_buf.line(blk.second).size())};
        edits.append(Edit{a, b, QString()});
        const int line = blk.first - removed;  // clamped by normalize()
        after.append(Cursor{{line, primary().pos.col}, {line, primary().pos.col}, -1});
        removed += blk.second - blk.first + 1;
    }
    applyRaw(edits, KindOther, &after);
}

// ---------- history ----------

void Document::undo()
{
    if (!canUndo() || m_readOnly) return;
    const bool wasModified = isModified();
    const Group &g = m_undo.at(--m_undoPos);
    for (int i = g.ops.size() - 1; i >= 0; --i) {
        const Op &op = g.ops.at(i);
        const TextPos end = posAfter(op.at, op.inserted);
        m_buf.remove(op.at, end);
        const TextPos e = m_buf.insert(op.at, op.removed);
        emit linesReplaced(op.at.line, end.line - op.at.line + 1, e.line - op.at.line + 1);
        emit textEdited(op.at, end, e);
    }
    m_cursors = g.before;
    m_primary = g.primaryBefore;
    normalize();
    m_breakMerge = true;
    emit contentsChanged();
    emit cursorsChanged();
    setModifiedState(wasModified);
}

void Document::redo()
{
    if (!canRedo() || m_readOnly) return;
    const bool wasModified = isModified();
    const Group &g = m_undo.at(m_undoPos++);
    for (const Op &op : g.ops) {
        const TextPos end = posAfter(op.at, op.removed);
        m_buf.remove(op.at, end);
        const TextPos e = m_buf.insert(op.at, op.inserted);
        emit linesReplaced(op.at.line, end.line - op.at.line + 1, e.line - op.at.line + 1);
        emit textEdited(op.at, end, e);
    }
    m_cursors = g.after;
    m_primary = g.primaryAfter;
    normalize();
    m_breakMerge = true;
    emit contentsChanged();
    emit cursorsChanged();
    setModifiedState(wasModified);
}

void Document::markUnsaved()
{
    const bool before = isModified();
    m_savedPos = -1;
    setModifiedState(before);
}

void Document::markSaved()
{
    const bool wasModified = isModified();
    m_savedPos = m_undoPos;
    m_breakMerge = true;
    setModifiedState(wasModified);
}
#include "moc_document.cpp"
