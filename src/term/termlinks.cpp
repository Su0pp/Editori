#include "termlinks.h"
#include <QRegularExpression>
#include <QUrl>

namespace TermLinks {
namespace {
bool isBox(QChar c) { return c.unicode() >= 0x2500 && c.unicode() <= 0x259F; }

int trimUrl(const QString &s)
{
    int n = s.size();
    while (n > 0) {
        const QChar c = s.at(n - 1);
        if (QStringLiteral(".,;:!?'*").contains(c)) { --n; continue; }
        const QChar open = c == QLatin1Char(')') ? QLatin1Char('(') : c == QLatin1Char(']') ? QLatin1Char('[')
                         : c == QLatin1Char('}') ? QLatin1Char('{') : QChar();
        if (open.isNull()) break;
        const auto part = QStringView(s).left(n);
        if (part.count(open) >= part.count(c)) break;   // the bracket is part of the address
        --n;
    }
    return n;
}

// Splits "path:12:5", "path(12,5)" and "path:some text" and adds what it could mean.
void addFile(QVector<Link> &out, const QString &text, int start, int length, int pos)
{
    static const QRegularExpression colon(QStringLiteral("^(.+?):(\\d{1,7})(?::(\\d{1,6}))?(?!\\d)"));
    static const QRegularExpression paren(QStringLiteral("^(.+?)\\((\\d{1,7})(?:,\\s?(\\d{1,6}))?\\)"));
    const QString s = text.mid(start, length);
    auto add = [&](const QString &path, int len, int line, int col) {
        if (path.isEmpty() || path.size() > 4096 || pos >= start + len) return;
        Link l;
        l.start = start;
        l.length = len;
        l.target = path;
        if (path.startsWith(QLatin1String("file://"))) {   // Node's modules, among others
            const int slash = path.indexOf(QLatin1Char('/'), 7);
            if (slash < 0) return;
            l.target = QUrl::fromPercentEncoding(path.mid(slash).toUtf8());
        }
        l.line = line;
        l.col = col;
        for (const Link &o : out) if (o.start == l.start && o.length == l.length && o.target == l.target) return;
        out << l;
    };
    for (const auto *re : {&colon, &paren}) {
        const auto m = re->match(s);
        if (m.hasMatch()) add(m.captured(1), m.capturedLength(0), m.captured(2).toInt(), m.captured(3).toInt());
    }
    add(s, s.size(), 0, 0);
    const int c = s.indexOf(QLatin1Char(':'));
    if (c > 0) add(s.left(c), c, 0, 0);
}
}

QVector<Link> at(const QString &text, int pos)
{
    QVector<Link> out;
    if (pos < 0 || pos >= text.size()) return out;

    static const QRegularExpression url(QStringLiteral("\\bhttps?://[^\\s<>\"`\\x{2500}-\\x{259F}]+"),
                                        QRegularExpression::CaseInsensitiveOption);
    for (auto it = url.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        const int n = trimUrl(m.captured(0));
        if (pos < m.capturedStart() || pos >= m.capturedStart() + n) continue;
        Link l;
        l.kind = Link::Url;
        l.start = m.capturedStart();
        l.length = n;
        l.target = text.mid(l.start, n);
        return {l};
    }

    // Python: File "x.py", line 12
    static const QRegularExpression python(QStringLiteral("File \"([^\"]+)\", line (\\d{1,7})"));
    for (auto it = python.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        if (pos < m.capturedStart() || pos >= m.capturedEnd()) continue;
        Link l;
        l.start = m.capturedStart(1);
        l.length = m.capturedEnd() - l.start;
        l.target = m.captured(1);
        l.line = m.captured(2).toInt();
        out << l;
    }

    // A quoted name may hold spaces.
    for (const QChar q : {QLatin1Char('"'), QLatin1Char('\''), QLatin1Char('`')}) {
        const int a = pos > 0 ? text.lastIndexOf(q, pos - 1) : -1;
        const int b = text.indexOf(q, pos);
        if (a >= 0 && b > a + 1 && b - a < 1024) addFile(out, text, a + 1, b - a - 1, pos);
    }

    const auto stretch = [&](const QString &stops) {
        const auto stop = [&](int i) { const QChar c = text.at(i); return c.isSpace() || isBox(c) || stops.contains(c); };
        if (stop(pos)) return QPair<int, int>(pos, pos);
        int a = pos, b = pos + 1;
        while (a > 0 && !stop(a - 1)) --a;
        while (b < text.size() && !stop(b)) ++b;
        return QPair<int, int>(a, b);
    };
    const auto trimmed = [&](QPair<int, int> r) {
        while (r.first < r.second && QStringLiteral("([{<,;=").contains(text.at(r.first))) ++r.first;
        while (r.second > r.first && QStringLiteral(")]}>,;:.!?").contains(text.at(r.second - 1))) --r.second;
        return r;
    };
    // As wide as possible first: names like "[id].tsx" and "(shop)/page.tsx" are real.
    const auto wide = stretch(QStringLiteral("\"'`"));
    for (const auto &r : {wide, trimmed(wide), trimmed(stretch(QStringLiteral("\"'`<>|*?=,;@#$"))),
                          trimmed(stretch(QStringLiteral("\"'`<>|*?=,;@#$()[]{}")))})
        if (r.second > r.first && pos >= r.first && pos < r.second) addFile(out, text, r.first, r.second - r.first, pos);
    return out;
}
}
