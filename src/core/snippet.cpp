#include "snippet.h"
#include "document.h"
#include "textsearch.h"
#include <algorithm>

namespace {
struct Parser {
    const QString &s;
    const QHash<QString, QString> &vars;
    const QHash<int, QString> &defaults;   // what a plain $1 shows: the same as the ${1:…} elsewhere
    Snippet out;
    int i = 0;
    int depth = 0;

    static bool nameStart(QChar c) { return c.isLetter() || c == QLatin1Char('_'); }

    // Skips the rest of a ${…} we don't understand (a transform), minding escapes and braces.
    void skipToBrace()
    {
        for (int open = 0; i < s.size(); ++i) {
            const QChar c = s.at(i);
            if (c == QLatin1Char('\\')) { ++i; continue; }
            if (c == QLatin1Char('{')) ++open;
            if (c == QLatin1Char('}') && open-- == 0) { ++i; return; }
        }
    }

    void run(bool nested, int parent)
    {
        while (i < s.size()) {
            const QChar c = s.at(i);
            if (c == QLatin1Char('\\') && i + 1 < s.size()) {
                const QChar n = s.at(i + 1);
                if (n == QLatin1Char('$') || n == QLatin1Char('}') || n == QLatin1Char('\\')) { out.text += n; i += 2; continue; }
            }
            if (nested && c == QLatin1Char('}')) return;
            if (c != QLatin1Char('$') || i + 1 >= s.size() || !field(parent)) { out.text += c; ++i; }
        }
    }

    // At a '$'. False if it's only a dollar sign.
    bool field(int parent)
    {
        const int from = i;
        ++i;
        const bool brace = s.at(i) == QLatin1Char('{');
        if (brace) ++i;
        const int name = i;
        if (i < s.size() && s.at(i).isDigit()) while (i < s.size() && s.at(i).isDigit()) ++i;
        else if (i < s.size() && nameStart(s.at(i))) while (i < s.size() && (s.at(i).isLetterOrNumber() || s.at(i) == QLatin1Char('_'))) ++i;
        const QString id = s.mid(name, i - name);
        if (id.isEmpty() || (brace && i >= s.size()) || depth > 20) { i = from; return false; }
        const bool isStop = id.at(0).isDigit();
        const int start = out.text.size();
        int index = -1;
        if (isStop) {
            index = out.stops.size();
            out.stops.append({qMin(id.toInt(), 9999), start, start, parent});
        }
        const QString value = isStop ? defaults.value(id.toInt()) : vars.value(id);
        if (!brace) {
            out.text += value;
        } else {
            const QChar c = s.at(i);
            if (c == QLatin1Char('}')) { out.text += value; ++i; }
            else if (c == QLatin1Char(':')) {
                ++i;
                if (isStop || value.isEmpty()) { ++depth; run(true, isStop ? index : parent); --depth; ++i; }
                else { out.text += value; skipToBrace(); }
            } else if (c == QLatin1Char('|') && isStop) {   // the first choice
                ++i;
                bool first = true;
                while (i < s.size() && !(s.at(i) == QLatin1Char('|') && i + 1 < s.size() && s.at(i + 1) == QLatin1Char('}'))) {
                    if (s.at(i) == QLatin1Char('\\') && i + 1 < s.size()) ++i;
                    else if (s.at(i) == QLatin1Char(',')) first = false;
                    if (first) out.text += s.at(i);
                    ++i;
                }
                i += 2;
            } else {
                out.text += value;
                skipToBrace();
            }
        }
        if (isStop) out.stops[index].end = out.text.size();
        return true;
    }
};
}

Snippet Snippet::parse(const QString &body, const QHash<QString, QString> &variables)
{
    QString s = body;
    s.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    const QHash<int, QString> none;
    Parser first{s, variables, none, {}};
    first.run(false, -1);
    QHash<int, QString> defaults;
    for (const Stop &t : std::as_const(first.out.stops))
        if (t.end > t.start && !defaults.contains(t.number)) defaults.insert(t.number, first.out.text.mid(t.start, t.end - t.start));
    Parser p{s, variables, defaults, {}};
    p.run(false, -1);
    return p.out;
}

SnippetRun::SnippetRun(Document *doc) : QObject(doc), m_doc(doc)
{
    connect(doc, &Document::textEdited, this, &SnippetRun::edited);
    connect(doc, &Document::cursorsChanged, this, &SnippetRun::caretMoved);
    connect(doc, &Document::reset, this, &SnippetRun::end);
}

void SnippetRun::insert(TextPos a, TextPos b, const Snippet &snippet)
{
    end();
    // Its lines get the indentation of the line it goes in, and tabs become the file's indentation.
    const QString &line = m_doc->line(a.line);
    int ws = 0;
    while (ws < line.size() && ws < a.col && line.at(ws).isSpace()) ++ws;
    const QString lead = line.left(ws), unit = m_doc->indentUnit();
    QString text;
    QVector<int> at(snippet.text.size() + 1);   // where each character went
    for (int i = 0; i < snippet.text.size(); ++i) {
        const QChar c = snippet.text.at(i);
        at[i] = text.size();
        if (c == QLatin1Char('\t')) text += unit;
        else text += c;
        if (c == QLatin1Char('\n')) text += lead;
    }
    at[snippet.text.size()] = text.size();

    QVector<Place> stops;
    bool last = false;
    for (const Snippet::Stop &s : snippet.stops) {
        stops.append({Document::posAfterText(a, text.left(at.at(s.start))), Document::posAfterText(a, text.left(at.at(s.end))), s.number, s.parent});
        last = last || s.number == 0;
    }
    const TextPos after = Document::posAfterText(a, text);
    if (!last) stops.append({after, after, 0, -1});
    m_busy = true;
    m_doc->replaceRanges({{a, b}}, {text});
    m_busy = false;
    m_stops = stops;
    go(order().first());
}

QVector<int> SnippetRun::order() const
{
    QVector<int> n;
    for (const Place &p : m_stops) if (p.number > 0 && !n.contains(p.number)) n << p.number;
    std::sort(n.begin(), n.end());
    return n << 0;
}

void SnippetRun::go(int number)
{
    m_current = number;
    QVector<Cursor> cursors;
    for (const Place &p : std::as_const(m_stops)) if (p.number == number) cursors.append(Cursor{p.b, p.a, -1});
    if (cursors.isEmpty()) { end(); return; }
    m_busy = true;
    m_doc->setCursors(cursors, 0);
    m_busy = false;
    if (number == 0) end();   // done: the rest is ordinary typing
    else emit changed();
}

bool SnippetRun::inCurrent(TextPos p) const
{
    for (const Place &s : m_stops) if (s.number == m_current && s.a <= p && p <= s.b) return true;
    return false;
}

bool SnippetRun::step(int direction)
{
    if (!active()) return false;
    if (!inCurrent(m_doc->primary().pos)) { end(); return false; }
    const QVector<int> n = order();
    const int to = int(n.indexOf(m_current)) + direction;
    if (to >= 0 && to < n.size()) go(n.at(to));
    return true;
}

void SnippetRun::end()
{
    if (m_stops.isEmpty()) return;
    m_stops.clear();
    m_current = -1;
    emit changed();
}

void SnippetRun::edited(TextPos a, TextPos b, TextPos e)
{
    if (m_busy || m_stops.isEmpty()) return;
    // Undone, or wiped out along with everything around it.
    if (a < b && std::all_of(m_stops.cbegin(), m_stops.cend(), [&](const Place &p) { return a <= p.a && p.b <= b; })
        && !std::any_of(m_stops.cbegin(), m_stops.cend(), [&](const Place &p) { return p.number == m_current && p.a == a && p.b == b; })) {
        end();
        return;
    }
    // The place being written in grows with the text; its neighbours, though they may touch it, move aside.
    int in = -1;
    for (int i = 0; i < m_stops.size(); ++i)
        if (m_stops.at(i).number == m_current && m_stops.at(i).a <= a && b <= m_stops.at(i).b) in = i;
    const auto isParent = [this](int up, int of) {
        for (int i = m_stops.at(of).parent; i >= 0; i = m_stops.at(i).parent) if (i == up) return true;
        return false;
    };
    // `pushed`: text put in right at the point moves it on.
    const auto map = [&](TextPos p, bool pushed) {
        if (p < a) return p;
        if (p > b) return p.line == b.line ? TextPos{e.line, e.col + p.col - b.col} : TextPos{p.line + e.line - b.line, p.col};
        if (a == b) return pushed ? e : p;
        return p == b ? e : a;
    };
    for (int i = 0; i < m_stops.size(); ++i) {
        Place &p = m_stops[i];
        const bool grows = i == in || (in >= 0 && isParent(i, in));
        const bool before = in >= 0 && i < in;
        p.a = map(p.a, !grows && !before);
        p.b = map(p.b, !before || grows);
    }
}

void SnippetRun::caretMoved()
{
    if (m_busy || m_stops.isEmpty()) return;
    if (!inCurrent(m_doc->primary().pos)) end();
    else emit changed();
}

#include "moc_snippet.cpp"
