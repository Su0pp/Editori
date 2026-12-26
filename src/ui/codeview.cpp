#include "codeview.h"
#include "snippet.h"
#include "highlighter.h"
#include "conflicts.h"
#include "textsearch.h"
#include "gitgutter.h"
#include "linediff.h"
#include "diffinfo.h"
#include "diagnostics.h"
#include "brackets.h"
#include "tokyotheme.h"
#include <QClipboard>
#include <QCursor>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QSGRectangleNode>
#include <QStyleHints>
#include <QTextLayout>
#include <QtMath>

static QString pickMonospaceFamily()
{
    const QStringList preferred = {
        QStringLiteral("JetBrains Mono"), QStringLiteral("JetBrainsMono Nerd Font"),
        QStringLiteral("Fira Code"), QStringLiteral("Cascadia Code"), QStringLiteral("Iosevka"),
        QStringLiteral("Source Code Pro"), QStringLiteral("Hack"), QStringLiteral("DejaVu Sans Mono"),
    };
    const QStringList available = QFontDatabase::families();
    for (const QString &f : preferred)
        if (available.contains(f)) return f;
    return QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
}

CodeView::CodeView(QQuickItem *parent) : PaintedItem(parent)
{
    setFlag(ItemAcceptsInputMethod, true);
    setFlag(ItemIsFocusScope, false);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::MiddleButton);
    setAcceptHoverEvents(true);
    setActiveFocusOnTab(true);
    setAntialiasing(true);
    setCursor(Qt::IBeamCursor);
    setFillColor(Qt::transparent);

    m_font.setFamily(pickMonospaceFamily());
    m_font.setPointSizeF(m_baseFontSize);
    m_font.setStyleHint(QFont::Monospace);
    m_font.setFixedPitch(true);
    m_font.setHintingPreference(QFont::PreferNoHinting);
    updateMetrics();

    m_carets = new CaretLayer(this);
    m_blink.setInterval(530);
    connect(&m_blink, &QTimer::timeout, this, [this] { m_caretVisible = !m_caretVisible; m_carets->update(); });
    m_smooth.setInterval(8);  // smooth-scroll tick; each tick closes 35% of the gap
    connect(&m_smooth, &QTimer::timeout, this, &CodeView::onSmoothTick);
    m_autoScroll.setInterval(30);
    connect(&m_autoScroll, &QTimer::timeout, this, &CodeView::onAutoScroll);
    m_hoverTimer.setSingleShot(true);
    m_hoverTimer.setInterval(400);
    connect(&m_hoverTimer, &QTimer::timeout, this, [this] {
        if (!m_doc || m_drag != DragNone || m_popupOpen || m_hoverPt.x() < textLeft()) return;
        const TextPos p = posAt(m_hoverPt);
        // posAt() snaps to the nearest character: only words really under the mouse count.
        if (!rectAt(p.line, p.col).adjusted(-m_charWidth, 0, m_charWidth, 0).contains(m_hoverPt)) return;
        const auto w = m_doc->wordRange(p.line, p.col);
        const QRectF r = rectAt(p.line, w.first).united(rectAt(p.line, qMax(w.first, w.second - 1)));
        if (!r.contains(m_hoverPt)) return;
        m_hoverRect = r;
        emit hoverAt(p.line, qBound(w.first, p.col, qMax(w.first, w.second - 1)), r);
    });
    connect(TokyoTheme::notifier(), &TokyoTheme::Notifier::changed, this, [this] { invalidateLayouts(); update(); });
    connect(this, &CodeView::contentYChanged, this, &CodeView::endHover);
    connect(this, &CodeView::contentXChanged, this, &CodeView::endHover);
}

CodeView::~CodeView() { releaseDocument(); }

void CodeView::releaseDocument()
{
    if (!m_doc) return;
    disconnect(m_doc, nullptr, this, nullptr);
    if (m_doc->cursorOwner() == this) m_doc->setCursorOwner(nullptr);
}

const Cursor &CodeView::viewPrimary() const
{
    if (ownsCursors()) return m_doc->primary();
    return m_saved.at(qBound(0, m_savedPrimary, int(m_saved.size()) - 1));
}

void CodeView::claimCursors()
{
    if (!m_doc || ownsCursors()) return;
    if (auto *prev = qobject_cast<CodeView *>(m_doc->cursorOwner())) {
        prev->m_saved = m_doc->cursors();
        prev->m_savedPrimary = m_doc->primaryIndex();
        prev->update();
    }
    m_doc->setCursorOwner(this);
    m_doc->setCursors(m_saved, m_savedPrimary);
}

// ---------- setup ----------

void CodeView::setDocumentObject(QObject *o)
{
    auto *d = qobject_cast<Document *>(o);
    if (d == m_doc) return;
    releaseDocument();
    m_doc = d;
    m_saved = {Cursor{}};
    m_savedPrimary = 0;
    m_swatchRoom = 0;
    if (m_doc) {
        if (!m_doc->cursorOwner()) m_doc->setCursorOwner(this);
        else { m_saved = m_doc->cursors(); m_savedPrimary = m_doc->primaryIndex(); }
        connect(m_doc, &Document::textEdited, this, [this](TextPos a, TextPos b, TextPos e) {
            if (ownsCursors()) return;
            for (Cursor &c : m_saved) {
                c.pos = Document::mapThroughEdit(c.pos, a, b, e);
                c.anchor = Document::mapThroughEdit(c.anchor, a, b, e);
            }
        });
        connect(m_doc, &Document::contentsChanged, this, [this] {
            m_bracketsValid = false;
            invalidateLayouts();
            recomputeLongestLine();
            updateMetrics();
            update();
        });
        connect(m_doc->snippetRun(), &SnippetRun::changed, this, [this] { update(); });
        connect(m_doc, &Document::indentChanged, this, [this] { invalidateLayouts(); update(); });
        connect(m_doc, &Document::reset, this, [this] {
            m_saved = {Cursor{}};
            m_savedPrimary = 0;
            if (m_diff) {  // a refreshed diff keeps the reader's place (clamped by updateMetrics)
                m_keepViewOnReset = true;
                return;
            }
            m_contentY = m_targetY = 0;
            m_contentX = 0;
            emit contentYChanged();
            emit contentXChanged();
        });
        connect(m_doc, &Document::cursorsChanged, this, [this] {
            if (m_keepViewOnReset) {   // the cursor reset that follows a diff refresh: don't scroll to it
                m_keepViewOnReset = false;
                setContentY(m_contentY);
                update();
                return;
            }
            if (!ownsCursors()) { update(); return; }
            if (m_drag == DragNone) ensureCursorVisible();
            restartBlink();
            emitCursorInfo();
            updateSelectionClipboard();
            update();
        });
    }
    m_bracketsValid = false;
    m_contentY = m_targetY = m_contentX = 0;
    invalidateLayouts();
    recomputeLongestLine();
    updateMetrics();
    emit documentChanged();
    emit contentYChanged();
    emitCursorInfo();
    update();
}

QObject *CodeView::highlighterObject() const { return m_hl; }

void CodeView::setHighlighterObject(QObject *o)
{
    auto *h = qobject_cast<Highlighter *>(o);
    if (h == m_hl) return;
    if (m_hl) disconnect(m_hl, nullptr, this, nullptr);
    m_hl = h;
    if (m_hl) {
        connect(m_hl, &Highlighter::definitionChanged, this, [this] { m_bracketsValid = false; invalidateLayouts(); update(); });
        connect(m_hl, &Highlighter::progressed, this, [this] {
            if (m_bracketsWaiting) m_bracketsValid = false;
            if (m_plainLayouts) invalidateLayouts();
            if (m_bracketsWaiting || m_plainLayouts) update();
            m_plainLayouts = false;
        });
    }
    invalidateLayouts();
    emit highlighterChanged();
    update();
}

QObject *CodeView::findController() const { return m_find; }

void CodeView::setFindController(QObject *o)
{
    auto *f = qobject_cast<FindController *>(o);
    if (f == m_find) return;
    if (m_find) disconnect(m_find, nullptr, this, nullptr);
    m_find = f;
    if (m_find) connect(m_find, &FindController::matchesChanged, this, [this] { update(); });
    emit findControllerChanged();
    update();
}

QObject *CodeView::gitGutter() const { return m_gutter; }

void CodeView::setGitGutter(QObject *o)
{
    if (o == m_gutter) return;
    if (m_gutter) disconnect(m_gutter, nullptr, this, nullptr);
    m_gutter = o;
    if (auto *g = qobject_cast<GitGutter *>(o)) connect(g, &GitGutter::marksChanged, this, [this] { update(); });
    emit gitGutterChanged();
    update();
}

QObject *CodeView::diagnostics() const { return m_diags; }

void CodeView::setDiagnostics(QObject *o)
{
    if (o == m_diags) return;
    if (m_diags) disconnect(m_diags, nullptr, this, nullptr);
    m_diags = o;
    if (auto *d = qobject_cast<Diagnostics *>(o)) connect(d, &Diagnostics::changed, this, [this] { update(); });
    emit diagnosticsChanged();
    update();
}

QObject *CodeView::conflicts() const { return m_conflicts; }

void CodeView::setConflicts(QObject *o)
{
    auto *c = qobject_cast<Conflicts *>(o);
    if (c == m_conflicts) return;
    if (m_conflicts) disconnect(m_conflicts, nullptr, this, nullptr);
    m_conflicts = c;
    if (c) connect(c, &Conflicts::changed, this, [this] { update(); });
    emit conflictsChanged();
    update();
}

QVariantMap CodeView::selectedLines() const
{
    if (!m_doc) return {{QStringLiteral("any"), false}};
    const Cursor &c = viewPrimary();
    int to = c.end().line;
    if (c.hasSelection() && c.end().col == 0 && to > c.start().line) --to;   // ends just before that line
    return {{QStringLiteral("from"), c.start().line}, {QStringLiteral("to"), to}, {QStringLiteral("any"), c.hasSelection()}};
}

void CodeView::setHoveredLine(int line) { if (line != m_hoveredLine) { m_hoveredLine = line; emit hoveredLineChanged(); } }

bool CodeView::onChangeBar(QPointF pt, int line) const
{
    auto *g = qobject_cast<GitGutter *>(m_gutter.data());
    return g && !m_diff && g->markAt(line) && pt.x() >= m_gutterWidth - m_charWidth * 1.6 && pt.x() < m_gutterWidth - 1;
}

QVariantList CodeView::problemsAt(int line, int col) const
{
    QVariantList out;
    if (auto *d = qobject_cast<Diagnostics *>(m_diags.data()))
        for (const Diagnostic &x : d->at({line, col}))
            out << QVariantMap{{QStringLiteral("message"), x.message}, {QStringLiteral("severity"), x.severity},
                               {QStringLiteral("source"), x.code.isEmpty() ? x.source : x.source + QStringLiteral(" ") + x.code}};
    return out;
}

QRectF CodeView::rectAt(int line, int col)
{
    if (!m_doc) return {};
    const TextPos p = m_doc->buffer().clamp({line, col});
    const qreal x = xForPos(p), next = p.col < m_doc->line(p.line).size() ? xForPos({p.line, p.col + 1}) : x + m_charWidth;
    return QRectF(textLeft() - m_contentX + x, p.line * m_lineHeight - m_contentY, qMax<qreal>(1, next - x), m_lineHeight);
}

QObject *CodeView::diffInfo() const { return m_diff; }

void CodeView::setDiffInfo(QObject *o)
{
    if (o == m_diff) return;
    if (m_diff) disconnect(m_diff, nullptr, this, nullptr);
    m_diff = o;
    if (auto *d = qobject_cast<DiffInfo *>(o)) connect(d, &DiffInfo::changed, this, [this] { invalidateLayouts(); update(); });
    emit diffInfoChanged();
    update();
}

void CodeView::setFontSize(qreal s)
{
    s = qBound<qreal>(6, s, 48);
    if (qFuzzyCompare(s, m_font.pointSizeF())) return;
    const qreal topLine = m_contentY / m_lineHeight;
    m_font.setPointSizeF(s);
    updateMetrics();
    invalidateLayouts();
    setContentY(topLine * m_lineHeight);
    m_targetY = m_contentY;
    emit fontChanged();
    update();
}

void CodeView::setBaseFontSize(qreal s)
{
    m_baseFontSize = qBound<qreal>(6, s, 48);
    setFontSize(m_baseFontSize);
}

void CodeView::setLineSpacing(qreal s)
{
    s = qBound<qreal>(1.0, s, 2.5);
    if (qFuzzyCompare(s, m_lineSpacing)) return;
    const qreal topLine = m_contentY / m_lineHeight;
    m_lineSpacing = s;
    updateMetrics();
    setContentY(topLine * m_lineHeight);
    m_targetY = m_contentY;
    emit fontChanged();
    update();
}

void CodeView::setFontFamily(const QString &wanted)
{
    const QString f = wanted.isEmpty() ? pickMonospaceFamily() : wanted;
    if (f == m_font.family()) return;
    m_font.setFamily(f);
    updateMetrics();
    invalidateLayouts();
    emit fontChanged();
    update();
}

void CodeView::zoom(int steps) { setFontSize(m_font.pointSizeF() + steps); }
void CodeView::resetZoom() { setFontSize(m_baseFontSize); }

void CodeView::updateMetrics()
{
    const QFontMetricsF fm(m_font);
    const qreal oldLh = m_lineHeight, oldGutter = m_gutterWidth;
    m_lineHeight = qCeil(fm.height() * m_lineSpacing);
    m_charWidth = fm.horizontalAdvance(QLatin1Char('M'));
    m_ascentPad = (m_lineHeight - fm.height()) / 2.0;
    const int lines = m_doc ? m_doc->lineCount() : 1;
    const int digits = qMax(3, int(QString::number(lines).size()));
    m_gutterWidth = qRound(m_charWidth * (digits + 2.5) + 12);
    if (m_doc) m_doc->setPageLines(qMax(1, int(height() / m_lineHeight) - 1));
    if (oldLh != m_lineHeight || oldGutter != m_gutterWidth) emit fontChanged();
    emit contentSizeChanged();
}

void CodeView::geometryChange(const QRectF &n, const QRectF &o)
{
    PaintedItem::geometryChange(n, o);
    updateMetrics();
    setContentY(m_contentY);
}

void CodeView::invalidateLayouts() { m_layouts.clear(); }

void CodeView::recomputeLongestLine()
{
    m_longestLine = 0;
    if (!m_doc) return;
    for (const QString &l : m_doc->buffer().lines())
        m_longestLine = qMax(m_longestLine, int(qMin<qsizetype>(l.size(), kMaxPaintedChars)));
}

qreal CodeView::contentHeight() const
{
    const int lines = m_doc ? m_doc->lineCount() : 1;
    return lines * m_lineHeight + qMax<qreal>(0, height() - m_lineHeight * 3);
}

qreal CodeView::contentWidth() const
{
    return (m_longestLine + 4) * m_charWidth + (m_swatches ? m_swatchRoom : 0);
}

void CodeView::setContentY(qreal y)
{
    y = qBound<qreal>(0, y, qMax<qreal>(0, contentHeight() - height()));
    if (qFuzzyCompare(y + 1, m_contentY + 1)) return;
    m_contentY = y;
    if (!m_smooth.isActive()) m_targetY = y;
    emit contentYChanged();
    update();
}

void CodeView::setContentX(qreal x)
{
    x = qBound<qreal>(0, x, qMax<qreal>(0, contentWidth() - textAreaWidth()));
    if (qFuzzyCompare(x + 1, m_contentX + 1)) return;
    m_contentX = x;
    emit contentXChanged();
    update();
}

void CodeView::scrollToTarget(qreal y, bool smooth)
{
    m_targetY = qBound<qreal>(0, y, qMax<qreal>(0, contentHeight() - height()));
    if (!smooth) { m_smooth.stop(); setContentY(m_targetY); return; }
    if (!m_smooth.isActive()) m_smooth.start();
}

void CodeView::onSmoothTick()
{
    const qreal d = m_targetY - m_contentY;
    if (qAbs(d) < 0.5) {
        m_smooth.stop();
        setContentY(m_targetY);
        return;
    }
    const qreal next = m_contentY + d * 0.35;
    m_contentY = qBound<qreal>(0, next, qMax<qreal>(0, contentHeight() - height()));
    emit contentYChanged();
    update();
}

// ---------- layout / geometry ----------

QTextLayout *CodeView::layoutFor(int line)
{
    auto it = m_layouts.find(line);
    if (it != m_layouts.end()) return it->second.layout.get();
    if (m_layouts.size() > 600) m_layouts.clear();
    QString text = m_doc->line(line);
    if (text.size() > kMaxPaintedChars) text.truncate(kMaxPaintedChars);
    auto layout = std::make_unique<QTextLayout>(text, m_font);
    QTextOption opt;
    opt.setWrapMode(QTextOption::NoWrap);
    opt.setTabStopDistance(m_charWidth * m_doc->tabWidth());
    opt.setFlags(QTextOption::IncludeTrailingSpaces);
    layout->setTextOption(opt);
    layout->setCacheEnabled(true);
    if (m_hl && !m_hl->ready(line)) {
        m_plainLayouts = true;   // coloured once the highlighter gets here
    } else if (m_hl) {
        QVector<QTextLayout::FormatRange> fr = m_hl->formats(line);
        if (text.size() == m_doc->line(line).size()) layout->setFormats(fr);
        else {
            QVector<QTextLayout::FormatRange> clipped;
            for (auto r : fr) {
                if (r.start >= text.size()) continue;
                r.length = qMin(r.length, int(text.size()) - r.start);
                clipped.append(r);
            }
            layout->setFormats(clipped);
        }
    }
    QVector<ColorLiteral> colors;
    if (m_swatches && m_hl) colors = ColorLiterals::find(text, m_hl->definitionName());
    if (!colors.isEmpty()) {
        // Room for the squares: the character before a colour (its last one, if there's none) gets space after it.
        QVector<QTextLayout::FormatRange> fr = layout->formats();
        for (ColorLiteral &c : colors) {
            QTextLayout::FormatRange r;
            c.squareAfter = c.start == 0 || text.at(c.start - 1) == QLatin1Char('\t');   // a tab takes no spacing
            r.start = c.squareAfter ? c.start + c.length - 1 : c.start - 1;
            r.length = 1;
            for (const auto &f : std::as_const(fr)) if (f.start <= r.start && r.start < f.start + f.length) r.format = f.format;
            r.format.setFontLetterSpacingType(QFont::AbsoluteSpacing);
            r.format.setFontLetterSpacing(swatchSize() + 5);
            QVector<QTextLayout::FormatRange> cut;   // formats mustn't overlap
            for (const auto &f : std::as_const(fr)) {
                if (r.start < f.start || r.start >= f.start + f.length) { cut << f; continue; }
                if (r.start > f.start) cut << QTextLayout::FormatRange{f.start, r.start - f.start, f.format};
                if (r.start + 1 < f.start + f.length) cut << QTextLayout::FormatRange{r.start + 1, f.start + f.length - r.start - 1, f.format};
            }
            fr = cut << r;
        }
        layout->setFormats(fr);
        const qreal room = colors.size() * (swatchSize() + 5);
        if (room > m_swatchRoom) {   // lines got longer than their letters
            m_swatchRoom = room;
            QMetaObject::invokeMethod(this, [this] { emit contentSizeChanged(); }, Qt::QueuedConnection);
        }
    }
    layout->beginLayout();
    QTextLine tl = layout->createLine();
    if (tl.isValid()) { tl.setLineWidth(1e7); tl.setPosition(QPointF(0, 0)); }
    layout->endLayout();
    QTextLayout *raw = layout.get();
    m_layouts.emplace(line, LineLayout{text, std::move(layout), colors});
    return raw;
}

QRectF CodeView::swatchRect(int line, const ColorLiteral &c)
{
    const qreal size = swatchSize();
    const qreal x = !c.squareAfter ? xForPos({line, c.start}) - size - 3 : xForPos({line, c.start + c.length}) - size - 1;
    return QRectF(textLeft() - m_contentX + x, line * m_lineHeight - m_contentY + (m_lineHeight - size) / 2, size, size);
}

const ColorLiteral *CodeView::swatchAt(QPointF pt, int *line)
{
    if (!m_doc || !m_swatches || pt.x() < textLeft()) return nullptr;
    *line = int(qFloor((pt.y() + m_contentY) / m_lineHeight));
    if (*line < 0 || *line >= m_doc->lineCount()) return nullptr;
    layoutFor(*line);
    for (const ColorLiteral &c : m_layouts.at(*line).colors) if (swatchRect(*line, c).adjusted(-1, -2, 1, 2).contains(pt)) return &c;
    return nullptr;
}

void CodeView::setSwatches(bool on)
{
    if (on == m_swatches) return;
    m_swatches = on;
    invalidateLayouts();
    update();
    emit swatchesChanged();
}

// `at` is only good while the text there is still what was clicked.
static bool literalAt(const Document *doc, const QVariantMap &at, const QString &language, ColorLiteral *out)
{
    const int line = at.value(QStringLiteral("line")).toInt(), start = at.value(QStringLiteral("start")).toInt();
    if (!doc || line < 0 || line >= doc->lineCount()) return false;
    for (const ColorLiteral &c : ColorLiterals::find(doc->line(line), language))
        if (c.start == start && doc->line(line).mid(c.start, c.length) == at.value(QStringLiteral("text")).toString()) { *out = c; return true; }
    return false;
}

QString CodeView::colorText(const QVariantMap &at, const QColor &color) const
{
    ColorLiteral c;
    if (!m_hl || !literalAt(m_doc, at, m_hl->definitionName(), &c)) return {};
    return ColorLiterals::write(m_doc->line(at.value(QStringLiteral("line")).toInt()), c, color);
}

bool CodeView::setColorAt(const QVariantMap &at, const QColor &color)
{
    ColorLiteral c;
    if (!m_doc || !m_hl || m_doc->isReadOnly() || !literalAt(m_doc, at, m_hl->definitionName(), &c)) return false;
    const int line = at.value(QStringLiteral("line")).toInt();
    const QString text = ColorLiterals::write(m_doc->line(line), c, color);
    if (text == m_doc->line(line).mid(c.start, c.length)) return true;
    claimCursors();
    m_doc->replaceRanges({{{line, c.start}, {line, c.start + c.length}}}, {text});
    return true;
}

qreal CodeView::xForPos(TextPos p)
{
    QTextLayout *l = layoutFor(p.line);
    const QTextLine tl = l->lineAt(0);
    if (!tl.isValid()) return 0;
    const int len = l->text().size();
    if (p.col <= len) return tl.cursorToX(p.col);
    return tl.cursorToX(len) + (p.col - len) * m_charWidth;
}

TextPos CodeView::posAt(QPointF pt)
{
    if (!m_doc) return {};
    int line = int(qFloor((pt.y() + m_contentY) / m_lineHeight));
    if (line < 0) return {0, 0};
    if (line >= m_doc->lineCount()) return m_doc->buffer().endPos();
    const qreal x = pt.x() - textLeft() + m_contentX;
    QTextLayout *l = layoutFor(line);
    const QTextLine tl = l->lineAt(0);
    int col = tl.isValid() ? tl.xToCursor(qMax<qreal>(0, x), QTextLine::CursorBetweenCharacters) : 0;
    return {line, col};
}

// ---------- painting ----------

static QColor tinted(TokyoTheme::Ui c, int alpha)
{
    QColor q = TokyoTheme::ui(c);
    q.setAlpha(alpha);
    return q;
}

static void roundedRect(QPainter *p, const QRectF &r, qreal radius, const QColor &c)
{
    QPainterPath path;
    path.addRoundedRect(r, radius, radius);
    p->fillPath(path, c);
}

void CodeView::paint(QPainter *p)
{
    if (!m_doc) return;
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setRenderHint(QPainter::TextAntialiasing, true);

    const int first = qMax(0, int(m_contentY / m_lineHeight));
    const int last = qMin(m_doc->lineCount() - 1, int((m_contentY + height()) / m_lineHeight) + 1);
    if (m_hl && !m_hl->advance(last, 12)) m_hl->want(last);
    else if (m_plainLayouts) { invalidateLayouts(); m_plainLayouts = false; }   // measured (for the caret) before their colours were known
    const qreal tx = textLeft() - m_contentX;
    const bool focused = hasActiveFocus();
    const auto &cursors = viewCursors();

    // Diff documents: tinted added/removed lines, muted separators.
    auto *diff = qobject_cast<DiffInfo *>(m_diff.data());
    if (diff) {
        for (int line = first; line <= last; ++line) {
            const int k = diff->kindAt(line);
            if (k == DiffLineKind::Context) continue;
            const QColor c = k == DiffLineKind::Added ? tinted(TokyoTheme::Green, 38)
                           : k == DiffLineKind::Removed ? tinted(TokyoTheme::Red, 38) : tinted(TokyoTheme::SurfaceHigh, 150);
            const qreal y = line * m_lineHeight - m_contentY;
            p->fillRect(QRectF(0, y, width(), m_lineHeight), c);
            if (k != DiffLineKind::Separator) {
                const QColor bar = k == DiffLineKind::Added ? TokyoTheme::ui(TokyoTheme::Green) : TokyoTheme::ui(TokyoTheme::Red);
                p->fillRect(QRectF(0, y, 3, m_lineHeight), bar);
            }
        }
    }

    if (m_conflicts && m_conflicts->count() > 0) {
        for (int line = first; line <= last; ++line) {
            const Conflicts::Part part = m_conflicts->partAt(line);
            if (part == Conflicts::None) continue;
            const QColor c = part == Conflicts::Ours ? tinted(TokyoTheme::Green, 34) : part == Conflicts::Theirs ? tinted(TokyoTheme::Blue, 40)
                           : part == Conflicts::Base ? tinted(TokyoTheme::Muted, 26) : tinted(TokyoTheme::SurfaceHigh, 200);
            p->fillRect(QRectF(0, line * m_lineHeight - m_contentY, width(), m_lineHeight), c);
        }
    }

    // Current-line highlight (lines with an empty-selection caret).
    QSet<int> caretLines;
    for (const Cursor &c : cursors) caretLines.insert(c.pos.line);
    for (const Cursor &c : cursors) {
        if (c.hasSelection() || c.pos.line < first || c.pos.line > last) continue;
        const qreal y = c.pos.line * m_lineHeight - m_contentY;
        roundedRect(p, QRectF(6, y, width() - 12, m_lineHeight), m_lineHeight / 2.2,
                    focused ? m_currentLineColor : m_currentLineColor.darker(115));
    }

    p->save();
    p->setClipRect(QRectF(textLeft() - 4, 0, width() - textLeft() + 4, height()));

    // Indent guides.
    QPen guide(m_indentGuideColor, 1);
    p->setPen(guide);
    const int tw = m_doc->tabWidth();
    for (int line = first; line <= last; ++line) {
        const QString &s = m_doc->line(line);
        int ws = 0;
        while (ws < s.size() && (s.at(ws) == QLatin1Char(' ') || s.at(ws) == QLatin1Char('\t'))) ++ws;
        int vis = (ws == s.size()) ? 0 : m_doc->visualCol(line, ws);
        if (ws == s.size()) {  // blank line: continue guides from the next non-blank line
            for (int n = line + 1; n < qMin(m_doc->lineCount(), line + 50); ++n) {
                const QString &t = m_doc->line(n);
                int w = 0;
                while (w < t.size() && t.at(w).isSpace()) ++w;
                if (w < t.size()) { vis = m_doc->visualCol(n, w); break; }
            }
        }
        const qreal y = line * m_lineHeight - m_contentY;
        for (int g = tw; g < vis; g += tw) {
            const qreal x = qRound(tx + g * m_charWidth) + 0.5;
            p->drawLine(QPointF(x, y), QPointF(x, y + m_lineHeight));
        }
    }

    // Find matches (only when the controller is following this view's document).
    if (m_find && m_find->documentObject() == m_doc && m_find->isActive()) {
        const auto range = m_find->matchesInLines(first, last);
        const int cur = m_find->current() - 1;
        const auto &ms = m_find->matches();
        for (int i = range.first; i < range.second; ++i) {
            const TextRange &r = ms.at(i);
            const qreal x0 = tx + xForPos(r.a), x1 = tx + xForPos(r.b);
            const qreal y = r.a.line * m_lineHeight - m_contentY;
            const QRectF rect(x0 - 1, y + 2, qMax<qreal>(x1 - x0 + 2, 3), m_lineHeight - 4);
            if (i == cur) {
                QPainterPath path;
                path.addRoundedRect(rect, 5, 5);
                p->fillPath(path, tinted(TokyoTheme::Orange, 70));
                p->setPen(QPen(TokyoTheme::ui(TokyoTheme::Orange), 1.4));
                p->drawPath(path);
                p->setPen(guide);
            } else {
                roundedRect(p, rect, 5, tinted(TokyoTheme::Yellow, 56));
            }
        }
    }

    // The bracket at the caret and its partner.
    for (const TextPos &b : bracketPair()) {
        if (b.line < first || b.line > last) continue;
        const qreal x0 = tx + xForPos(b), x1 = tx + xForPos({b.line, b.col + 1});
        QPainterPath path;
        path.addRoundedRect(QRectF(x0 - 1, b.line * m_lineHeight - m_contentY + 3, x1 - x0 + 2, m_lineHeight - 6), 5, 5);
        p->fillPath(path, tinted(TokyoTheme::Blue, 46));
        p->setPen(QPen(tinted(TokyoTheme::Blue, 150), 1));
        p->drawPath(path);
        p->setPen(guide);
    }

    // The places of a snippet still to be filled in.
    if (m_doc->snippetRun()->active() && ownsCursors()) {
        for (const SnippetRun::Place &s : m_doc->snippetRun()->places()) {
            if (s.a.line != s.b.line || s.a.line < first || s.a.line > last) continue;
            const qreal x0 = tx + xForPos(s.a), x1 = tx + xForPos(s.b);
            const QRectF r(x0 - 1, s.a.line * m_lineHeight - m_contentY + 2, qMax<qreal>(3, x1 - x0 + 2), m_lineHeight - 4);
            roundedRect(p, r, 4, tinted(TokyoTheme::Blue, s.number == m_doc->snippetRun()->current() ? 46 : 26));
        }
    }

    // Selections.
    for (const Cursor &c : cursors) {
        if (!c.hasSelection()) continue;
        const TextPos s = c.start(), e = c.end();
        for (int line = qMax(s.line, first); line <= qMin(e.line, last); ++line) {
            const qreal x0 = tx + (line == s.line ? xForPos(s) : 0);
            qreal x1 = tx + (line == e.line ? xForPos(e) : xForPos({line, int(m_doc->line(line).size())}) + m_charWidth * 0.6);
            if (x1 <= x0) x1 = x0 + m_charWidth * 0.4;
            const qreal y = line * m_lineHeight - m_contentY;
            roundedRect(p, QRectF(x0, y + 1, x1 - x0, m_lineHeight - 2), 5, m_selectionColor);
        }
    }

    // Text.
    p->setPen(m_textColor);
    for (int line = first; line <= last; ++line) {
        QTextLayout *l = layoutFor(line);
        const qreal y = line * m_lineHeight - m_contentY + m_ascentPad;
        l->draw(p, QPointF(tx, y));
        const auto it = m_layouts.find(line);
        if (it == m_layouts.end() || it->second.colors.isEmpty()) continue;
        const QVector<ColorLiteral> colors = it->second.colors;   // measuring may drop the cache
        for (const ColorLiteral &c : colors) {
            const QRectF r = swatchRect(line, c);
            QPainterPath shape;
            shape.addRoundedRect(r, 3.5, 3.5);
            if (c.color.alpha() < 255) {   // half of it as it would be if it were solid
                p->save();
                p->setClipPath(shape, Qt::IntersectClip);
                p->fillRect(r, TokyoTheme::ui(TokyoTheme::Outline));
                p->fillRect(QRectF(r.topLeft(), r.size() / 2), Qt::white);
                p->fillRect(QRectF(r.center(), r.size() / 2), Qt::white);
                p->fillRect(r, c.color);
                p->restore();
            } else p->fillPath(shape, c.color);
            p->setPen(QPen(tinted(TokyoTheme::Fg, 90), 1));
            p->drawPath(shape);
            p->setPen(m_textColor);
        }
    }

    // Problems: a wavy underline in the severity's colour (dots for hints).
    if (auto *dg = qobject_cast<Diagnostics *>(m_diags.data())) {
        for (const Diagnostic &d : dg->items()) {
            if (d.a.line > last) break;
            if (d.b.line < first) continue;
            const QColor c = d.severity == Diagnostic::Error ? TokyoTheme::ui(TokyoTheme::Red) : d.severity == Diagnostic::Warning ? TokyoTheme::ui(TokyoTheme::Yellow)
                           : d.severity == Diagnostic::Info ? TokyoTheme::ui(TokyoTheme::Blue) : TokyoTheme::ui(TokyoTheme::Muted);
            for (int line = qMax(d.a.line, first); line <= qMin(d.b.line, last); ++line) {
                const QString &s = m_doc->line(line);
                int from = 0;
                while (from < s.size() && s.at(from).isSpace()) ++from;
                if (line == d.a.line) from = qMin(d.a.col, int(s.size()));
                const int to = line == d.b.line ? qMin(d.b.col, int(s.size())) : int(s.size());
                if (line != d.a.line && to <= from) continue;
                const qreal x0 = tx + xForPos({line, from});
                const qreal x1 = qMax(tx + xForPos({line, to}), x0 + m_charWidth);
                const qreal y = (line + 1) * m_lineHeight - m_contentY - m_ascentPad * 0.75;
                if (d.severity == Diagnostic::Hint) {
                    p->setPen(QPen(c, 2, Qt::DotLine));
                    p->drawLine(QPointF(x0, y), QPointF(qMin(x1, x0 + m_charWidth * 2), y));
                    continue;
                }
                QPainterPath wave(QPointF(x0, y));
                const qreal end = qMin(x1, width() + 8);
                int i = 0;
                for (qreal x = x0; x < end; x += 4, ++i) wave.quadTo(QPointF(x + 2, y + (i % 2 ? 2.6 : -2.6)), QPointF(x + 4, y));
                p->setPen(QPen(c, 1.3));
                p->drawPath(wave);
            }
        }
    }

    // The word Ctrl+click would follow.
    if (m_linkLength > 0 && m_link.line >= first && m_link.line <= last && m_link.line < m_doc->lineCount()) {
        const qreal y = (m_link.line + 1) * m_lineHeight - m_contentY - m_ascentPad * 0.75;
        p->setPen(QPen(TokyoTheme::ui(TokyoTheme::Blue), 1.4));
        p->drawLine(QPointF(tx + xForPos(m_link), y), QPointF(tx + xForPos({m_link.line, m_link.col + m_linkLength}), y));
    }

    p->restore();

    // Git change markers in the gutter.
    if (auto *g = qobject_cast<GitGutter *>(m_gutter.data())) {
        const qreal bx = m_gutterWidth - m_charWidth * 1.05;
        for (int line = first; line <= last; ++line) {
            const int m = g->markAt(line);
            if (!m) continue;
            const qreal y = line * m_lineHeight - m_contentY;
            if (m & (GutterMark::Added | GutterMark::Modified)) {
                const QColor c = (m & GutterMark::Added) ? TokyoTheme::ui(TokyoTheme::Green) : TokyoTheme::ui(TokyoTheme::Blue);
                roundedRect(p, QRectF(bx, y + 1, 3, m_lineHeight - 2), 1.5, c);
            }
            auto wedge = [&](qreal wy) {
                QPainterPath path;
                path.moveTo(bx - 1, wy - 4);
                path.lineTo(bx + 5, wy);
                path.lineTo(bx - 1, wy + 4);
                path.closeSubpath();
                p->fillPath(path, TokyoTheme::ui(TokyoTheme::Red));
            };
            if (m & GutterMark::DeletedAbove) wedge(y);
            if (m & GutterMark::DeletedBelow) wedge(y + m_lineHeight);
        }
    }

    // Gutter line numbers.
    QFont nf = m_font;
    nf.setPointSizeF(m_font.pointSizeF() * 0.92);
    p->setFont(nf);
    auto *dgLines = qobject_cast<Diagnostics *>(m_diags.data());
    for (int line = first; line <= last; ++line) {
        const bool cur = caretLines.contains(line);
        const int sev = dgLines ? dgLines->severityOnLine(line) : 0;
        p->setPen(sev == Diagnostic::Error ? TokyoTheme::ui(TokyoTheme::Red) : sev == Diagnostic::Warning ? TokyoTheme::ui(TokyoTheme::Yellow)
                  : cur ? m_currentLineNumberColor : m_lineNumberColor);
        const qreal y = line * m_lineHeight - m_contentY;
        const QRectF r(0, y, m_gutterWidth - m_charWidth * 1.6, m_lineHeight);
        int number = line + 1;
        if (diff) {
            const int k = diff->kindAt(line);
            number = k == DiffLineKind::Removed ? diff->oldNumberAt(line) : diff->newNumberAt(line);
            if (k == DiffLineKind::Added) p->setPen(TokyoTheme::ui(TokyoTheme::Green));
            else if (k == DiffLineKind::Removed) p->setPen(TokyoTheme::ui(TokyoTheme::Red));
        }
        if (number > 0) p->drawText(r, Qt::AlignRight | Qt::AlignVCenter, QString::number(number));
    }
}

QVector<QRectF> CodeView::caretRects()
{
    QVector<QRectF> out;
    if (!m_doc || !m_caretVisible || !hasActiveFocus()) return out;
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1;
    const QRectF area(textLeft() - 4, 0, width() - textLeft() + 4, height());
    const QVector<Cursor> cursors = viewCursors();
    for (const Cursor &c : cursors) {
        const qreal y = c.pos.line * m_lineHeight - m_contentY;
        if (c.pos.line >= m_doc->lineCount() || y + m_lineHeight < 0 || y > height()) continue;
        const qreal x = qRound((textLeft() - m_contentX + xForPos(c.pos) - 1) * dpr) / dpr;
        const QRectF r = QRectF(x, y + 3, 2, m_lineHeight - 6).intersected(area);
        if (!r.isEmpty()) out << r;
    }
    return out;
}

CaretLayer::CaretLayer(CodeView *view) : QQuickItem(view), m_view(view) { setFlag(ItemHasContents); }

QSGNode *CaretLayer::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    delete old;
    const QVector<QRectF> rects = m_view->caretRects();
    if (rects.isEmpty()) return nullptr;
    auto *all = new QSGNode;
    for (const QRectF &r : rects) {
        QSGRectangleNode *n = window()->createRectangleNode();
        n->setRect(r);
        n->setColor(m_view->caretColor());
        n->setFlag(QSGNode::OwnedByParent);
        all->appendChildNode(n);
    }
    return all;
}

void CodeView::itemChange(ItemChange change, const ItemChangeData &data)
{
    PaintedItem::itemChange(change, data);
    if (change == ItemVisibleHasChanged && !isVisible()) invalidateLayouts();
}

QVector<TextPos> CodeView::bracketPair()
{
    if (!m_doc || m_diff || cursorCount() != 1 || viewPrimary().hasSelection()) return {};
    const TextPos at = m_doc->buffer().clamp(viewPrimary().pos);
    if (m_bracketsValid && at == m_bracketsFor) return m_brackets;
    m_bracketsValid = true;
    m_bracketsFor = at;
    m_brackets.clear();
    const BracketPair b = findBrackets(m_doc, m_hl, at);
    if (b.ok) m_brackets = {b.open, b.close};
    m_bracketsWaiting = b.waitingFor >= 0;
    if (m_bracketsWaiting) m_hl->want(b.waitingFor + 200);
    return m_brackets;
}

// ---------- cursor info / blink ----------

int CodeView::cursorLine() const { return m_doc ? viewPrimary().pos.line + 1 : 0; }
int CodeView::cursorColumn() const
{
    if (!m_doc) return 0;
    const TextPos p = m_doc->buffer().clamp(viewPrimary().pos);
    return m_doc->visualCol(p.line, p.col) + 1;
}

int CodeView::selectedChars() const
{
    if (!m_doc) return 0;
    int n = 0;
    for (const Cursor &c : viewCursors())
        if (c.hasSelection()) n += m_doc->buffer().text(c.start(), c.end()).size();
    return n;
}

void CodeView::emitCursorInfo() { emit cursorInfoChanged(); }

void CodeView::restartBlink()
{
    m_caretVisible = true;
    if (hasActiveFocus()) m_blink.start();
}

void CodeView::focusInEvent(QFocusEvent *e)
{
    PaintedItem::focusInEvent(e);
    claimCursors();
    emitCursorInfo();
    restartBlink();
    update();
}

void CodeView::focusOutEvent(QFocusEvent *e)
{
    PaintedItem::focusOutEvent(e);
    m_blink.stop();
    update();
}

void CodeView::ensureCursorVisible()
{
    if (!m_doc || height() <= 0 || !ownsCursors()) return;
    const TextPos p = m_doc->primary().pos;
    const qreal y = p.line * m_lineHeight;
    const qreal margin = qMin<qreal>(m_lineHeight * 3, height() / 3);
    qreal target = m_smooth.isActive() ? m_targetY : m_contentY;
    if (y < target + margin) target = y - margin;
    else if (y + m_lineHeight > target + height() - margin) target = y + m_lineHeight - height() + margin;
    if (target != (m_smooth.isActive() ? m_targetY : m_contentY)) scrollToTarget(target, false);

    const qreal x = xForPos(p);
    const qreal w = textAreaWidth();
    const qreal hm = m_charWidth * 4;
    if (x < m_contentX + hm) setContentX(x - hm);
    else if (x > m_contentX + w - hm) setContentX(x - w + hm);
}

void CodeView::goToLine(int line)
{
    if (!m_doc) return;
    claimCursors();
    m_doc->setCursor({qBound(0, line, m_doc->lineCount() - 1), 0});
    scrollToTarget(m_doc->primary().pos.line * m_lineHeight - height() / 3, false);
}

void CodeView::goToPosition(int line, int column)
{
    if (!m_doc) return;
    claimCursors();
    const int l = qBound(0, line, m_doc->lineCount() - 1);
    m_doc->setCursor({l, m_doc->colForVisual(l, qMax(0, column))});
    scrollToTarget(l * m_lineHeight - height() / 3, false);
}

QString CodeView::singleLineSelection() const
{
    if (!m_doc) return {};
    const Cursor &c = viewPrimary();
    if (!c.hasSelection() || c.start().line != c.end().line) return {};
    return m_doc->buffer().text(c.start(), c.end());
}

void CodeView::selectRange(int line, int column, int length)
{
    if (!m_doc) return;
    claimCursors();
    const int l = qBound(0, line, m_doc->lineCount() - 1);
    const int len = int(m_doc->line(l).size());
    const int a = qBound(0, column, len), b = qBound(0, column + length, len);
    m_doc->setCursors({Cursor{{l, b}, {l, a}, -1}});
    scrollToTarget(l * m_lineHeight - height() / 3, false);
}

void CodeView::restoreView(int line, int column, qreal y)
{
    if (!m_doc) return;
    const TextPos p = m_doc->buffer().clamp({line, column});
    m_saved = {Cursor{p, p, -1}};
    m_savedPrimary = 0;
    if (ownsCursors()) m_doc->setCursors(m_saved);
    scrollToTarget(y, false);
}

bool CodeView::runAction(const QString &name)
{
    if (!m_doc) return false;
    claimCursors();
    restartBlink();
    endHover();
    Document &d = *m_doc;
    if (name == QLatin1String("undo")) d.undo();
    else if (name == QLatin1String("redo")) d.redo();
    else if (name == QLatin1String("selectAll")) d.selectAll();
    else if (name == QLatin1String("toggleComment")) { if (m_hl) d.toggleLineComment(m_hl->lineCommentMarker()); }
    else if (name == QLatin1String("duplicateLineDown")) d.duplicateLines(1);
    else if (name == QLatin1String("duplicateLineUp")) d.duplicateLines(-1);
    else if (name == QLatin1String("addCursorAbove")) d.addCursorAbove();
    else if (name == QLatin1String("addCursorBelow")) d.addCursorBelow();
    else if (name == QLatin1String("selectLine")) d.selectLines(d.primary().start().line, d.primary().end().line);
    else if (name == QLatin1String("moveLineUp")) d.moveLines(-1);
    else if (name == QLatin1String("moveLineDown")) d.moveLines(1);
    else if (name == QLatin1String("deleteLine")) d.deleteLines();
    else if (name == QLatin1String("jumpToBracket")) {
        if (m_hl) m_hl->advance(d.primary().pos.line + kMaxBracketLines, 300);
        const BracketPair b = findBrackets(m_doc, m_hl, d.primary().pos);
        if (!b.ok) return false;
        const bool atOpen = d.primary().pos == b.open || d.primary().pos == TextPos{b.open.line, b.open.col + 1};
        d.setCursor(atOpen ? b.close : b.open);
    }
    else if (name == QLatin1String("addNextOccurrence")) d.addCursorAtNextOccurrence();
    else if (name == QLatin1String("indent")) d.indent();
    else if (name == QLatin1String("outdent")) d.outdent();
    else if (name == QLatin1String("copy")) copy(false);
    else if (name == QLatin1String("cut")) copy(true);
    else if (name == QLatin1String("paste")) pasteClipboard();
    else if (name == QLatin1String("zoomIn")) zoom(1);
    else if (name == QLatin1String("zoomOut")) zoom(-1);
    else if (name == QLatin1String("zoomReset")) resetZoom();
    else return false;
    return true;
}

// ---------- clipboard ----------

void CodeView::copy(bool cut)
{
    if (!m_doc) return;
    QString text = m_doc->selectedText();
    const bool anySelection = std::any_of(m_doc->cursors().begin(), m_doc->cursors().end(),
                                          [](const Cursor &c) { return c.hasSelection(); });
    if (!anySelection) {
        QStringList lines;
        for (const Cursor &c : m_doc->cursors()) lines << m_doc->line(c.pos.line);
        text = lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
        m_lineCopy = text;
        QGuiApplication::clipboard()->setText(text);
        if (cut) m_doc->deleteLines();
        return;
    }
    m_lineCopy.clear();
    QGuiApplication::clipboard()->setText(text);
    if (cut) m_doc->deleteSelections();
}

void CodeView::pasteClipboard(bool selectionClipboard)
{
    if (!m_doc) return;
    const QString text = QGuiApplication::clipboard()->text(selectionClipboard ? QClipboard::Selection : QClipboard::Clipboard);
    if (text.isEmpty()) return;
    const bool anySelection = std::any_of(m_doc->cursors().begin(), m_doc->cursors().end(),
                                          [](const Cursor &c) { return c.hasSelection(); });
    if (!selectionClipboard && !anySelection && !m_lineCopy.isEmpty() && text == m_lineCopy
        && m_doc->cursors().size() == 1) {
        // Whole-line paste goes above the current line, like VS Code.
        const Cursor c = m_doc->primary();
        m_doc->setCursor({c.pos.line, 0});
        m_doc->paste(text);
        m_doc->setCursor({c.pos.line + int(text.count(QLatin1Char('\n'))), c.pos.col});
        return;
    }
    m_doc->paste(text);
}

void CodeView::updateSelectionClipboard()
{
    if (!m_doc || !QGuiApplication::clipboard()->supportsSelection()) return;
    const QString t = m_doc->selectedText();
    if (!t.isEmpty()) QGuiApplication::clipboard()->setText(t, QClipboard::Selection);
}

// ---------- keyboard ----------

void CodeView::keyPressEvent(QKeyEvent *e)
{
    if (!m_doc) { e->ignore(); return; }
    claimCursors();
    const auto mods = e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
    const bool shift = mods & Qt::ShiftModifier;
    const bool ctrl = mods & Qt::ControlModifier;
    const bool alt = mods & Qt::AltModifier;
    const int key = e->key();
    Document &d = *m_doc;
    restartBlink();
    endHover();
    if (key == Qt::Key_Control || !ctrl) setLink({}, 0);

    if (m_popupOpen && !ctrl && !alt && !shift) {
        switch (key) {
        case Qt::Key_Up: case Qt::Key_Down: case Qt::Key_PageUp: case Qt::Key_PageDown:
        case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Tab: case Qt::Key_Escape:
            emit popupKey(key);
            return;
        default: break;
        }
    }
    if (m_commandKeys && ctrl && !alt && !shift && key == Qt::Key_Space) { emit completionRequested(); return; }
    if (key == Qt::Key_Escape) emit escapePressed();

    auto move = [&](Document::Move m) { d.moveCursors(m, shift); };

    switch (key) {
    case Qt::Key_Left: move(ctrl ? Document::WordLeft : Document::Left); return;
    case Qt::Key_Right: move(ctrl ? Document::WordRight : Document::Right); return;
    case Qt::Key_Up:
        if (!m_commandKeys && (alt || (ctrl && shift))) { e->ignore(); return; }
        if (alt && shift) { d.duplicateLines(-1); return; }
        if (alt) { d.moveLines(-1); return; }
        if (ctrl && shift) { d.addCursorAbove(); return; }
        if (ctrl) { scrollToTarget(m_targetY - m_lineHeight, true); return; }
        move(Document::Up); return;
    case Qt::Key_Down:
        if (!m_commandKeys && (alt || (ctrl && shift))) { e->ignore(); return; }
        if (alt && shift) { d.duplicateLines(1); return; }
        if (alt) { d.moveLines(1); return; }
        if (ctrl && shift) { d.addCursorBelow(); return; }
        if (ctrl) { scrollToTarget(m_targetY + m_lineHeight, true); return; }
        move(Document::Down); return;
    case Qt::Key_Home: move(ctrl ? Document::DocStart : Document::LineStart); return;
    case Qt::Key_End: move(ctrl ? Document::DocEnd : Document::LineEnd); return;
    case Qt::Key_PageUp: move(Document::PageUp); return;
    case Qt::Key_PageDown: move(Document::PageDown); return;
    case Qt::Key_Escape:
        d.snippetRun()->end();
        if (d.cursors().size() > 1 || d.primary().hasSelection()) { d.collapseToPrimary(); return; }
        e->ignore(); return;
    case Qt::Key_Return: case Qt::Key_Enter:
        if (ctrl && shift) { d.moveCursors(Document::Up, false); d.moveCursors(Document::LineEnd, false); d.newline(); return; }
        if (ctrl) { d.moveCursors(Document::LineEnd, false); d.newline(); return; }
        d.newline(); return;
    case Qt::Key_Backspace:
        if (ctrl && !d.primary().hasSelection()) { d.moveCursors(Document::WordLeft, true); d.deleteSelections(); return; }
        d.backspace(); return;
    case Qt::Key_Delete:
        if (shift && !ctrl) { copy(true); return; }
        if (ctrl && !d.primary().hasSelection()) { d.moveCursors(Document::WordRight, true); d.deleteSelections(); return; }
        d.del(); return;
    case Qt::Key_Tab: if (!d.snippetRun()->step(1)) d.indent(); return;
    case Qt::Key_Backtab: if (!d.snippetRun()->step(-1)) d.outdent(); return;
    case Qt::Key_Insert:
        if (ctrl) { copy(false); return; }
        if (shift) { pasteClipboard(); return; }
        break;
    default: break;
    }

    if (ctrl && !alt) {
        switch (key) {
        case Qt::Key_C: copy(false); return;
        case Qt::Key_X: copy(true); return;
        case Qt::Key_V: pasteClipboard(); return;
        default: break;
        }
        if (m_commandKeys) switch (key) {
        case Qt::Key_A: d.selectAll(); return;
        case Qt::Key_Z: if (shift) d.redo(); else d.undo(); return;
        case Qt::Key_Y: d.redo(); return;
        case Qt::Key_D: d.addCursorAtNextOccurrence(); return;
        case Qt::Key_L: runAction(QStringLiteral("selectLine")); return;
        case Qt::Key_K: if (shift) { d.deleteLines(); return; } break;
        case Qt::Key_Slash: case Qt::Key_NumberSign:
            if (m_hl) d.toggleLineComment(m_hl->lineCommentMarker());
            return;
        case Qt::Key_BracketRight: d.indent(); return;
        case Qt::Key_BracketLeft: d.outdent(); return;
        case Qt::Key_Plus: case Qt::Key_Equal: zoom(1); return;
        case Qt::Key_Minus: zoom(-1); return;
        case Qt::Key_0: resetZoom(); return;
        default: break;
        }
        e->ignore();  // let application shortcuts (Ctrl+S, Ctrl+O...) handle it
        return;
    }

    const QString text = e->text();
    if (!text.isEmpty() && !(mods & (Qt::ControlModifier | Qt::MetaModifier))) {
        bool printable = true;
        for (QChar ch : text)
            if (!ch.isPrint() && ch != QLatin1Char('\t')) printable = false;
        if (printable) { d.type(text); emit typed(text); return; }
    }
    e->ignore();
}

void CodeView::inputMethodEvent(QInputMethodEvent *e)
{
    if (m_doc && !e->commitString().isEmpty()) { m_doc->type(e->commitString()); emit typed(e->commitString()); }
    e->accept();
}

QVariant CodeView::inputMethodQuery(Qt::InputMethodQuery q) const
{
    switch (q) {
    case Qt::ImEnabled: return true;
    case Qt::ImCursorRectangle: {
        if (!m_doc) return QRectF();
        auto *self = const_cast<CodeView *>(this);
        const TextPos p = m_doc->primary().pos;
        return QRectF(textLeft() - m_contentX + self->xForPos(p), p.line * m_lineHeight - m_contentY, 2, m_lineHeight);
    }
    case Qt::ImFont: return m_font;
    case Qt::ImHints: return int(Qt::ImhMultiLine | Qt::ImhNoPredictiveText);
    default: return PaintedItem::inputMethodQuery(q);
    }
}

// ---------- mouse ----------

void CodeView::mousePressEvent(QMouseEvent *e)
{
    if (!m_doc) return;
    forceActiveFocus(Qt::MouseFocusReason);
    const QPointF pt = e->position();
    if (e->button() == Qt::MiddleButton) {
        m_doc->setCursor(posAt(pt));
        pasteClipboard(true);
        return;
    }
    const int dblInterval = QGuiApplication::styleHints()->mouseDoubleClickInterval();
    if (m_clickTimer.isValid() && m_clickTimer.elapsed() < dblInterval
        && QLineF(pt, m_clickPos).length() < 6) ++m_clickCount;
    else m_clickCount = 1;
    m_clickTimer.restart();
    m_clickPos = pt;

    const TextPos p = posAt(pt);
    endHover();
    int swatchLine = 0;
    if (const ColorLiteral *c = e->button() == Qt::LeftButton && !e->modifiers() && !m_doc->isReadOnly() ? swatchAt(pt, &swatchLine) : nullptr) {
        m_clickCount = 0;
        const QVariantMap at{{QStringLiteral("line"), swatchLine}, {QStringLiteral("start"), c->start}, {QStringLiteral("text"), m_doc->line(swatchLine).mid(c->start, c->length)}};
        emit swatchClicked(at, c->color, swatchRect(swatchLine, *c));
        e->accept();
        return;
    }
    if (e->button() == Qt::LeftButton && !e->modifiers() && onChangeBar(pt, p.line)) {
        m_clickCount = 0;
        emit changeBarClicked(p.line, pt.x(), pt.y());
        e->accept();
        return;
    }
    if ((e->modifiers() & Qt::ControlModifier) && !(e->modifiers() & (Qt::AltModifier | Qt::ShiftModifier)) && pt.x() >= textLeft()) {
        m_doc->setCursor(p);
        setLink({}, 0);
        m_clickCount = 0;
        emit definitionRequested();
        e->accept();
        return;
    }
    const bool alt = e->modifiers() & Qt::AltModifier;
    const bool shift = e->modifiers() & Qt::ShiftModifier;
    m_dragBase.clear();
    if (alt) {
        m_dragBase = m_doc->cursors();
        if (m_clickCount == 1) m_doc->addCursor(p);
    }

    if (pt.x() < textLeft() - 4) {  // gutter: select whole line(s)
        m_drag = DragLine;
        m_dragOrigin = Cursor{p, p, -1};
        m_doc->selectLines(p.line, p.line);
    } else if (m_clickCount >= 3) {
        m_drag = DragLine;
        m_dragOrigin = Cursor{p, p, -1};
        m_doc->selectLines(p.line, p.line);
    } else if (m_clickCount == 2) {
        m_drag = DragWord;
        const auto r = m_doc->wordRange(p.line, p.col);
        m_dragOrigin = Cursor{{p.line, r.second}, {p.line, r.first}, -1};
        if (alt) { QVector<Cursor> cs = m_dragBase; cs.append(m_dragOrigin); m_doc->setCursors(cs); }
        else m_doc->setCursors({m_dragOrigin});
    } else if (shift) {
        m_drag = DragChar;
        Cursor c = m_doc->primary();
        c.pos = p;
        m_dragOrigin = Cursor{c.anchor, c.anchor, -1};
        m_doc->setCursors({c});
    } else {
        m_drag = DragChar;
        m_dragOrigin = Cursor{p, p, -1};
        if (!alt) m_doc->setCursor(p);
    }
    m_lastMouse = pt;
    restartBlink();
    e->accept();
}

// Qt sends this after the press of a second click, which has been counted already.
void CodeView::mouseDoubleClickEvent(QMouseEvent *e) { e->accept(); }

// ---------- hover ----------

void CodeView::endHover()
{
    m_hoverTimer.stop();
    if (m_hoverRect.isNull()) return;
    m_hoverRect = QRectF();
    emit hoverEnded();
}

void CodeView::setLink(TextPos a, int length)
{
    if (a == m_link && length == m_linkLength) return;
    m_link = a;
    m_linkLength = length;
    setCursor(length > 0 ? Qt::PointingHandCursor : Qt::IBeamCursor);
    update();
}

void CodeView::hoverMoveEvent(QHoverEvent *e)
{
    PaintedItem::hoverMoveEvent(e);
    const QPointF pt = e->position();
    if (pt == m_hoverPt) return;
    m_hoverPt = pt;
    const int under = m_doc && pt.y() + m_contentY < m_doc->lineCount() * m_lineHeight ? posAt(pt).line : -1;
    setHoveredLine(under);
    if (!m_hoverRect.isNull() && !m_hoverRect.contains(pt)) endHover();
    if (m_hoverRect.isNull()) m_hoverTimer.start();
    if ((e->modifiers() & Qt::ControlModifier) && m_doc && m_diags && !m_diff && pt.x() >= textLeft()) {
        const TextPos p = posAt(pt);
        const auto w = m_doc->wordRange(p.line, p.col);
        const QString &s = m_doc->line(p.line);
        if (w.second > w.first && Document::isWordChar(s.at(w.first))
            && rectAt(p.line, w.first).united(rectAt(p.line, w.second - 1)).contains(pt)) {
            setLink({p.line, w.first}, w.second - w.first);
            return;
        }
    }
    setLink({}, 0);
    int line = 0;
    setCursor(under >= 0 && (onChangeBar(pt, under) || swatchAt(pt, &line)) ? Qt::PointingHandCursor : Qt::IBeamCursor);
}

void CodeView::hoverLeaveEvent(QHoverEvent *e)
{
    PaintedItem::hoverLeaveEvent(e);
    m_hoverPt = QPointF(-1, -1);
    setHoveredLine(-1);
    endHover();
    setLink({}, 0);
}

void CodeView::keyReleaseEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Control) setLink({}, 0);
    PaintedItem::keyReleaseEvent(e);
}

void CodeView::extendDrag(QPointF pt)
{
    if (!m_doc || m_drag == DragNone) return;
    const TextPos p = posAt(pt);
    Cursor c;
    switch (m_drag) {
    case DragChar:
        c = Cursor{p, m_dragOrigin.anchor, -1};
        break;
    case DragWord: {
        const auto r = m_doc->wordRange(p.line, p.col);
        const TextPos ws{p.line, r.first}, we{p.line, r.second};
        if (p < m_dragOrigin.start()) c = Cursor{ws, m_dragOrigin.end(), -1};
        else c = Cursor{qMax(we, m_dragOrigin.end()), m_dragOrigin.start(), -1};
        break;
    }
    case DragLine: {
        const int a = m_dragOrigin.pos.line;
        const auto lineEnd = [&](int l) {
            return l + 1 < m_doc->lineCount() ? TextPos{l + 1, 0} : TextPos{l, int(m_doc->line(l).size())};
        };
        if (p.line < a) c = Cursor{{p.line, 0}, lineEnd(a), -1};
        else c = Cursor{lineEnd(p.line), {a, 0}, -1};
        break;
    }
    default: return;
    }
    if (!m_dragBase.isEmpty()) {
        QVector<Cursor> cs = m_dragBase;
        cs.append(c);
        m_doc->setCursors(cs);
    } else {
        m_doc->setCursors({c});
    }
}

void CodeView::mouseMoveEvent(QMouseEvent *e)
{
    m_lastMouse = e->position();
    extendDrag(m_lastMouse);
    const bool outside = m_lastMouse.y() < 0 || m_lastMouse.y() > height()
        || m_lastMouse.x() > width() || m_lastMouse.x() < textLeft();
    if (outside && !m_autoScroll.isActive()) m_autoScroll.start();
    else if (!outside) m_autoScroll.stop();
}

void CodeView::onAutoScroll()
{
    if (m_drag == DragNone) { m_autoScroll.stop(); return; }
    const qreal y = m_lastMouse.y();
    if (y < 0) setContentY(m_contentY - qMin<qreal>(-y, 300) * 0.5 - 4);
    else if (y > height()) setContentY(m_contentY + qMin<qreal>(y - height(), 300) * 0.5 + 4);
    const qreal x = m_lastMouse.x();
    if (x > width()) setContentX(m_contentX + (x - width()) * 0.5 + 4);
    else if (x < textLeft()) setContentX(m_contentX - (textLeft() - x) * 0.5 - 4);
    m_targetY = m_contentY;
    extendDrag(m_lastMouse);
}

void CodeView::mouseReleaseEvent(QMouseEvent *e)
{
    Q_UNUSED(e)
    m_drag = DragNone;
    m_dragBase.clear();
    m_autoScroll.stop();
}

void CodeView::wheelEvent(QWheelEvent *e)
{
    if (e->modifiers() & Qt::ControlModifier) {
        const int steps = e->angleDelta().y() / 120;
        if (steps) zoom(steps);
        e->accept();
        return;
    }
    QPoint pixel = e->pixelDelta();
    QPoint angle = e->angleDelta();
    if (e->modifiers() & Qt::ShiftModifier) { pixel = pixel.transposed(); angle = angle.transposed(); }
    if (!pixel.isNull()) {
        m_smooth.stop();
        setContentY(m_contentY - pixel.y() * kTouchpadScale * m_scrollSpeed);
        setContentX(m_contentX - pixel.x() * kTouchpadScale);
    } else {
        const qreal linesY = angle.y() / 120.0 * kWheelLines * m_scrollSpeed;
        const qreal linesX = angle.x() / 120.0 * 6.0;
        if (linesY) scrollToTarget((m_smooth.isActive() ? m_targetY : m_contentY) - linesY * m_lineHeight, true);
        if (linesX) setContentX(m_contentX - linesX * m_charWidth);
    }
    e->accept();
}

#include "moc_codeview.cpp"
