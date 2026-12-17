#include "textbuffer.h"

void TextBuffer::setText(const QString &text)
{
    const int crlf = text.indexOf(QLatin1String("\r\n"));
    const int lf = text.indexOf(QLatin1Char('\n'));
    m_eol = (crlf >= 0 && crlf + 1 == lf) ? QStringLiteral("\r\n") : QStringLiteral("\n");
    QString t = text;
    t.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    t.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    m_lines = t.split(QLatin1Char('\n'));
}

QString TextBuffer::toPlainText() const
{
    return m_lines.join(m_eol);
}

TextPos TextBuffer::clamp(TextPos p) const
{
    p.line = qBound(0, p.line, lineCount() - 1);
    p.col = qBound(0, p.col, int(m_lines.at(p.line).size()));
    return p;
}

TextPos TextBuffer::insert(TextPos at, const QString &text)
{
    at = clamp(at);
    QString &first = m_lines[at.line];
    if (!text.contains(QLatin1Char('\n'))) {
        first.insert(at.col, text);
        return {at.line, at.col + int(text.size())};
    }
    const QStringList parts = text.split(QLatin1Char('\n'));
    const QString tail = first.mid(at.col);
    first.truncate(at.col);
    first += parts.first();
    QStringList middle = parts.mid(1);
    const int lastCol = middle.last().size();
    middle.last() += tail;
    for (int i = 0; i < middle.size(); ++i)
        m_lines.insert(at.line + 1 + i, middle.at(i));
    return {at.line + int(middle.size()), lastCol};
}

QString TextBuffer::text(TextPos a, TextPos b) const
{
    a = clamp(a); b = clamp(b);
    if (b < a) std::swap(a, b);
    if (a.line == b.line)
        return m_lines.at(a.line).mid(a.col, b.col - a.col);
    QString out = m_lines.at(a.line).mid(a.col);
    for (int l = a.line + 1; l < b.line; ++l) {
        out += QLatin1Char('\n');
        out += m_lines.at(l);
    }
    out += QLatin1Char('\n');
    out += m_lines.at(b.line).left(b.col);
    return out;
}

QString TextBuffer::remove(TextPos a, TextPos b)
{
    a = clamp(a); b = clamp(b);
    if (b < a) std::swap(a, b);
    const QString removed = text(a, b);
    if (a.line == b.line) {
        m_lines[a.line].remove(a.col, b.col - a.col);
    } else {
        m_lines[a.line] = m_lines.at(a.line).left(a.col) + m_lines.at(b.line).mid(b.col);
        m_lines.remove(a.line + 1, b.line - a.line);
    }
    return removed;
}
