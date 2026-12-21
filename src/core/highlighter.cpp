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
    m_formats = QVector<QVector<QTextLayout::FormatRange>>(n);
    m_valid = 0;
}

void Highlighter::onLinesReplaced(int from, int removed, int inserted)
{
    m_states.remove(from, removed);
    m_startStates.remove(from, removed);
    m_dirty.remove(from, removed);
    m_formats.remove(from, removed);
    m_states.insert(from, inserted, State());
    m_startStates.insert(from, inserted, State());
    m_dirty.insert(from, inserted, true);
    m_formats.insert(from, inserted, {});
    m_valid = qMin(m_valid, from);
}

void Highlighter::step()
{
    const int i = m_valid;
    const State prev = i == 0 ? State() : m_states.at(i - 1);
    if (!m_dirty.at(i) && m_startStates.at(i) == prev) { ++m_valid; return; }
    QVector<QTextLayout::FormatRange> fr;
    m_current = &fr;
    const QString &text = m_doc->line(i);
    const State end = highlightLine(QStringView(text).left(kMaxHighlightChars), prev);
    m_current = nullptr;
    ++m_counter;
    m_formats[i] = fr;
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

const QVector<QTextLayout::FormatRange> &Highlighter::formats(int line)
{
    static const QVector<QTextLayout::FormatRange> empty;
    if (line < 0 || line >= m_formats.size()) return empty;
    ensure(line);
    return m_formats.at(line);
}

void Highlighter::applyFormat(int offset, int length, const Format &format)
{
    if (!m_current || length <= 0) return;
    const TokyoTheme::Role role = TokyoTheme::roleFor(format.textStyle());
    if (role == TokyoTheme::Normal) return;
    QTextLayout::FormatRange r;
    r.start = offset;
    r.length = length;
    r.format = TokyoTheme::format(role);
    m_current->append(r);
}
#include "moc_highlighter.cpp"
