#include "conflicts.h"
#include "document.h"
#include "textsearch.h"

Conflicts::Conflicts(Document *doc, QObject *parent) : QObject(parent), m_doc(doc)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(150);
    connect(&m_timer, &QTimer::timeout, this, &Conflicts::refresh);
    // With conflicts showing, the colours have to follow every edit at once.
    connect(doc, &Document::contentsChanged, this, [this] { if (m_regions.isEmpty()) m_timer.start(); else refresh(); });
}

static bool isMarker(const QString &line, QChar c)
{
    if (line.size() < 7 || line.at(0) != c) return false;
    for (int i = 1; i < 7; ++i) if (line.at(i) != c) return false;
    return line.size() == 7 || line.at(7) == QLatin1Char(' ') || line.at(7) == QLatin1Char('\r');
}

QVector<Conflicts::Region> Conflicts::find(const QStringList &lines)
{
    QVector<Region> out;
    Region r{-1, -1, -1, -1, false, {}, {}};
    for (int i = 0; i < lines.size(); ++i) {
        const QString &l = lines.at(i);
        if (l.isEmpty()) continue;
        const QChar c = l.at(0);
        if (c == QLatin1Char('<') && isMarker(l, c)) r = Region{i, -1, -1, -1, false, l.mid(8).trimmed(), {}};
        else if (r.start < 0) continue;
        else if (c == QLatin1Char('|') && r.mid < 0 && r.base < 0 && isMarker(l, c)) r.base = i;
        else if (c == QLatin1Char('=') && l.trimmed().size() == 7 && isMarker(l, c)) { if (r.mid < 0) r.mid = i; else r.unclear = true; }
        else if (c == QLatin1Char('>') && r.mid >= 0 && isMarker(l, c)) {
            r.end = i;
            r.theirs = l.mid(8).trimmed();
            out << r;
            r = Region{-1, -1, -1, -1, false, {}, {}};
        }
    }
    return out;
}

bool Conflicts::hasLeftovers(const QStringList &lines)
{
    for (const QString &l : lines) {
        if (l.size() < 7) continue;
        const QChar c = l.at(0);
        if (c != QLatin1Char('<') && c != QLatin1Char('>') && c != QLatin1Char('|')) continue;
        int n = 1;
        while (n < l.size() && l.at(n) == c) ++n;
        if (n >= 7) return true;   // the marker length can be configured
    }
    return false;
}

void Conflicts::refresh()
{
    m_timer.stop();
    const QVector<Region> found = m_doc && !m_doc->isReadOnly() ? find(m_doc->buffer().lines()) : QVector<Region>();
    if (found.isEmpty() && m_regions.isEmpty()) return;
    m_regions = found;
    ++m_revision;
    emit changed();
}

Conflicts::Part Conflicts::partAt(int line) const
{
    for (const Region &r : m_regions) {
        if (line < r.start) return None;
        if (line > r.end) continue;
        if (line == r.start || line == r.base || line == r.mid || line == r.end) return Marker;
        if (r.unclear) return Marker;
        if (line > r.mid) return Theirs;
        return r.base >= 0 && line > r.base ? Base : Ours;
    }
    return None;
}

QVariantMap Conflicts::at(int i) const
{
    if (i < 0 || i >= m_regions.size()) return {};
    const Region &r = m_regions.at(i);
    return {{QStringLiteral("line"), r.start}, {QStringLiteral("ours"), r.ours}, {QStringLiteral("theirs"), r.theirs}, {QStringLiteral("unclear"), r.unclear}};
}

void Conflicts::resolve(int i, const QString &keep)
{
    refresh();
    if (!m_doc || i < 0 || i >= m_regions.size()) return;
    const Region r = m_regions.at(i);
    if (r.unclear) return;
    const int oursEnd = r.base >= 0 ? r.base : r.mid;
    QStringList lines;
    if (keep != QLatin1String("theirs")) lines += m_doc->buffer().lines().mid(r.start + 1, oursEnd - r.start - 1);
    if (keep != QLatin1String("ours")) lines += m_doc->buffer().lines().mid(r.mid + 1, r.end - r.mid - 1);
    const bool more = r.end + 1 < m_doc->lineCount();
    const TextPos to = more ? TextPos{r.end + 1, 0} : TextPos{r.end, int(m_doc->line(r.end).size())};
    QString text = lines.join(QLatin1Char('\n'));
    if (more && !lines.isEmpty()) text += QLatin1Char('\n');
    m_doc->replaceRanges({TextRange{{r.start, 0}, to}}, {text});
    m_doc->setCursor({r.start, 0});
}

int Conflicts::next(int line, int direction) const
{
    if (m_regions.isEmpty()) return -1;
    if (direction > 0) {
        for (const Region &r : m_regions) if (r.start > line) return r.start;
        return m_regions.first().start;
    }
    for (int i = m_regions.size() - 1; i >= 0; --i) if (m_regions.at(i).start < line) return m_regions.at(i).start;
    return m_regions.last().start;
}

#include "moc_conflicts.cpp"
