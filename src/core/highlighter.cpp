#include "highlighter.h"
#include "document.h"
#include "tokyotheme.h"
#include <KSyntaxHighlighting/Format>
#include <KSyntaxHighlighting/Repository>
#include <KSyntaxHighlighting/Theme>

using namespace KSyntaxHighlighting;

Highlighter::Highlighter(Document *doc, QObject *parent) : QObject(parent), m_doc(doc)
{
    m_slice.setInterval(0);
    connect(&m_slice, &QTimer::timeout, this, [this] {
        const bool done = advance(m_wanted, 8);
        if (done) { m_slice.stop(); m_wanted = -1; }
        if (done || m_reported.elapsed() > 120) { m_reported.restart(); emit progressed(); }
    });
    setTheme(repository().defaultTheme(Repository::DarkTheme));
    connect(doc, &Document::reset, this, &Highlighter::resetAll);
    connect(doc, &Document::linesReplaced, this, &Highlighter::onLinesReplaced);
    resetAll();
}

Repository &Highlighter::repository()
{
    static Repository repo;
    return repo;
}

void Highlighter::setDefinitionForFile(const QString &path)
{
    setDefinition(repository().definitionForFileName(path));
    resetAll();
    emit definitionChanged();
}

void Highlighter::setDefinitionByName(const QString &name)
{
    setDefinition(repository().definitionForName(name));
    resetAll();
    emit definitionChanged();
}

QString Highlighter::definitionName() const
{
    return definition().isValid() ? definition().name() : QStringLiteral("Plain Text");
}

QString Highlighter::lineCommentMarker() const
{
    return definition().isValid() ? definition().singleLineCommentMarker() : QString();
}

QPair<QString, QString> Highlighter::blockCommentMarkers() const
{
    return definition().isValid() ? definition().multiLineCommentMarker() : QPair<QString, QString>();
}

void Highlighter::resetAll()
{
    const int n = m_doc->lineCount();
    m_states = QVector<State>(n);
    m_startStates = QVector<State>(n);
    m_dirty = QVector<bool>(n, true);
    m_spans = QVector<QVector<Span>>(n);
    m_valid = 0;
}

void Highlighter::onLinesReplaced(int from, int removed, int inserted)
{
    m_states.remove(from, removed);
    m_startStates.remove(from, removed);
    m_dirty.remove(from, removed);
    m_spans.remove(from, removed);
    m_states.insert(from, inserted, State());
    m_startStates.insert(from, inserted, State());
    m_dirty.insert(from, inserted, true);
    m_spans.insert(from, inserted, {});
    m_valid = qMin(m_valid, from);
}

void Highlighter::step()
{
    const int i = m_valid;
    const State prev = i == 0 ? State() : m_states.at(i - 1);
    if (!m_dirty.at(i) && m_startStates.at(i) == prev) { ++m_valid; return; }
    m_current.clear();   // keeps its room for the next line
    m_collecting = true;
    const QString &text = m_doc->line(i);
    State end = highlightLine(QStringView(text).left(kMaxHighlightChars), prev);
    m_collecting = false;
    if (end == prev) end = prev;   // most lines: one state in memory for all of them
    ++m_counter;
    m_spans[i] = QVector<Span>(m_current.cbegin(), m_current.cend());   // no larger than needed
    m_startStates[i] = prev;
    m_states[i] = end;
    m_dirty[i] = false;
    ++m_valid;
}

void Highlighter::ensure(int line)
{
    if (!definition().isValid()) return;
    line = qMin(line, int(m_states.size()) - 1);
    while (m_valid <= line) step();
}

bool Highlighter::advance(int line, int ms)
{
    if (ready(line)) return true;
    line = qMin(line, int(m_states.size()) - 1);
    QElapsedTimer t;
    t.start();
    while (m_valid <= line && t.elapsed() < ms) step();
    return m_valid > line;
}

void Highlighter::want(int line)
{
    if (ready(line)) return;
    m_wanted = qMax(m_wanted, line);
    if (m_slice.isActive()) return;
    m_reported.start();
    m_slice.start();
}

const QVector<Highlighter::Span> &Highlighter::spans(int line)
{
    static const QVector<Span> empty;
    if (line < 0 || line >= m_spans.size()) return empty;
    ensure(line);
    return m_spans.at(line);
}

QVector<QTextLayout::FormatRange> Highlighter::formats(int line)
{
    const QVector<Span> &from = spans(line);
    QVector<QTextLayout::FormatRange> out;
    out.reserve(from.size());
    for (const Span &s : from) {
        QTextLayout::FormatRange r;
        r.start = s.start;
        r.length = s.length;
        r.format = TokyoTheme::format(TokyoTheme::Role(s.role));
        out.append(r);
    }
    return out;
}

void Highlighter::applyFormat(int offset, int length, const Format &format)
{
    if (!m_collecting || length <= 0) return;
    const TokyoTheme::Role role = TokyoTheme::roleFor(format.textStyle());
    if (role == TokyoTheme::Normal) return;
    static_assert(kMaxHighlightChars <= 0xffff);
    if (!m_current.isEmpty()) {   // one run where the colour doesn't change
        Span &last = m_current.last();
        if (last.role == role && last.start + last.length == offset) { last.length = quint16(last.length + length); return; }
    }
    m_current.append({quint16(offset), quint16(length), quint8(role)});
}
#include "moc_highlighter.cpp"
