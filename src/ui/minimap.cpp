#include "minimap.h"
#include "codeview.h"
#include "diagnostics.h"
#include "diffinfo.h"
#include "gitgutter.h"
#include "highlighter.h"
#include "linediff.h"
#include "textsearch.h"
#include "tokyotheme.h"
#include <QCoreApplication>
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QtMath>

MiniMap::MiniMap(QQuickItem *parent) : PaintedItem(parent)
{
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    connect(TokyoTheme::notifier(), &TokyoTheme::Notifier::changed, this, [this] { redraw(); });
    connect(this, &MiniMap::colorsChanged, this, [this] { update(); });
}

QObject *MiniMap::viewObject() const { return m_view; }

void MiniMap::setViewObject(QObject *o)
{
    auto *v = qobject_cast<CodeView *>(o);
    if (v == m_view) return;
    if (m_view) m_view->disconnect(this);
    m_view = v;
    if (v) {
        connect(v, &CodeView::contentYChanged, this, [this] { update(); });
        connect(v, &CodeView::contentSizeChanged, this, [this] { update(); });
        for (auto s : {&CodeView::documentChanged, &CodeView::highlighterChanged, &CodeView::gitGutterChanged,
                       &CodeView::diagnosticsChanged, &CodeView::findControllerChanged, &CodeView::diffInfoChanged})
            connect(v, s, this, &MiniMap::rewatch);
    }
    rewatch();
    emit viewChanged();
}

void MiniMap::rewatch()
{
    for (const auto &c : std::as_const(m_watch)) disconnect(c);
    m_watch.clear();
    if (m_view) {
        auto repaint = [this] { redraw(); };
        if (auto *d = qobject_cast<Document *>(m_view->documentObject())) m_watch << connect(d, &Document::contentsChanged, this, repaint);
        if (auto *h = qobject_cast<Highlighter *>(m_view->highlighterObject())) m_watch << connect(h, &Highlighter::definitionChanged, this, repaint) << connect(h, &Highlighter::progressed, this, repaint);
        if (auto *g = qobject_cast<GitGutter *>(m_view->gitGutter())) m_watch << connect(g, &GitGutter::marksChanged, this, repaint);
        if (auto *d = qobject_cast<Diagnostics *>(m_view->diagnostics())) m_watch << connect(d, &Diagnostics::changed, this, repaint);
        if (auto *f = qobject_cast<FindController *>(m_view->findController())) m_watch << connect(f, &FindController::matchesChanged, this, repaint);
    }
    redraw();
}

qreal MiniMap::offset() const
{
    if (!m_view) return 0;
    auto *doc = qobject_cast<Document *>(m_view->documentObject());
    const qreal extra = (doc ? doc->lineCount() : 1) * kLine - height();
    const qreal range = m_view->contentHeight() - m_view->height();
    return extra <= 0 || range <= 0 ? 0 : extra * qBound<qreal>(0, m_view->contentY() / range, 1);
}

QRectF MiniMap::slider() const
{
    if (!m_view || m_view->lineHeight() <= 0) return {};
    return QRectF(0, m_view->contentY() / m_view->lineHeight() * kLine - offset(), width(), qMax<qreal>(12, m_view->height() / m_view->lineHeight() * kLine));
}

void MiniMap::itemChange(ItemChange change, const ItemChangeData &data)
{
    PaintedItem::itemChange(change, data);
    if (change == ItemVisibleHasChanged && !isVisible()) { m_strip = {}; m_stale = true; }
}

void MiniMap::paint(QPainter *p)
{
    auto *doc = m_view ? qobject_cast<Document *>(m_view->documentObject()) : nullptr;
    if (!doc) return;
    const qreal off = offset(), dpr = window() ? window()->effectiveDevicePixelRatio() : 1;
    const int first = qMax(0, int(off / kLine)), last = qMin(doc->lineCount() - 1, int((off + height()) / kLine));

    p->setRenderHint(QPainter::Antialiasing, true);
    const QRectF s = slider();
    QColor sc = m_sliderColor;
    sc.setAlpha(m_dragging ? 150 : m_hover ? 115 : 70);
    QPainterPath sp;
    sp.addRoundedRect(s.adjusted(2, 0, -2, 0), 7, 7);
    p->fillPath(sp, sc);
    p->setRenderHint(QPainter::Antialiasing, false);

    if (m_stale || first < m_stripFirst || last > m_stripLast || m_strip.width() != qCeil(width() * dpr) || !qFuzzyCompare(m_strip.devicePixelRatio(), dpr)) {
        const int more = int(height() / kLine / 2);   // beyond what shows, so that not every step needs a new one
        m_stripFirst = qMax(0, first - more);
        m_stripLast = qMin(doc->lineCount() - 1, last + more);
        if (auto *hl = qobject_cast<Highlighter *>(m_view->highlighterObject()); hl && !hl->ready(m_stripLast)) {
            hl->advance(last, 6);
            hl->want(m_stripLast);   // progressed() has it drawn again
        }
        const QSize size(qCeil(width() * dpr), qCeil((m_stripLast - m_stripFirst + 1) * kLine * dpr));
        if (m_strip.size() != size) m_strip = QImage(size, QImage::Format_ARGB32_Premultiplied);
        m_strip.setDevicePixelRatio(dpr);
        m_strip.fill(Qt::transparent);
        QPainter sp(&m_strip);
        drawLines(&sp, m_stripFirst, m_stripLast, m_stripFirst * kLine);
        m_stale = false;
    }
    p->drawImage(QPointF(0, qRound((m_stripFirst * kLine - off) * dpr) / dpr), m_strip);
}

void MiniMap::drawLines(QPainter *p, int first, int last, qreal off)
{
    auto *doc = qobject_cast<Document *>(m_view->documentObject());
    auto *hl = qobject_cast<Highlighter *>(m_view->highlighterObject());
    auto *git = qobject_cast<GitGutter *>(m_view->gitGutter());
    auto *diags = qobject_cast<Diagnostics *>(m_view->diagnostics());
    auto *diff = qobject_cast<DiffInfo *>(m_view->diffInfo());
    auto *find = qobject_cast<FindController *>(m_view->findController());
    const qreal left = 7;
    const int chars = int((width() - left - 5) / kChar);

    auto dash = [&](int line, int from, int to, QColor c) {   // one run of non-space characters after another
        const QString &t = doc->line(line);
        to = qMin(qMin(to, int(t.size())), chars);
        c.setAlpha(165);
        for (int i = from; i < to;) {
            while (i < to && t.at(i).isSpace()) ++i;
            const int start = i;
            while (i < to && !t.at(i).isSpace()) ++i;
            if (i > start) p->fillRect(QRectF(left + start * kChar, line * kLine - off, (i - start) * kChar, kLine - 1), c);
        }
    };
    const QColor plain = TokyoTheme::ui(TokyoTheme::Muted);
    for (int line = first; line <= last; ++line) {
        if (diff) {
            const int k = diff->kindAt(line);
            if (k == DiffLineKind::Added || k == DiffLineKind::Removed) {
                QColor c = TokyoTheme::ui(k == DiffLineKind::Added ? TokyoTheme::Green : TokyoTheme::Red);
                c.setAlpha(60);
                p->fillRect(QRectF(0, line * kLine - off, width(), kLine), c);
            }
        }
        int at = 0;
        if (hl && hl->ready(line)) {
            for (const auto &r : hl->spans(line)) {
                if (r.start >= chars) break;
                if (r.start > at) dash(line, at, r.start, plain);
                dash(line, r.start, r.start + r.length, TokyoTheme::color(TokyoTheme::Role(r.role)));
                at = r.start + r.length;
            }
        }
        dash(line, at, chars, plain);
        if (git) {
            if (const int m = git->markAt(line))
                p->fillRect(QRectF(1, line * kLine - off, 3, kLine), TokyoTheme::ui(m & GutterMark::Added ? TokyoTheme::Green : m & GutterMark::Modified ? TokyoTheme::Blue : TokyoTheme::Red));
        }
        if (diags) {
            const int sev = diags->severityOnLine(line);
            if (sev == Diagnostic::Error || sev == Diagnostic::Warning)
                p->fillRect(QRectF(width() - 5, line * kLine - off - 1, 4, kLine + 1), TokyoTheme::ui(sev == Diagnostic::Error ? TokyoTheme::Red : TokyoTheme::Yellow));
        }
    }
    if (find && find->isActive() && find->documentObject() == doc) {
        const auto r = find->matchesInLines(first, last);
        for (int i = r.first; i < r.second; ++i) {
            const TextRange &m = find->matches().at(i);
            const qreal x = left + qMin(m.a.col, chars) * kChar;
            p->fillRect(QRectF(x, m.a.line * kLine - off - 0.5, qMax<qreal>(4, (m.b.col - m.a.col) * kChar), kLine + 1), TokyoTheme::ui(TokyoTheme::Orange));
        }
    }
}

// The slider moves with the pointer; the map underneath scrolls less, so the ratio differs.
void MiniMap::mousePressEvent(QMouseEvent *e)
{
    if (!m_view) return;
    const QRectF s = slider();
    if (!s.contains(QPointF(s.center().x(), e->position().y()))) {   // jump there first
        const qreal line = (e->position().y() + offset()) / kLine;
        m_view->setContentY(line * m_view->lineHeight() - m_view->height() / 2);
    }
    m_grab = e->position().y() - slider().y();
    m_dragging = true;
    setKeepMouseGrab(true);
    update();
}

void MiniMap::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_view || !m_dragging) return;
    auto *doc = qobject_cast<Document *>(m_view->documentObject());
    const qreal range = m_view->contentHeight() - m_view->height();
    if (!doc || range <= 0) return;
    const qreal extra = qMax<qreal>(0, doc->lineCount() * kLine - height());
    // slider y = contentY * (kLine / lineHeight - extra / range)
    const qreal perPixel = kLine / m_view->lineHeight() - extra / range;
    if (perPixel > 0) m_view->setContentY((e->position().y() - m_grab) / perPixel);
}

void MiniMap::mouseReleaseEvent(QMouseEvent *)
{
    m_dragging = false;
    setKeepMouseGrab(false);
    update();
}

void MiniMap::hoverEnterEvent(QHoverEvent *) { m_hover = true; update(); }
void MiniMap::hoverLeaveEvent(QHoverEvent *) { m_hover = false; update(); }
void MiniMap::wheelEvent(QWheelEvent *e) { if (m_view) QCoreApplication::sendEvent(m_view, e); }

#include "moc_minimap.cpp"
