#include "diagnostics.h"
#include "document.h"
#include <algorithm>

void Diagnostics::setDocument(Document *d)
{
    if (m_doc) disconnect(m_doc, nullptr, this, nullptr);
    m_doc = d;
    if (!d) return;
    connect(d, &Document::textEdited, this, [this](TextPos a, TextPos b, TextPos e) {
        if (m_items.isEmpty()) return;
        const bool sameLines = a.line == b.line && b.line == e.line;
        for (Diagnostic &x : m_items) {
            if (x.b < a) continue;
            if (sameLines && x.a.line > b.line) break;   // sorted: nothing further on moves
            x.a = Document::mapThroughEdit(x.a, a, b, e);
            x.b = Document::mapThroughEdit(x.b, a, b, e);
        }
        m_stale = true;
    });
    connect(d, &Document::reset, this, [this] { set({}); });
}

void Diagnostics::set(QVector<Diagnostic> items)
{
    if (items.isEmpty() && m_items.isEmpty()) return;
    m_items = std::move(items);
    std::stable_sort(m_items.begin(), m_items.end(), [](const Diagnostic &x, const Diagnostic &y) { return x.a < y.a; });
    m_stale = true;
    emit changed();
}

int Diagnostics::severityOnLine(int line) const
{
    if (m_stale) reindex();
    return m_lines.value(line, 0);
}

void Diagnostics::reindex() const
{
    m_stale = false;
    m_lines.clear();
    for (const Diagnostic &x : m_items) {
        int &s = m_lines[x.a.line];
        if (!s || x.severity < s) s = x.severity;
    }
}

QVector<Diagnostic> Diagnostics::at(TextPos p) const
{
    QVector<Diagnostic> out;
    for (const Diagnostic &x : m_items) {
        if (p < x.a) break;
        // An empty range is drawn one character wide, so it can be hovered too.
        const TextPos end = x.a == x.b ? TextPos{x.b.line, x.b.col + 1} : x.b;
        if (p <= end) out << x;
    }
    std::stable_sort(out.begin(), out.end(), [](const Diagnostic &x, const Diagnostic &y) { return x.severity < y.severity; });
    return out;
}

#include "moc_diagnostics.cpp"
