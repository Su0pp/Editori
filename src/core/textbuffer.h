#pragma once
#include <QString>
#include <QStringList>

struct TextPos {
    int line = 0;
    int col = 0;
    bool operator==(const TextPos &o) const { return line == o.line && col == o.col; }
    bool operator!=(const TextPos &o) const { return !(*this == o); }
    bool operator<(const TextPos &o) const { return line < o.line || (line == o.line && col < o.col); }
    bool operator<=(const TextPos &o) const { return !(o < *this); }
    bool operator>(const TextPos &o) const { return o < *this; }
    bool operator>=(const TextPos &o) const { return !(*this < o); }
};

// Line-array text storage. Lines never contain line terminators.
class TextBuffer {
public:
    TextBuffer() : m_lines{QString()} {}
    int lineCount() const { return m_lines.size(); }
    const QString &line(int i) const { return m_lines.at(i); }
    const QStringList &lines() const { return m_lines; }

    void setText(const QString &text);
    QString toPlainText() const;
    QString eol() const { return m_eol; }
    void setEol(const QString &eol) { m_eol = eol; }

    TextPos clamp(TextPos p) const;
    TextPos endPos() const { return {lineCount() - 1, int(m_lines.last().size())}; }
    // Inserts text (may contain '\n'), returns position after inserted text.
    TextPos insert(TextPos at, const QString &text);
    // Removes [a, b), returns removed text with '\n' separators.
    QString remove(TextPos a, TextPos b);
    QString text(TextPos a, TextPos b) const;

private:
    QStringList m_lines;
    QString m_eol = QStringLiteral("\n");
};
