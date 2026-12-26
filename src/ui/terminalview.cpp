#include "terminalview.h"
#include "terminalsession.h"
#include <QClipboard>
#include <QCursor>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStyleHints>
#include <QtMath>
#include <cmath>

// Prefer Nerd Font builds (they carry the icons prompts like Starship use), then plain
// monospace fonts; symbol-only Nerd Fonts are added as fallbacks for the icons.
static QStringList monoFamilies()
{
    const QStringList preferred = {
        QStringLiteral("JetBrainsMono Nerd Font"), QStringLiteral("JetBrainsMono NF"),
        QStringLiteral("JetBrainsMono Nerd Font Mono"), QStringLiteral("FiraCode Nerd Font"),
        QStringLiteral("CaskaydiaCove Nerd Font"), QStringLiteral("Iosevka Nerd Font"),
        QStringLiteral("Hack Nerd Font"), QStringLiteral("JetBrains Mono"), QStringLiteral("Fira Code"),
        QStringLiteral("Cascadia Code"), QStringLiteral("Iosevka"), QStringLiteral("DejaVu Sans Mono"),
    };
    const QStringList fallbacks = {QStringLiteral("Symbols Nerd Font Mono"), QStringLiteral("Symbols Nerd Font"),
                                   QStringLiteral("Noto Color Emoji")};
    const QStringList available = QFontDatabase::families();
    QStringList out;
    for (const QString &f : preferred) if (available.contains(f)) { out << f; break; }
    if (out.isEmpty()) out << QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
    for (const QString &f : fallbacks) if (available.contains(f)) out << f;
    return out;
}

TerminalView::TerminalView(QQuickItem *parent) : PaintedItem(parent)
{
    setFlag(ItemAcceptsInputMethod, true);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::MiddleButton | Qt::RightButton);
    setActiveFocusOnTab(true);
    setAntialiasing(true);
    setCursor(Qt::IBeamCursor);
    setAcceptHoverEvents(true);
    setFillColor(Qt::transparent);
    m_font.setFamilies(monoFamilies());
    m_font.setPointSizeF(10.5);
    m_font.setStyleHint(QFont::Monospace);
    m_font.setFixedPitch(true);
    updateMetrics();
    m_linkTimer.setSingleShot(true);
    m_linkTimer.setInterval(150);
    connect(&m_linkTimer, &QTimer::timeout, this, [this] { updateLink(QGuiApplication::keyboardModifiers()); });
    m_blink.setInterval(560);
    connect(&m_blink, &QTimer::timeout, this, [this] { m_cursorOn = !m_cursorOn;
        if (!m_session) return;
        const qreal y = kPad + (m_session->cursor().y() + m_scroll) * m_lh;   // only its row
        PaintedItem::update(QRectF(0, y - 2, width(), m_lh + 4).toAlignedRect());
    });
}

QObject *TerminalView::sessionObject() const { return m_session; }

void TerminalView::setSessionObject(QObject *o)
{
    auto *s = qobject_cast<TerminalSession *>(o);
    if (s == m_session) return;
    if (m_session) disconnect(m_session, nullptr, this, nullptr);
    m_session = s;
    m_scroll = 0;
    m_selActive = false;
    m_link = {};
    if (m_session) {
        connect(m_session, &TerminalSession::updated, this, [this] {
            m_linkStale = true;
            if (m_link.valid) { m_link = {}; m_linkArmed = false; setCursor(Qt::IBeamCursor); emit linkChanged(); }
            if (m_hovering && !m_linkTimer.isActive()) m_linkTimer.start();
            update();
        });
        connect(m_session, &TerminalSession::scrollbackPushed, this, [this](int n) {
            // Keep the viewed lines in place while scrolled up.
            if (m_scroll > 0) m_scroll = qMin(m_scroll + n, scrollbackLines());
            emit scrollChanged();
        });
        fitSession();
    }
    emit sessionChanged();
    emit scrollChanged();
    update();
}

void TerminalView::setFontSize(qreal s)
{
    s = qBound<qreal>(6, s, 40);
    if (qFuzzyCompare(s, m_font.pointSizeF())) return;
    m_font.setPointSizeF(s);
    updateMetrics();
    fitSession();
    m_linkStale = true;
    emit fontChanged();
    update();
}

void TerminalView::updateMetrics()
{
    m_iconWidths.clear();
    const QFontMetricsF fm(m_font);
    m_cw = fm.horizontalAdvance(QLatin1Char('M'));
    m_lh = qCeil(fm.height() * 1.18);
    m_ascent = fm.ascent() + (m_lh - fm.height()) / 2;
}

void TerminalView::setAutoResize(bool on)
{
    if (on == m_autoResize) return;
    m_autoResize = on;
    emit autoResizeChanged();
    if (on) fitSession();
}

void TerminalView::fitSession()
{
    if (!m_session || !m_autoResize || width() <= 0 || height() < 2 * m_lh) return;
    const int cols = qMax(2, int((width() - 2 * kPad) / m_cw));
    const int rows = qMax(1, int((height() - 2 * kPad) / m_lh));
    m_session->resize(cols, rows);
}

void TerminalView::geometryChange(const QRectF &n, const QRectF &o)
{
    PaintedItem::geometryChange(n, o);
    fitSession();
}

int TerminalView::scrollbackLines() const { return m_session ? m_session->scrollbackLines() : 0; }

void TerminalView::setScrollOffset(int lines)
{
    lines = qBound(0, lines, scrollbackLines());
    if (lines == m_scroll) return;
    m_scroll = lines;
    m_linkStale = true;
    if (m_hovering) m_linkTimer.start();
    emit scrollChanged();
    update();
}

QRectF TerminalView::cellRect(int row, int col, int width) const
{
    const int x0 = qRound(kPad + col * m_cw), x1 = qRound(kPad + (col + width) * m_cw);
    const int y0 = qRound(kPad + row * m_lh), y1 = qRound(kPad + (row + 1) * m_lh);
    return QRectF(x0, y0, x1 - x0, y1 - y0);
}

// ---------- built-in glyphs ----------

bool TerminalView::drawBuiltinGlyph(QPainter *p, uint cp, const QRectF &r, const QColor &fg)
{
    const qreal l = r.left(), t = r.top(), w = r.width(), h = r.height(), rr = r.right(), b = r.bottom();
    const qreal cx = l + w / 2, cy = t + h / 2;
    const qreal lw = qMax<qreal>(1.0, qRound(w / 8.0));         // light line width
    const qreal hw = qMax<qreal>(2.0, qRound(w / 4.0));         // heavy line width
    auto fill = [&](const QPainterPath &path) {
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        p->fillPath(path, fg);
        p->restore();
    };
    auto stroke = [&](const QPainterPath &path, qreal width) {
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        p->setPen(QPen(fg, width, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
        p->setBrush(Qt::NoBrush);
        p->drawPath(path);
        p->restore();
    };
    auto poly = [&](std::initializer_list<QPointF> pts) {
        QPainterPath path;
        auto it = pts.begin();
        path.moveTo(*it);
        for (++it; it != pts.end(); ++it) path.lineTo(*it);
        path.closeSubpath();
        return path;
    };
    auto rect = [&](qreal x, qreal y, qreal ww, qreal hh) { p->fillRect(QRectF(x, y, ww, hh), fg); };

    // --- Powerline (U+E0B0..U+E0BF) ---
    switch (cp) {
    case 0xE0B0: fill(poly({{l, t}, {rr, cy}, {l, b}})); return true;
    case 0xE0B2: fill(poly({{rr, t}, {l, cy}, {rr, b}})); return true;
    case 0xE0B1: { QPainterPath pa; pa.moveTo(l, t); pa.lineTo(rr - lw / 2, cy); pa.lineTo(l, b); stroke(pa, lw); return true; }
    case 0xE0B3: { QPainterPath pa; pa.moveTo(rr, t); pa.lineTo(l + lw / 2, cy); pa.lineTo(rr, b); stroke(pa, lw); return true; }
    case 0xE0B4: { QPainterPath pa; pa.moveTo(l, t); pa.arcTo(QRectF(l - w, t, 2 * w, h), 90, -180); pa.closeSubpath(); fill(pa); return true; }
    case 0xE0B6: { QPainterPath pa; pa.moveTo(rr, t); pa.arcTo(QRectF(l, t, 2 * w, h), 90, 180); pa.closeSubpath(); fill(pa); return true; }
    case 0xE0B5: { QPainterPath pa; pa.arcMoveTo(QRectF(l - w + lw / 2, t, 2 * w - lw, h), 90); pa.arcTo(QRectF(l - w + lw / 2, t, 2 * w - lw, h), 90, -180); stroke(pa, lw); return true; }
    case 0xE0B7: { QPainterPath pa; pa.arcMoveTo(QRectF(l + lw / 2, t, 2 * w - lw, h), 90); pa.arcTo(QRectF(l + lw / 2, t, 2 * w - lw, h), 90, 180); stroke(pa, lw); return true; }
    case 0xE0B8: fill(poly({{l, t}, {rr, b}, {l, b}})); return true;
    case 0xE0BA: fill(poly({{rr, t}, {rr, b}, {l, b}})); return true;
    case 0xE0BC: fill(poly({{l, t}, {rr, t}, {l, b}})); return true;
    case 0xE0BE: fill(poly({{l, t}, {rr, t}, {rr, b}})); return true;
    case 0xE0B9: case 0xE0BF: { QPainterPath pa; pa.moveTo(l, t); pa.lineTo(rr, b); stroke(pa, lw); return true; }
    case 0xE0BB: case 0xE0BD: { QPainterPath pa; pa.moveTo(rr, t); pa.lineTo(l, b); stroke(pa, lw); return true; }
    default: break;
    }

    // --- Block elements (U+2580..U+259F) ---
    if (cp >= 0x2580 && cp <= 0x259F) {
        switch (cp) {
        case 0x2580: rect(l, t, w, h / 2); return true;                       // upper half
        case 0x2588: rect(l, t, w, h); return true;                           // full block
        case 0x258C: rect(l, t, w / 2, h); return true;                       // left half
        case 0x2590: rect(cx, t, w / 2, h); return true;                      // right half
        case 0x2594: rect(l, t, w, h / 8); return true;                       // upper eighth
        case 0x2595: rect(rr - w / 8, t, w / 8, h); return true;              // right eighth
        case 0x2591: case 0x2592: case 0x2593: {                              // shades
            QColor c = fg;
            c.setAlphaF(cp == 0x2591 ? 0.25 : cp == 0x2592 ? 0.5 : 0.75);
            p->fillRect(r, c);
            return true;
        }
        default: break;
        }
        if (cp >= 0x2581 && cp <= 0x2587) { const qreal f = (cp - 0x2580) / 8.0; rect(l, b - h * f, w, h * f); return true; }   // lower n/8
        if (cp >= 0x2589 && cp <= 0x258F) { const qreal f = (0x2590 - cp) / 8.0; rect(l, t, w * f, h); return true; }          // left n/8
        // quadrants
        const bool ul = cp == 0x2598 || cp == 0x2599 || cp == 0x259B || cp == 0x259C || cp == 0x259A;
        const bool ur = cp == 0x259D || cp == 0x259B || cp == 0x259C || cp == 0x259E || cp == 0x259F;
        const bool ll = cp == 0x2596 || cp == 0x2599 || cp == 0x259B || cp == 0x259E || cp == 0x259F;
        const bool lr = cp == 0x2597 || cp == 0x2599 || cp == 0x259A || cp == 0x259C || cp == 0x259F;
        if (ul || ur || ll || lr) {
            if (ul) rect(l, t, w / 2, h / 2);
            if (ur) rect(cx, t, w / 2, h / 2);
            if (ll) rect(l, cy, w / 2, h / 2);
            if (lr) rect(cx, cy, w / 2, h / 2);
            return true;
        }
        return false;
    }

    // --- Box drawing: light/heavy lines, corners, tees, crosses, rounded corners ---
    struct Arms { int up, down, left, right; };  // 0 none, 1 light, 2 heavy
    Arms a{0, 0, 0, 0};
    switch (cp) {
    case 0x2500: a = {0, 0, 1, 1}; break; case 0x2501: a = {0, 0, 2, 2}; break;
    case 0x2502: a = {1, 1, 0, 0}; break; case 0x2503: a = {2, 2, 0, 0}; break;
    case 0x250C: a = {0, 1, 0, 1}; break; case 0x250F: a = {0, 2, 0, 2}; break;
    case 0x2510: a = {0, 1, 1, 0}; break; case 0x2513: a = {0, 2, 2, 0}; break;
    case 0x2514: a = {1, 0, 0, 1}; break; case 0x2517: a = {2, 0, 0, 2}; break;
    case 0x2518: a = {1, 0, 1, 0}; break; case 0x251B: a = {2, 0, 2, 0}; break;
    case 0x251C: a = {1, 1, 0, 1}; break; case 0x2523: a = {2, 2, 0, 2}; break;
    case 0x2524: a = {1, 1, 1, 0}; break; case 0x252B: a = {2, 2, 2, 0}; break;
    case 0x252C: a = {0, 1, 1, 1}; break; case 0x2533: a = {0, 2, 2, 2}; break;
    case 0x2534: a = {1, 0, 1, 1}; break; case 0x253B: a = {2, 0, 2, 2}; break;
    case 0x253C: a = {1, 1, 1, 1}; break; case 0x254B: a = {2, 2, 2, 2}; break;
    case 0x2574: a = {0, 0, 1, 0}; break; case 0x2575: a = {1, 0, 0, 0}; break;
    case 0x2576: a = {0, 0, 0, 1}; break; case 0x2577: a = {0, 1, 0, 0}; break;
    case 0x256D: case 0x256E: case 0x256F: case 0x2570: {     // rounded corners ╭ ╮ ╯ ╰
        const qreal rad = qMin(w, h) / 2;
        const qreal x = qRound(cx - lw / 2) + lw / 2, y = qRound(cy - lw / 2) + lw / 2;
        QPainterPath pa;
        if (cp == 0x256D) { pa.moveTo(x, b); pa.lineTo(x, y + rad); pa.quadTo(x, y, x + rad, y); pa.lineTo(rr, y); }
        if (cp == 0x256E) { pa.moveTo(l, y); pa.lineTo(x - rad, y); pa.quadTo(x, y, x, y + rad); pa.lineTo(x, b); }
        if (cp == 0x256F) { pa.moveTo(x, t); pa.lineTo(x, y - rad); pa.quadTo(x, y, x - rad, y); pa.lineTo(l, y); }
        if (cp == 0x2570) { pa.moveTo(x, t); pa.lineTo(x, y - rad); pa.quadTo(x, y, x + rad, y); pa.lineTo(rr, y); }
        stroke(pa, lw);
        return true;
    }
    default: return false;
    }
    auto thick = [&](int k) { return k == 2 ? hw : lw; };
    const qreal vx = qRound(cx - thick(qMax(a.up, a.down)) / 2);
    const qreal hy = qRound(cy - thick(qMax(a.left, a.right)) / 2);
    const qreal vw = thick(qMax(a.up, a.down)), hh = thick(qMax(a.left, a.right));
    if (a.up) rect(vx, t, thick(a.up), hy + hh - t);
    if (a.down) rect(vx, hy, thick(a.down), b - hy);
    if (a.left) rect(l, hy, vx + vw - l, thick(a.left));
    if (a.right) rect(vx, hy, rr - vx, thick(a.right));
    return true;
}

// ---------- painting ----------

bool TerminalView::isSelected(int absLine, int col) const
{
    if (!hasSelection()) return false;
    Pos a = m_selA, b = m_selB;
    if (b < a) std::swap(a, b);
    const Pos p{absLine, col};
    return !(p < a) && p < b;
}

// How far an icon reaches to the right of where it is drawn.
qreal TerminalView::iconWidth(uint cp, const QFont &font)
{
    const auto it = m_iconWidths.constFind(cp);
    if (it != m_iconWidths.cend()) return it.value();
    const QFontMetricsF fm(font);
    const QString s = QString::fromUcs4(reinterpret_cast<const char32_t *>(&cp), 1);
    const qreal w = fm.tightBoundingRect(s).right();
    m_iconWidths.insert(cp, w);
    return w;
}

void TerminalView::paint(QPainter *p)
{
    if (!m_session) return;
    const int rows = m_session->rows(), cols = m_session->cols();
    const int sb = m_session->scrollbackLines();
    const QColor defBg = m_session->defaultBackground();
    p->setRenderHint(QPainter::TextAntialiasing, true);
    QFont bold = m_font; bold.setBold(true);
    QFont italic = m_font; italic.setItalic(true);
    QFont boldItalic = bold; boldItalic.setItalic(true);

    QVector<TerminalSession::Cell> line;
    for (int r = 0; r < rows; ++r) {
        const int src = sourceRow(r);
        const int abs = sb + src;
        const qreal y = kPad + r * m_lh;
        line.resize(cols);
        for (int c = 0; c < cols; ++c) line[c] = m_session->cell(src, c);
        const auto colors = [&](int c) {   // {text, background}; no background when it's the terminal's own
            const TerminalSession::Cell &cell = line.at(c);
            QColor fg = cell.fg, bg = cell.defaultBg ? QColor() : cell.bg;
            if (cell.reverse) { fg = cell.defaultBg ? defBg : cell.bg; bg = cell.fg; }
            if (isSelected(abs, c)) bg = m_selectionColor;
            return QPair<QColor, QColor>(fg, bg);
        };
        // All backgrounds first: an icon may be wider than its cell and reach over the next one.
        for (int c = 0; c < cols; ++c) {
            const int w = qMax(1, line.at(c).width);
            if (line.at(c).width == 0) continue;
            const QColor bg = colors(c).second;
            if (!bg.isValid()) continue;   // snap to whole pixels so adjacent cells leave no seams
            const int x0 = qRound(kPad + c * m_cw), x1 = qRound(kPad + (c + w) * m_cw);
            const int y0 = qRound(y), y1 = qRound(y + m_lh);
            p->fillRect(QRect(x0, y0, x1 - x0, y1 - y0), bg);
        }
        for (int c = 0; c < cols; ++c) {
            const TerminalSession::Cell &cell = line.at(c);
            if (cell.width == 0) continue;
            const int w = qMax(1, cell.width);
            const qreal x = kPad + c * m_cw;
            const QColor fg = colors(c).first;
            if (!cell.text.isEmpty() && cell.text != QLatin1String(" ")) {
                const uint cp = cell.text.size() <= 2 ? cell.text.toUcs4().value(0) : 0;
                if (!drawBuiltinGlyph(p, cp, cellRect(r, c, w), fg)) {
                    p->setFont(cell.bold && cell.italic ? boldItalic : cell.bold ? bold : cell.italic ? italic : m_font);
                    p->setPen(fg);
                    // Icons are often wider than a cell. They may use an empty one after them, and shrink otherwise.
                    const bool icon = (cp >= 0xE000 && cp <= 0xF8FF) || cp >= 0xF0000;
                    const bool room = c + w < cols && line.at(c + w).width != 0 && (line.at(c + w).text.isEmpty() || line.at(c + w).text == QLatin1String(" "));
                    const qreal space = (w + (room ? 1 : 0)) * m_cw;
                    const qreal need = icon ? iconWidth(cp, p->font()) : 0;
                    if (need > space + 0.5) {
                        const qreal k = space / need;
                        p->save();
                        p->translate(x, y + m_lh / 2);
                        p->scale(k, k);
                        p->drawText(QPointF(0, m_ascent - m_lh / 2), cell.text);
                        p->restore();
                    } else {
                        p->drawText(QPointF(x, y + m_ascent), cell.text);
                    }
                }
            }
            if (cell.underline) p->fillRect(QRectF(x, y + m_lh - 2, m_cw * w, 1.2), fg);
        }
    }

    if (m_link.valid) {   // faint until Ctrl makes it clickable
        QColor c = m_linkColor;
        if (!m_linkArmed) c.setAlphaF(0.45);
        for (int line = m_link.from.line; line <= m_link.to.line; ++line) {
            const int r = line - sb + m_scroll;
            if (r < 0 || r >= rows) continue;
            const int a = line == m_link.from.line ? m_link.from.col : 0, b = line == m_link.to.line ? m_link.to.col : cols;
            if (b > a) p->fillRect(QRectF(kPad + a * m_cw, kPad + (r + 1) * m_lh - 2, (b - a) * m_cw, 1.4), c);
        }
    }

    // Cursor (only when looking at the live screen).
    if (m_scroll == 0 && m_session->cursorVisible() && m_session->isRunning()) {
        const QPoint cur = m_session->cursor();
        const QRectF rect(kPad + cur.x() * m_cw, kPad + cur.y() * m_lh, m_cw, m_lh);
        if (hasActiveFocus()) {
            if (m_cursorOn) {
                QPainterPath path;
                path.addRoundedRect(rect.adjusted(0.5, 1, -0.5, -1), 2.5, 2.5);
                p->fillPath(path, m_cursorColor);
                const TerminalSession::Cell under = m_session->cell(cur.y(), cur.x());
                if (!under.text.isEmpty()) {
                    p->setFont(under.bold ? bold : m_font);
                    p->setPen(defBg);
                    p->drawText(QPointF(rect.x(), rect.y() + m_ascent), under.text);
                }
            }
        } else {
            p->setPen(QPen(m_cursorColor, 1.2));
            p->setBrush(Qt::NoBrush);
            p->drawRoundedRect(rect.adjusted(1, 1.5, -1, -1.5), 2.5, 2.5);
        }
    }
}

// ---------- keyboard ----------

// Keys the application keeps while the terminal has focus. This mirrors the window shortcuts in
// Main.qml that make sense from a terminal; every other key (Ctrl+W, Ctrl+R, Ctrl+_ ...) goes to the shell.
static bool isZoomKey(const QKeyEvent *e)
{
    const auto mods = e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier);
    if (!(mods & Qt::ControlModifier) || (mods & Qt::AltModifier)) return false;
    const int k = e->key();
    return k == Qt::Key_Equal || k == Qt::Key_Plus || (mods == Qt::ControlModifier && (k == Qt::Key_Minus || k == Qt::Key_0));
}

void TerminalView::keyPressEvent(QKeyEvent *e)
{
    if (!m_session) { e->ignore(); return; }
    const auto mods = e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier);
    if (e->key() == Qt::Key_Control) updateLink(e->modifiers() | Qt::ControlModifier);
    else if (e->key() == Qt::Key_Shift) updateLink(e->modifiers() | Qt::ShiftModifier);
    if (mods == (Qt::ControlModifier | Qt::ShiftModifier) && e->key() == Qt::Key_C) { copySelection(); return; }
    if (mods == (Qt::ControlModifier | Qt::ShiftModifier) && e->key() == Qt::Key_V) { paste(); return; }
    if (mods == Qt::ShiftModifier && e->key() == Qt::Key_Insert) { paste(); return; }
    if (mods == Qt::ShiftModifier && e->key() == Qt::Key_PageUp) { setScrollOffset(m_scroll + m_session->rows() - 1); return; }
    if (mods == Qt::ShiftModifier && e->key() == Qt::Key_PageDown) { setScrollOffset(m_scroll - m_session->rows() + 1); return; }
    if (isZoomKey(e)) {
        if (e->key() == Qt::Key_0) setFontSize(m_baseFontSize);
        else setFontSize(fontSize() + (e->key() == Qt::Key_Minus ? -1 : 1));
        return;
    }
    if (e->modifiers() & Qt::MetaModifier) { e->ignore(); return; }   // the desktop's
    if (e->key() == Qt::Key_Shift || e->key() == Qt::Key_Control || e->key() == Qt::Key_Alt
        || e->key() == Qt::Key_Meta || e->key() == Qt::Key_AltGr || e->key() == Qt::Key_CapsLock) return;
    setScrollOffset(0);
    if (m_selActive) { m_selActive = false; emit selectionChanged(); }
    m_cursorOn = true;
    m_blink.start();
    m_session->sendKey(e->key(), e->modifiers(), e->text());
}

void TerminalView::inputMethodEvent(QInputMethodEvent *e)
{
    if (m_session && !e->commitString().isEmpty()) m_session->sendText(e->commitString());
    e->accept();
}

QVariant TerminalView::inputMethodQuery(Qt::InputMethodQuery q) const
{
    switch (q) {
    case Qt::ImEnabled: return true;
    case Qt::ImCursorRectangle: {
        if (!m_session) return QRectF();
        const QPoint c = m_session->cursor();
        return QRectF(kPad + c.x() * m_cw, kPad + c.y() * m_lh, m_cw, m_lh);
    }
    case Qt::ImHints: return int(Qt::ImhNoPredictiveText | Qt::ImhNoAutoUppercase);
    default: return PaintedItem::inputMethodQuery(q);
    }
}

void TerminalView::focusInEvent(QFocusEvent *e) { PaintedItem::focusInEvent(e); m_cursorOn = true; m_blink.start(); update(); }
void TerminalView::focusOutEvent(QFocusEvent *e) { PaintedItem::focusOutEvent(e); m_blink.stop(); update(); }

void TerminalView::keyReleaseEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Control) updateLink(e->modifiers() & ~Qt::ControlModifier);
    else if (e->key() == Qt::Key_Shift) updateLink(e->modifiers() & ~Qt::ShiftModifier);
    PaintedItem::keyReleaseEvent(e);
}

// ---------- links ----------

// A program that uses the mouse gets its clicks; Shift takes them back, as for selecting.
bool TerminalView::linksActive(Qt::KeyboardModifiers mods) const
{
    return m_session && (!m_session->mouseReporting() || m_scroll > 0 || (mods & Qt::ShiftModifier));
}

TerminalView::Found TerminalView::linkAt(QPointF pt) const
{
    if (!m_session) return {};
    const int rows = m_session->rows(), cols = m_session->cols(), sb = m_session->scrollbackLines();
    const int r = int(std::floor((pt.y() - kPad) / m_lh)), c = int(std::floor((pt.x() - kPad) / m_cw));
    if (r < 0 || r >= rows || c < 0 || c >= cols) return {};
    const int row = sourceRow(r);
    // A line that fills the width goes on in the next one.
    const auto goesOn = [&](int src) {
        if (m_session->cutOff(src)) return false;
        const TerminalSession::Cell last = m_session->cell(src, cols - 1);
        return last.width == 0 || (!last.text.isEmpty() && last.text != QLatin1String(" "));
    };
    int from = row, to = row;
    while (from > -sb && row - from < 20 && goesOn(from - 1)) --from;
    while (to < rows - 1 && to - row < 20 && goesOn(to)) ++to;
    QString text;
    QVector<Pos> cells;   // of each character
    int at = -1;
    for (int src = from; src <= to; ++src)
        for (int x = 0; x < cols; ++x) {
            const TerminalSession::Cell cell = m_session->cell(src, x);
            if (src == row && x == c) at = cell.width == 0 ? text.size() - 1 : text.size();
            if (cell.width == 0) continue;
            const QString t = cell.text.isEmpty() ? QStringLiteral(" ") : cell.text;
            text += t;
            for (int i = 0; i < t.size(); ++i) cells.append({sb + src, x});
        }
    for (const TermLinks::Link &l : TermLinks::at(text, at)) {
        Found f;
        f.link = l;
        if (m_session->cutOff(cells.last().line - sb) && l.start + l.length >= text.size()) continue;   // only its beginning
        if (l.kind == TermLinks::Link::File) {
            f.path = m_session->resolveFile(l.target, l.line > 0 || l.target.contains(QLatin1Char('/')));
            if (f.path.isEmpty()) continue;
        }
        f.from = cells.at(l.start);
        f.to = cells.at(l.start + l.length - 1);
        f.to.col += qMax(1, m_session->cell(f.to.line - sb, f.to.col).width);
        f.valid = true;
        return f;
    }
    return {};
}

void TerminalView::updateLink(Qt::KeyboardModifiers mods)
{
    Found now;
    if (m_hovering && !m_selecting && linksActive(mods)) {
        const Pos cell{int(std::floor((m_hoverPos.y() - kPad) / m_lh)), int(std::floor((m_hoverPos.x() - kPad) / m_cw))};
        now = !m_linkStale && cell == m_linkCell ? m_link : linkAt(m_hoverPos);   // finding one looks at files
        m_linkCell = cell;
        m_linkStale = false;
    } else {
        m_linkStale = true;
    }
    const bool armed = now.valid && (mods & Qt::ControlModifier);
    if (now.valid == m_link.valid && armed == m_linkArmed && now.from == m_link.from && now.to == m_link.to && now.path == m_link.path) return;
    m_link = now;
    if (armed != m_linkArmed) setCursor(armed ? Qt::PointingHandCursor : Qt::IBeamCursor);
    m_linkArmed = armed;
    emit linkChanged();
    update();
}

QString TerminalView::linkHint() const
{
    if (!m_link.valid) return {};
    const QString keys = m_session && m_session->mouseReporting() && m_scroll == 0 ? QStringLiteral("Ctrl+Shift+click") : QStringLiteral("Ctrl+click");
    if (m_link.link.kind == TermLinks::Link::Url) return keys + QStringLiteral(" to open in the browser");
    const QString name = m_link.path.section(QLatin1Char('/'), -1);
    return m_link.link.line > 0 ? keys + QStringLiteral(" to open %1 at line %2").arg(name).arg(m_link.link.line)
                                : keys + QStringLiteral(" to open %1").arg(name);
}

QRectF TerminalView::linkRect() const
{
    if (!m_link.valid || !m_session) return {};
    // The line under the pointer, for a link that wraps.
    const int cols = m_session->cols(), sb = m_session->scrollbackLines();
    const int line = qBound(m_link.from.line, sb + sourceRow(int((m_hoverPos.y() - kPad) / m_lh)), m_link.to.line);
    const int a = line == m_link.from.line ? m_link.from.col : 0, b = line == m_link.to.line ? m_link.to.col : cols;
    return cellRect(line - sb + m_scroll, a, qMax(1, b - a));
}

void TerminalView::hoverMoveEvent(QHoverEvent *e)
{
    m_hovering = true;
    m_hoverPos = e->position();
    updateLink(e->modifiers());
}

void TerminalView::hoverLeaveEvent(QHoverEvent *)
{
    m_hovering = false;
    updateLink(Qt::NoModifier);
}

// ---------- clipboard ----------

QString TerminalView::selectedText() const
{
    if (!hasSelection() || !m_session) return {};
    Pos a = m_selA, b = m_selB;
    if (b < a) std::swap(a, b);
    const int sb = m_session->scrollbackLines();
    QStringList lines;
    for (int line = a.line; line <= b.line; ++line) {
        const int src = line - sb;
        const int from = line == a.line ? a.col : 0;
        const int to = line == b.line ? b.col : m_session->cols();
        QString s;
        for (int c = from; c < to; ++c) {
            const TerminalSession::Cell cell = m_session->cell(src, c);
            if (cell.width == 0) continue;
            s += cell.text.isEmpty() ? QStringLiteral(" ") : cell.text;
        }
        if (line != b.line) while (s.endsWith(QLatin1Char(' '))) s.chop(1);
        lines << s;
    }
    return lines.join(QLatin1Char('\n'));
}

void TerminalView::copySelection()
{
    const QString t = selectedText();
    if (!t.isEmpty()) QGuiApplication::clipboard()->setText(t);
}

void TerminalView::paste()
{
    if (!m_session) return;
    const QString t = QGuiApplication::clipboard()->text();
    if (!t.isEmpty()) { setScrollOffset(0); m_session->paste(t); }
}

// ---------- mouse ----------

TerminalView::Pos TerminalView::posAt(QPointF pt) const
{
    const int rows = m_session ? m_session->rows() : 1, cols = m_session ? m_session->cols() : 1;
    const int r = qBound(0, int((pt.y() - kPad) / m_lh), rows - 1);
    const int c = qBound(0, int((pt.x() - kPad) / m_cw + 0.5), cols);
    return Pos{(m_session ? m_session->scrollbackLines() : 0) + sourceRow(r), c};
}

void TerminalView::selectWord(Pos p)
{
    const int src = p.line - m_session->scrollbackLines();
    const auto isWord = [&](int c) {
        const QString t = m_session->cell(src, c).text;
        return !t.isEmpty() && t != QLatin1String(" ") && !QStringLiteral("\"'`()[]{}<>|;,").contains(t);
    };
    int a = qMin(p.col, m_session->cols() - 1), b = a;
    if (!isWord(a)) return;
    while (a > 0 && isWord(a - 1)) --a;
    while (b < m_session->cols() && isWord(b)) ++b;
    m_selA = {p.line, a};
    m_selB = {p.line, b};
    m_selActive = true;
}

void TerminalView::mousePressEvent(QMouseEvent *e)
{
    forceActiveFocus(Qt::MouseFocusReason);
    m_linkPressed = false;
    if (!m_session) return;
    if (e->button() == Qt::LeftButton && (e->modifiers() & Qt::ControlModifier) && linksActive(e->modifiers())) {
        const Found f = linkAt(e->position());
        if (f.valid) {   // opens on release, if the pointer is still there
            if (m_linkOpened.isValid() && m_linkOpened.elapsed() < QGuiApplication::styleHints()->mouseDoubleClickInterval()
                && QLineF(e->position(), m_clickPos).length() < 6) return;
            m_link = f;
            m_linkPressed = true;
            m_clickPos = e->position();
            m_clickCount = 0;
            m_clickTimer.invalidate();
            return;
        }
    }
    const bool report = m_session->mouseReporting() && !(e->modifiers() & Qt::ShiftModifier);
    const Pos p = posAt(e->position());
    if (report && m_scroll == 0) {
        const int btn = e->button() == Qt::LeftButton ? 1 : e->button() == Qt::MiddleButton ? 2 : 3;
        m_session->mouseMove(p.line - m_session->scrollbackLines(), p.col, e->modifiers());
        m_session->mouseButton(btn, true, e->modifiers());
        return;
    }
    if (e->button() == Qt::MiddleButton) {
        const QString t = QGuiApplication::clipboard()->text(QClipboard::Selection);
        if (!t.isEmpty()) m_session->paste(t);
        return;
    }
    if (e->button() == Qt::RightButton) {  // right-click: copy if there is a selection, else paste
        if (hasSelection()) { copySelection(); m_selActive = false; emit selectionChanged(); update(); }
        else paste();
        return;
    }
    const int dbl = QGuiApplication::styleHints()->mouseDoubleClickInterval();
    m_clickCount = (m_clickTimer.isValid() && m_clickTimer.elapsed() < dbl && QLineF(e->position(), m_clickPos).length() < 6)
        ? m_clickCount + 1 : 1;
    m_clickTimer.restart();
    m_clickPos = e->position();
    if (m_clickCount == 2) { selectWord(p); m_selecting = false; }
    else if (m_clickCount >= 3) {
        m_selA = {p.line, 0};
        m_selB = {p.line, m_session->cols()};
        m_selActive = true;
        m_selecting = false;
    } else {
        m_selA = m_selB = p;
        m_selActive = true;
        m_selecting = true;
    }
    emit selectionChanged();
    update();
}

// Qt sends this after the press of a second click, which has been counted already.
void TerminalView::mouseDoubleClickEvent(QMouseEvent *e) { e->accept(); }

void TerminalView::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_session || m_linkPressed) return;
    if (m_session->mouseReporting() && !(e->modifiers() & Qt::ShiftModifier) && m_scroll == 0 && !m_selecting) {
        const Pos p = posAt(e->position());
        m_session->mouseMove(p.line - m_session->scrollbackLines(), p.col, e->modifiers());
        return;
    }
    if (!m_selecting) return;
    if (e->position().y() < 0) setScrollOffset(m_scroll + 1);
    else if (e->position().y() > height()) setScrollOffset(m_scroll - 1);
    m_selB = posAt(e->position());
    emit selectionChanged();
    update();
}

void TerminalView::mouseReleaseEvent(QMouseEvent *e)
{
    if (!m_session) { m_linkPressed = false; return; }
    if (m_linkPressed) {
        if (e->button() != Qt::LeftButton) return;
        m_linkPressed = false;
        const Found f = linkAt(e->position());   // the output may have moved on since
        if (!f.valid || QLineF(e->position(), m_clickPos).length() > 8) return;
        m_linkOpened.restart();
        if (f.link.kind == TermLinks::Link::Url) emit urlRequested(f.link.target);
        else emit fileRequested(f.path, f.link.line, f.link.col);
        return;
    }
    if (m_session->mouseReporting() && !(e->modifiers() & Qt::ShiftModifier) && m_scroll == 0 && !m_selecting) {
        const int btn = e->button() == Qt::LeftButton ? 1 : e->button() == Qt::MiddleButton ? 2 : 3;
        m_session->mouseButton(btn, false, e->modifiers());
        return;
    }
    m_selecting = false;
    if (hasSelection() && QGuiApplication::clipboard()->supportsSelection())
        QGuiApplication::clipboard()->setText(selectedText(), QClipboard::Selection);
}

void TerminalView::wheelEvent(QWheelEvent *e)
{
    if (!m_session) return;
    if (e->modifiers() & Qt::ControlModifier) {
        const int steps = e->angleDelta().y() / 120;
        if (steps) setFontSize(fontSize() + steps);
        return;
    }
    const qreal notches = e->pixelDelta().y() != 0 ? e->pixelDelta().y() / (m_lh * 2.0 / kWheelLines) / kWheelLines
                                                   : e->angleDelta().y() / 120.0;
    if (notches * m_wheelRest < 0) m_wheelRest = 0;
    m_wheelRest += notches * kWheelLines * m_scrollSpeed;
    const int lines = int(m_wheelRest);
    m_wheelRest -= lines;
    if (!lines) return;
    if (m_session->mouseReporting() && m_scroll == 0) {        // app wants the wheel (vim, htop)
        for (int i = 0; i < qMin(qAbs(lines) / 2 + 1, 5); ++i) m_session->mouseButton(lines > 0 ? 4 : 5, true, e->modifiers());
        return;
    }
    if (m_session->altScreen() && m_scroll == 0) {             // less/man without mouse: send arrow keys
        for (int i = 0; i < qAbs(lines) / 2 + 1; ++i)
            m_session->sendKey(lines > 0 ? Qt::Key_Up : Qt::Key_Down, Qt::NoModifier, QString());
        return;
    }
    setScrollOffset(m_scroll + lines);
    e->accept();
}

#include "moc_terminalview.cpp"
