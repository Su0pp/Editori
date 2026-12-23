#include "markdownview.h"
#include "document.h"
#include "highlighter.h"
#include "tokyotheme.h"
#include <KSyntaxHighlighting/Repository>
#include <QAbstractTextDocumentLayout>
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSvgRenderer>
#include <QTextBlock>
#include <QTextList>
#include <QTextTable>
#include <QUrl>
#include <QtMath>
#include <algorithm>
#include <algorithm>
#include <numeric>

namespace {
constexpr qreal kMargin = 30;
constexpr qreal kPageWidth = 860;
constexpr int kSlow = 500;   // ms
constexpr int kTooLong = 2 * 1024 * 1024;   // characters

// Blocks from <pre> are marked, and then allowed to wrap: a preview has no sideways scrolling.
constexpr int kCode = QTextFormat::UserProperty + 7;
bool isCode(const QTextBlock &b) { return b.blockFormat().boolProperty(kCode); }

// Pictures are put in by hand. Whatever else a document asks for, it doesn't get.
class Page : public QTextDocument {
protected:
    QVariant loadResource(int, const QUrl &) override { return QImage(); }
};

// A drawing without what it would load from elsewhere.
QByteArray ownPartsOnly(const QString &path)
{
    QFile f(path);
    if (f.size() > 16 * 1024 * 1024 || !f.open(QIODevice::ReadOnly)) return {};
    QString svg = QString::fromUtf8(f.readAll());
    if (svg.contains(QLatin1String("<!ENTITY"), Qt::CaseInsensitive)) return {};   // could spell out anything
    // What stays: places in the drawing itself, and PNG and JPEG pictures inside it.
    static const QRegularExpression href(QStringLiteral("[\\w:.-]*href\\s*=\\s*([\"'])(?!#|data:image/(?:png;base64,\\s*iVBOR|jpe?g;base64,\\s*/9j/)).*?\\1"),
                                         QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    return svg.remove(href).toUtf8();
}
}

MarkdownView::MarkdownView(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    setFlag(ItemClipsChildrenToShape);
    setClip(true);
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &MarkdownView::refreshNow);
    connect(this, &QQuickItem::visibleChanged, this, [this] { if (isVisible() && m_dirty) later(); });
}

MarkdownView::~MarkdownView() = default;

QObject *MarkdownView::documentObject() const { return m_text; }

void MarkdownView::setDocumentObject(QObject *o)
{
    auto *d = qobject_cast<Document *>(o);
    if (d == m_text) return;
    if (m_text) disconnect(m_text, nullptr, this, nullptr);
    m_text = d;
    if (d) connect(d, &Document::contentsChanged, this, &MarkdownView::later);
    if (d) connect(d, &Document::modifiedChanged, this, [this](bool modified) { if (!modified && m_dirty && m_active) m_timer.start(0); });
    m_dirty = true;
    refreshNow();
    emit documentChanged();
}

void MarkdownView::setActive(bool on)
{
    if (on == m_active) return;
    m_active = on;
    if (on && m_dirty) refreshNow();
    emit activeChanged();
}

void MarkdownView::setFolder(const QString &f) { if (f == m_folder) return; m_folder = f; restyle(); emit folderChanged(); }
void MarkdownView::setRoot(const QString &r) { if (r == m_root) return; m_root = r; restyle(); emit folderChanged(); }
void MarkdownView::setFontSize(qreal s) { s = qBound<qreal>(8, s, 48); if (qFuzzyCompare(s, m_fontSize)) return; m_fontSize = s; restyle(); }
void MarkdownView::setFontFamily(const QString &f) { if (f == m_family) return; m_family = f; restyle(); }
void MarkdownView::setCodeFamily(const QString &f) { if (f == m_codeFamily) return; m_codeFamily = f; restyle(); }
void MarkdownView::setColors(const QVariantMap &c) { if (c == m_colors) return; m_colors = c; restyle(); }

void MarkdownView::restyle()
{
    m_dirty = true;
    if (m_active) m_timer.start(0);
    emit styleChanged();
}

void MarkdownView::later()
{
    m_dirty = true;
    // A long document takes a while each time, so it's made less often, and a very long one only when it's saved.
    if (m_active && m_lastTook < kSlow) m_timer.start(qBound(60, m_lastTook * 4, 1500));
}

qreal MarkdownView::pageWidth() const { return qMax<qreal>(120, qMin(width() - 2 * kMargin, kPageWidth)); }
QPointF MarkdownView::origin() const { return {qreal(qRound((width() - pageWidth()) / 2)), kMargin - 8 - m_y}; }
qreal MarkdownView::contentHeight() const { return m_doc ? m_doc->size().height() + 2 * kMargin : 0; }

void MarkdownView::refreshNow()
{
    if (!m_active) return;
    m_timer.stop();
    m_dirty = false;
    QElapsedTimer took;
    took.start();
    const qreal line = m_doc ? topLine() : 0;
    const qreal keep = m_y;
    const QString text = !m_text ? QString()
        : m_text->text().size() > kTooLong ? QStringLiteral("*This file is too long to preview.*") : m_text->text();
    m_result = Markdown::toHtml(text);

    auto doc = std::make_unique<Page>();
    doc->setUndoRedoEnabled(false);
    doc->setDocumentMargin(0);
    QFont f;
    if (!m_family.isEmpty()) f.setFamilies({m_family, QGuiApplication::font().family()});
    f.setPixelSize(qRound(m_fontSize));
    doc->setDefaultFont(f);
    QTextOption wrap;
    wrap.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    doc->setDefaultTextOption(wrap);
    const auto css = [this](const char *c) { return colour(c).name(); };
    const auto px = [this](qreal k) { return QString::number(qRound(m_fontSize * k)); };
    QString style = QStringLiteral("body { color: %1; } a { color: %2; text-decoration: none; } p, li { line-height: 145%; } p { margin-top: 0; margin-bottom: %3px; }")
        .arg(css("text"), css("link"), px(0.8));
    style += QStringLiteral("ul, ol { margin-top: 0; margin-bottom: %1px; } li { margin-bottom: %2px; } blockquote { color: %3; margin: 0 0 %1px %4px; }")
        .arg(px(0.8), px(0.25), css("dim"), px(1.3));
    const qreal sizes[] = {2.0, 1.55, 1.28, 1.1, 1.0, 0.92};
    for (int i = 0; i < 6; ++i)
        style += QStringLiteral("h%1 { font-size: %2px; font-weight: 600; color: %3; margin-top: %4px; margin-bottom: %5px; }")
            .arg(i + 1).arg(px(sizes[i])).arg(css("heading")).arg(px(i < 2 ? 1.5 : 1.2)).arg(px(0.6));
    style += QStringLiteral("code, pre { font-family: '%1'; font-size: %2px; } pre { line-height: 140%; margin: 0; } table { border-collapse: collapse; margin-top: %3px; margin-bottom: %3px; border-style: solid; border-color: %4; }"
                            "td, th { border: 1px solid %4; } th { background-color: %5; font-weight: 600; } hr { background-color: %4; }")
        .arg(m_codeFamily, px(0.9), px(0.9), css("line"), css("code"));
    doc->setDefaultStyleSheet(style);
    doc->setHtml(QStringLiteral("<body>") + m_result.html + QStringLiteral("</body>"));
    m_doc = std::move(doc);
    m_selection = QTextCursor();

    // Which line each block came from, the headings, and where code starts.
    m_codeStarts.clear();
    m_headings.clear();
    m_places.clear();
    bool before = false;
    for (QTextBlock b = m_doc->begin(); b.isValid(); b = b.next()) {
        int at = -1;
        for (auto it = b.begin(); !it.atEnd() && at < 0; ++it)
            for (const QString &n : it.fragment().charFormat().anchorNames()) {
                if (n.startsWith(QLatin1Char('@'))) at = n.mid(1).toInt();
                else if (!m_headings.contains(n)) m_headings.insert(n, b.blockNumber());
            }
        if (at >= 0) m_places.append({qreal(at), qreal(b.blockNumber())});   // y comes with the layout
        const bool code = b.blockFormat().nonBreakableLines();
        if (code && (!before || at >= 0)) m_codeStarts << b.blockNumber();
        before = code;
    }
    // Room around code; the box behind it is painted.
    QTextCursor c(m_doc.get());
    c.beginEditBlock();
    const qreal pad = qRound(m_fontSize * 0.9);
    QVector<QTextBlock> code;
    for (QTextBlock b = m_doc->begin(); b.isValid(); b = b.next()) {
        if (!b.blockFormat().nonBreakableLines()) continue;
        const bool first = m_codeStarts.contains(b.blockNumber());
        const QTextBlock n = b.next();
        const bool last = !n.isValid() || !n.blockFormat().nonBreakableLines() || m_codeStarts.contains(n.blockNumber());
        QTextBlockFormat bf;
        bf.setLeftMargin(b.blockFormat().leftMargin() + pad);
        bf.setRightMargin(pad);
        bf.setTopMargin(first ? pad : 0);
        bf.setBottomMargin(last ? pad * 2 : 0);
        bf.setProperty(kCode, true);
        c.setPosition(b.position());
        c.mergeBlockFormat(bf);
        code << b;
    }
    for (const QTextBlock &b : std::as_const(code)) {
        QTextBlockFormat bf;
        bf.setNonBreakableLines(false);
        c.setPosition(b.position());
        c.mergeBlockFormat(bf);
    }
    c.endEditBlock();
    colourCode();
    layOut();
    if (qAbs(line) < 0.01) setContentY(keep);
    else showLine(line);
    m_lastTook = int(took.elapsed());
    update();
}

void MarkdownView::colourCode()
{
    int budget = 3000;   // lines; past that code stays plain
    auto &repo = Highlighter::repository();
    for (int i = 0; i < m_codeStarts.size(); ++i) {
        QTextBlock b = m_doc->findBlockByNumber(m_codeStarts.at(i));
        QStringList lines;
        QVector<QTextBlock> blocks;
        for (; b.isValid() && isCode(b) && (blocks.isEmpty() || !m_codeStarts.contains(b.blockNumber())); b = b.next()) { lines << b.text(); blocks << b; }
        budget -= blocks.size();
        QString name;
        const int at = [&] { for (const Place &p : std::as_const(m_places)) if (int(p.y) == m_codeStarts.at(i)) return int(p.line); return -1; }();
        for (const Markdown::Code &c : std::as_const(m_result.codes)) if (at >= 0 && c.line == at) name = c.language;
        if (name.isEmpty() || budget < 0) continue;
        static const QHash<QString, QString> also = {{"sh", "Bash"}, {"shell", "Bash"}, {"console", "Bash"}, {"js", "JavaScript"}, {"ts", "TypeScript"}, {"py", "Python"},
                                                     {"c++", "C++"}, {"cpp", "C++"}, {"rs", "Rust"}, {"yml", "YAML"}, {"jsonc", "JSON"}, {"md", "Markdown"}};
        auto def = repo.definitionForName(also.value(name.toLower(), name));
        if (!def.isValid()) def = repo.definitionForFileName(QStringLiteral("x.") + name.toLower());
        if (!def.isValid()) continue;
        Document text;
        Highlighter hl(&text);
        hl.setDefinitionByName(def.name());
        text.setText(lines.join(QLatin1Char('\n')));
        if (!hl.advance(text.lineCount() - 1, 60)) continue;
        for (int l = 0; l < blocks.size() && l < text.lineCount(); ++l) {
            QVector<QTextLayout::FormatRange> formats = hl.formats(l);
            for (auto &r : formats) {
                const QColor c = TokyoTheme::color(TokyoTheme::Role(r.format.intProperty(TokyoTheme::RoleProperty)));
                r.format = QTextCharFormat();
                r.format.setForeground(c);
            }
            blocks[l].layout()->setFormats(formats);
        }
    }
}

// ---------- pictures ----------

QString MarkdownView::localPath(const QString &link) const
{
    QString path = link;
    if (path.startsWith(QLatin1String("file://"))) path = QUrl(path).toLocalFile();
    else {
        path = QUrl::fromPercentEncoding(path.section(QLatin1Char('#'), 0, 0).section(QLatin1Char('?'), 0, 0).toUtf8());
        if (path.startsWith(QLatin1Char('/')) && !m_root.isEmpty() && !QFileInfo(path).isFile()) path = m_root + path;   // as on GitHub
        else if (!path.startsWith(QLatin1Char('/'))) path = m_folder.isEmpty() ? QString() : m_folder + QLatin1Char('/') + path;
    }
    return path.isEmpty() ? QString() : QDir::cleanPath(path);
}

MarkdownView::Picture MarkdownView::picture(const Markdown::Image &i, qreal width)
{
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1;
    const bool web = i.source.contains(QLatin1String("://")) && !i.source.startsWith(QLatin1String("file://"));
    const QString path = web || i.source.startsWith(QLatin1String("data:")) ? QString() : localPath(i.source);
    const QFileInfo fi(path);
    const bool there = !path.isEmpty() && fi.isFile() && fi.size() < 128 * 1024 * 1024;   // not a pipe or a device
    const QString file = there ? path + QLatin1Char('|') + fi.lastModified().toString(Qt::ISODateWithMs) + QLatin1Char('|') + QString::number(fi.size()) : QString();
    const QString key = QStringLiteral("%1|%2|%3|%4|%5|%6|%7|%8").arg(there ? file : i.source, i.alt)
        .arg(i.width).arg(i.height).arg(i.percent).arg(qRound(width)).arg(dpr).arg(m_fontSize);
    if (const auto it = m_pictures.constFind(key); it != m_pictures.cend()) return it.value();
    Picture p;
    const auto fit = [&](QSizeF natural) {
        QSizeF s = natural;
        if (i.percent > 0) s = natural * (width * i.percent / 100 / qMax<qreal>(1, natural.width()));
        else if (i.width > 0 && i.height > 0) s = QSizeF(i.width, i.height);
        else if (i.width > 0) s = natural * (i.width / qMax<qreal>(1, natural.width()));
        else if (i.height > 0) s = natural * (i.height / qMax<qreal>(1, natural.height()));
        if (s.width() > width) s *= width / s.width();
        if (s.height() > 4000) s *= 4000 / s.height();
        return QSizeF(qMax(1, int(s.width() + 0.01)), qMax(1, qRound(s.height())));
    };
    if (there && fi.suffix().compare(QLatin1String("svg"), Qt::CaseInsensitive) == 0) {
        QSvgRenderer svg(ownPartsOnly(path));
        if (svg.isValid() && !svg.defaultSize().isEmpty()) {
            p.size = fit(svg.defaultSize());
            p.image = QImage((p.size * dpr).toSize(), QImage::Format_ARGB32_Premultiplied);
            p.image.fill(Qt::transparent);
            QPainter painter(&p.image);
            svg.render(&painter);
        }
    } else if (there) {
        // Read once, at the largest size it can be shown, and only made smaller while the page changes its width.
        const QString full = file + QLatin1Char('|') + QString::number(dpr);
        auto it = m_read.constFind(full);
        if (it == m_read.cend()) {
            QImageReader r(path);
            r.setAutoTransform(true);
            Picture whole;
            if (!r.format().startsWith("svg")) whole.image = r.read();   // a drawing under another name
            whole.size = whole.image.size();
            const int most = qRound(kPageWidth * dpr);
            if (whole.image.width() > most) whole.image = whole.image.scaledToWidth(most, Qt::SmoothTransformation);
            if (m_read.size() > 60) m_read.clear();
            it = m_read.insert(full, whole);
        }
        if (!it->image.isNull()) { p.image = it->image; p.size = fit(it->size); }
    }
    if (p.image.isNull()) {   // from the web, or not there: say what it is
        QString label = i.alt.simplified();
        if (label.isEmpty()) label = web ? QUrl(i.source).host() : i.source.section(QLatin1Char('/'), -1);
        if (!web) label += tr(" (not found)");
        QFont f;
        f.setFamily(m_family);
        f.setPixelSize(qRound(m_fontSize * 0.82));
        f.setWeight(QFont::Medium);
        const QFontMetricsF fm(f);
        label = fm.elidedText(label, Qt::ElideRight, qMax<qreal>(40, width - 40));
        p.size = QSizeF(qCeil(fm.horizontalAdvance(label)) + 24, qCeil(fm.height()) + 10);
        p.image = QImage((p.size * dpr).toSize(), QImage::Format_ARGB32_Premultiplied);
        p.image.fill(Qt::transparent);
        QPainter painter(&p.image);
        painter.scale(dpr, dpr);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF box(QPointF(0, 1), p.size - QSizeF(0, 2));
        QPainterPath shape;
        shape.addRoundedRect(box, box.height() / 2, box.height() / 2);
        painter.fillPath(shape, colour("code"));
        painter.setFont(f);
        painter.setPen(colour("dim"));
        painter.drawText(box, Qt::AlignCenter, label);
    }
    if (m_pictures.size() > 100) m_pictures.clear();
    m_pictures.insert(key, p);
    return p;
}

// The pictures in a frame (the page, a table's cell), each with the width there is for it.
void MarkdownView::findPictures(QTextFrame::iterator it, qreal width, QVector<Spot> *out)
{
    for (; !it.atEnd(); ++it) {
        if (auto *table = qobject_cast<QTextTable *>(it.currentFrame())) {
            const QVector<qreal> columns = columnWidths(table, width);
            for (int r = 0; r < table->rows(); ++r)
                for (int c = 0; c < table->columns(); ++c) {
                    const QTextTableCell cell = table->cellAt(r, c);
                    if (cell.row() != r || cell.column() != c) continue;   // part of one before
                    qreal room = 0;
                    for (int k = c; k < c + cell.columnSpan() && k < columns.size(); ++k) room += columns.at(k);
                    findPictures(cell.begin(), room, out);
                }
            continue;
        }
        if (it.currentFrame()) { findPictures(it.currentFrame()->begin(), width, out); continue; }
        const QTextBlock b = it.currentBlock();
        const QTextBlockFormat bf = b.blockFormat();
        const int indent = bf.indent() + (b.textList() ? b.textList()->format().indent() : 0);
        const qreal room = width - indent * m_doc->indentWidth() - bf.leftMargin() - bf.rightMargin();
        for (auto f = b.begin(); !f.atEnd(); ++f) {
            const QTextCharFormat cf = f.fragment().charFormat();
            if (!cf.isImageFormat()) continue;
            const QString name = cf.toImageFormat().name();
            const int image = name.mid(3).toInt();
            if (!name.startsWith(QLatin1String("md:")) || image < 0 || image >= m_result.images.size()) continue;
            for (int k = 0; k < f.fragment().length(); ++k) out->append({f.fragment().position() + k, image, qMax<qreal>(16, room)});
        }
    }
}

// How a table's width is shared: a column that needs less than an equal part gets what it needs, the others the rest.
QVector<qreal> MarkdownView::columnWidths(QTextTable *table, qreal width)
{
    const int n = table->columns();
    const QTextTableFormat tf = table->format();
    const qreal room = width - n * (2 * tf.cellPadding() + 2 * tf.border() + tf.cellSpacing()) - 2 * tf.border();
    const QFontMetricsF fm(m_doc->defaultFont());
    QVector<qreal> need(n, 0);
    for (int r = 0; r < table->rows(); ++r)
        for (int c = 0; c < n; ++c) {
            const QTextTableCell cell = table->cellAt(r, c);
            if (cell.row() != r || cell.column() != c || cell.columnSpan() > 1) continue;
            for (auto it = cell.begin(); !it.atEnd(); ++it) {
                if (it.currentFrame()) { need[c] = room; continue; }
                qreal w = fm.horizontalAdvance(it.currentBlock().text().left(400)) * 1.1;
                for (auto f = it.currentBlock().begin(); !f.atEnd(); ++f) {
                    const QString name = f.fragment().charFormat().toImageFormat().name();
                    const int image = name.startsWith(QLatin1String("md:")) ? name.mid(3).toInt() : -1;
                    if (image >= 0 && image < m_result.images.size()) w += picture(m_result.images.at(image), qMax<qreal>(16, room)).size.width();
                }
                need[c] = qMax(need[c], w);
            }
        }
    QVector<int> order(n);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return need.at(a) < need.at(b); });
    QVector<qreal> widths(n, 0);
    qreal left = qMax<qreal>(0, room);
    for (int i = 0; i < n; ++i) {
        const int c = order.at(i);
        widths[c] = qMin(need.at(c), left / (n - i));
        left -= widths.at(c);
    }
    return widths;
}

void MarkdownView::placePictures()
{
    if (m_result.images.isEmpty()) return;
    QVector<Spot> spots;
    findPictures(m_doc->rootFrame()->begin(), pageWidth(), &spots);
    QTextCursor c(m_doc.get());
    c.beginEditBlock();
    for (const Spot &s : std::as_const(spots)) {
        const Picture p = picture(m_result.images.at(s.image), s.width);
        m_doc->addResource(QTextDocument::ImageResource, QUrl(QStringLiteral("md:%1").arg(s.image)), p.image);
        c.setPosition(s.pos);
        c.setPosition(s.pos + 1, QTextCursor::KeepAnchor);
        QTextImageFormat f = c.charFormat().toImageFormat();
        f.setWidth(p.size.width());
        f.setHeight(p.size.height());
        c.setCharFormat(f);
        if (p.size.height() > m_fontSize * 3 && c.blockFormat().lineHeightType() != QTextBlockFormat::SingleHeight) {
            QTextBlockFormat bf;   // the space between lines of text is a share of their height: a lot, for a picture
            bf.setLineHeight(0, QTextBlockFormat::SingleHeight);
            c.mergeBlockFormat(bf);
        }
    }
    c.endEditBlock();
}

// ---------- layout and scrolling ----------

void MarkdownView::layOut()
{
    if (!m_doc || width() <= 0) return;
    placePictures();
    m_doc->setTextWidth(pageWidth());
    // From block numbers to heights.
    auto *l = m_doc->documentLayout();
    QVector<Place> places;
    QHash<int, qreal> tops;
    for (QTextBlock b = m_doc->begin(); b.isValid(); b = b.next())
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            bool found = false;
            for (const QString &n : it.fragment().charFormat().anchorNames())
                if (n.startsWith(QLatin1Char('@'))) {
                    const qreal y = l->blockBoundingRect(b).top();
                    const qreal line = n.mid(1).toInt();
                    // Only forwards: table cells and floats may be out of order.
                    if (places.isEmpty() || (line > places.last().line && y > places.last().y)) places.append({line, y});
                    if (isCode(b)) {   // code is line for line
                        int k = 0;
                        for (QTextBlock x = b.next(); x.isValid() && isCode(x) && !m_codeStarts.contains(x.blockNumber()); x = x.next())
                            places.append({line + ++k, l->blockBoundingRect(x).top()});
                    }
                    found = true;
                    break;
                }
            if (found) break;
        }
    m_places = places;
    emit contentHeightChanged();
    setContentY(m_y);
}

void MarkdownView::setContentY(qreal y)
{
    y = qBound<qreal>(0, y, qMax<qreal>(0, contentHeight() - height()));
    if (qFuzzyCompare(y + 1, m_y + 1)) return;
    m_y = y;
    emit contentYChanged();
    update();
}

void MarkdownView::scrollByHand(qreal y)
{
    const qreal before = m_y;
    setContentY(y);
    if (m_y != before) emit scrolledByHand(topLine());
}

qreal MarkdownView::topLine() const
{
    const qreal lines = m_text ? m_text->lineCount() : 1, end = m_doc ? m_doc->size().height() : 0;
    if (m_places.isEmpty() || m_y <= 0) return 0;
    const auto it = std::upper_bound(m_places.cbegin(), m_places.cend(), m_y, [](qreal y, const Place &p) { return y < p.y; });
    const Place a = it == m_places.cbegin() ? Place{0, 0} : *(it - 1);
    const Place b = it == m_places.cend() ? Place{lines, qMax(end, a.y + 1)} : *it;
    return a.line + (b.line - a.line) * qBound<qreal>(0, (m_y - a.y) / qMax<qreal>(1, b.y - a.y), 1);
}

void MarkdownView::showLine(qreal line)
{
    if (m_places.isEmpty()) return;
    const qreal lines = m_text ? m_text->lineCount() : 1, end = m_doc ? m_doc->size().height() : 0;
    const auto it = std::upper_bound(m_places.cbegin(), m_places.cend(), line, [](qreal l, const Place &p) { return l < p.line; });
    const Place a = it == m_places.cbegin() ? Place{0, 0} : *(it - 1);
    const Place b = it == m_places.cend() ? Place{qMax(lines, a.line + 1), end} : *it;
    setContentY(a.y + (b.y - a.y) * qBound<qreal>(0, (line - a.line) / qMax<qreal>(0.001, b.line - a.line), 1));
}

bool MarkdownView::showHeading(const QString &name)
{
    QString s = QUrl::fromPercentEncoding(name.toUtf8());
    if (!m_headings.contains(s)) s = s.toLower();
    if (!m_doc || !m_headings.contains(s)) return s == QLatin1String("top") ? (scrollByHand(0), true) : false;
    scrollByHand(m_doc->documentLayout()->blockBoundingRect(m_doc->findBlockByNumber(m_headings.value(s))).top());
    return true;
}

void MarkdownView::geometryChange(const QRectF &n, const QRectF &o)
{
    QQuickPaintedItem::geometryChange(n, o);
    if (!m_doc || n.size() == o.size()) return;
    if (n.width() == o.width()) { setContentY(m_y); return; }
    const qreal line = topLine();
    layOut();
    if (line > 0) showLine(line);
    update();
}

void MarkdownView::wheelEvent(QWheelEvent *e)
{
    if (e->modifiers() & Qt::ControlModifier) {
        if (e->angleDelta().y()) setFontSize(m_fontSize + (e->angleDelta().y() > 0 ? 1 : -1));
        e->accept();
        return;
    }
    const qreal dy = !e->pixelDelta().isNull() ? e->pixelDelta().y() * 2.4 : e->angleDelta().y() / 120.0 * m_fontSize * 1.6 * 5;
    scrollByHand(m_y - dy * m_scrollSpeed);
    e->accept();
}

// ---------- painting ----------

void MarkdownView::paint(QPainter *p)
{
    if (!m_doc) return;
    p->setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    const QPointF o = origin();
    p->translate(o);
    const QRectF clip(-o.x(), -o.y(), width(), height());
    auto *l = m_doc->documentLayout();
    const auto box = [p](const QRectF &r, qreal radius, const QColor &c) { QPainterPath path; path.addRoundedRect(r, radius, radius); p->fillPath(path, c); };

    // Behind the text: boxes for code, a bar beside quotes.
    const qreal pad = qRound(m_fontSize * 0.9);
    for (const int start : std::as_const(m_codeStarts)) {
        QTextBlock b = m_doc->findBlockByNumber(start), last = b;
        for (QTextBlock n = b.next(); n.isValid() && isCode(n) && !m_codeStarts.contains(n.blockNumber()); n = n.next()) last = n;
        const QRectF top = l->blockBoundingRect(b);
        if (top.top() - pad > clip.bottom()) break;
        const QRectF bottom = l->blockBoundingRect(last);
        const QTextLayout *tl = last.layout();
        const qreal low = bottom.top() + (tl->lineCount() ? tl->lineAt(tl->lineCount() - 1).rect().bottom() : m_fontSize);
        if (low + pad < clip.top()) continue;
        const qreal left = top.left() + (b.layout()->lineCount() ? b.layout()->lineAt(0).x() : 0) - pad;
        box(QRectF(left, top.top() - pad * 0.75, qMax<qreal>(40, pageWidth() - left), low - top.top() + pad * 1.5), 12, colour("code"));
    }
    QTextBlock b = m_doc->findBlock(qMax(0, l->hitTest(QPointF(0, clip.top()), Qt::FuzzyHit)));
    for (int back = 0; back < 3 && b.previous().isValid(); ++back) b = b.previous();
    for (; b.isValid(); b = b.next()) {
        const QRectF r = l->blockBoundingRect(b);
        if (r.top() > clip.bottom() + 200 && !QTextCursor(b).currentTable()) break;
        const auto depth = [&](const QTextBlock &x) {
            if (!x.isValid() || x.blockFormat().intProperty(QTextFormat::BlockQuoteLevel) == 0) return 0;
            return qMax(1, qRound((x.blockFormat().leftMargin() - (isCode(x) ? pad : 0)) / qRound(m_fontSize * 1.3)));
        };
        const int quote = depth(b), below = depth(b.next());
        for (int q = 0; q < quote; ++q) {
            const qreal low = q < below ? l->blockBoundingRect(b.next()).top() : r.bottom();
            box(QRectF(q * qRound(m_fontSize * 1.3) + 2, r.top(), 4, low - r.top()), 2, colour("accent"));
        }
        if (isCode(b)) continue;
        for (auto it = b.begin(); !it.atEnd(); ++it) {   // `code` in a sentence
            const QTextFragment f = it.fragment();
            const QStringList families = f.charFormat().fontFamilies().toStringList();
            if (families.isEmpty() || families.first() != m_codeFamily || f.charFormat().isImageFormat()) continue;
            const int from = f.position() - b.position(), to = from + f.length();
            for (int i = 0; i < b.layout()->lineCount(); ++i) {
                const QTextLine line = b.layout()->lineAt(i);
                const int a = qMax(from, line.textStart()), z = qMin(to, line.textStart() + line.textLength());
                if (a >= z) continue;
                const qreal x0 = line.cursorToX(a), x1 = line.cursorToX(z);
                const QFontMetricsF fm(f.charFormat().font());
                const qreal base = r.top() + line.y() + line.ascent();
                box(QRectF(r.left() + x0 - 3, base - fm.ascent() - 1, x1 - x0 + 6, fm.height() + 2), 5, colour("code"));
            }
        }
    }

    QAbstractTextDocumentLayout::PaintContext ctx;
    ctx.palette.setColor(QPalette::Text, colour("text"));
    ctx.clip = clip;
    if (m_selection.hasSelection()) {
        QAbstractTextDocumentLayout::Selection s;
        s.cursor = m_selection;
        s.format.setBackground(colour("selection"));
        ctx.selections.append(s);
    }
    p->setClipRect(clip);
    l->draw(p, ctx);
}

// ---------- mouse and keyboard ----------

void MarkdownView::mousePressEvent(QMouseEvent *e)
{
    forceActiveFocus(Qt::MouseFocusReason);
    m_pressPt = e->position();
    m_moved = false;
    m_selecting = m_doc != nullptr;
    if (!m_doc) return;
    const int at = m_doc->documentLayout()->hitTest(e->position() - origin(), Qt::FuzzyHit);
    if ((e->modifiers() & Qt::ShiftModifier) && !m_selection.isNull()) m_selection.setPosition(qMax(0, at), QTextCursor::KeepAnchor);
    else {
        m_selection = QTextCursor(m_doc.get());
        m_selection.setPosition(qMax(0, at));
    }
    update();
}

void MarkdownView::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_selecting || m_selection.isNull()) return;
    if (!m_moved && QLineF(e->position(), m_pressPt).length() < 5) return;
    m_moved = true;
    if (e->position().y() < 0 || e->position().y() > height()) scrollByHand(m_y + (e->position().y() < 0 ? e->position().y() : e->position().y() - height()) * 0.5);
    m_selection.setPosition(qMax(0, m_doc->documentLayout()->hitTest(e->position() - origin(), Qt::FuzzyHit)), QTextCursor::KeepAnchor);
    update();
}

void MarkdownView::mouseReleaseEvent(QMouseEvent *e)
{
    const bool click = m_selecting && !m_moved;
    m_selecting = false;
    if (m_selection.hasSelection() && QGuiApplication::clipboard()->supportsSelection()) QGuiApplication::clipboard()->setText(selectedText(), QClipboard::Selection);
    if (!click || !m_doc || m_selection.hasSelection()) return;
    const QString link = m_doc->documentLayout()->anchorAt(e->position() - origin());
    if (!link.isEmpty()) emit linkActivated(link);
}

void MarkdownView::mouseDoubleClickEvent(QMouseEvent *)
{
    if (m_selection.isNull()) return;
    m_selection.select(QTextCursor::WordUnderCursor);
    m_selecting = false;
    update();
}

void MarkdownView::hoverMoveEvent(QHoverEvent *e)
{
    const QString link = m_doc ? m_doc->documentLayout()->anchorAt(e->position() - origin()) : QString();
    if (link == m_hovered) return;
    m_hovered = link;
    m_hoverPt = e->position();
    setCursor(link.isEmpty() ? Qt::ArrowCursor : Qt::PointingHandCursor);
    emit hoveredLinkChanged();
}

void MarkdownView::hoverLeaveEvent(QHoverEvent *)
{
    if (m_hovered.isEmpty()) return;
    m_hovered.clear();
    emit hoveredLinkChanged();
}

void MarkdownView::keyPressEvent(QKeyEvent *e)
{
    const bool ctrl = e->modifiers() == Qt::ControlModifier;
    const qreal line = m_fontSize * 3;
    if (ctrl && e->key() == Qt::Key_C) { copy(); return; }
    if (ctrl && e->key() == Qt::Key_A && m_doc) {
        m_selection = QTextCursor(m_doc.get());
        m_selection.select(QTextCursor::Document);
        update();
        return;
    }
    if ((e->modifiers() & ~(Qt::ShiftModifier | Qt::KeypadModifier)) != Qt::NoModifier) { e->ignore(); return; }
    switch (e->key()) {
    case Qt::Key_Up: scrollByHand(m_y - line); return;
    case Qt::Key_Down: scrollByHand(m_y + line); return;
    case Qt::Key_PageUp: scrollByHand(m_y - height() * 0.9); return;
    case Qt::Key_PageDown: scrollByHand(m_y + height() * 0.9); return;
    case Qt::Key_Space: scrollByHand(m_y + height() * (e->modifiers() & Qt::ShiftModifier ? -0.9 : 0.9)); return;
    case Qt::Key_Home: scrollByHand(0); return;
    case Qt::Key_End: scrollByHand(contentHeight()); return;
    default: e->ignore();
    }
}

QString MarkdownView::selectedText() const
{
    QString s = m_selection.selectedText();
    s.replace(QChar::ParagraphSeparator, QLatin1Char('\n')).replace(QChar::LineSeparator, QLatin1Char('\n')).replace(QChar::Nbsp, QLatin1Char(' '));
    return s.remove(QChar::ObjectReplacementCharacter);
}

void MarkdownView::copy() const
{
    if (m_selection.hasSelection()) QGuiApplication::clipboard()->setText(selectedText());
}

QRectF MarkdownView::rectOf(const QString &text) const
{
    const QTextCursor c = m_doc ? m_doc->find(text) : QTextCursor();
    if (c.isNull()) return {};
    const QTextBlock b = m_doc->findBlock(c.selectionStart());
    const int a = c.selectionStart() - b.position(), z = c.selectionEnd() - b.position();
    const QTextLine l = b.layout()->lineForTextPosition(a);
    const QRectF r = m_doc->documentLayout()->blockBoundingRect(b);
    return QRectF(r.left() + l.cursorToX(a), r.top() + l.y(), l.cursorToX(z) - l.cursorToX(a), l.height()).translated(origin());
}

QVariantMap MarkdownView::resolve(const QString &link) const
{
    const auto is = [](const char *kind, const QString &target, int line = 0) {
        return QVariantMap{{QStringLiteral("kind"), QLatin1String(kind)}, {QStringLiteral("target"), target}, {QStringLiteral("line"), line}};
    };
    if (link.startsWith(QLatin1Char('#'))) return is("heading", link.mid(1));
    const QString scheme = QUrl(link).scheme().toLower();
    if (scheme == QLatin1String("http") || scheme == QLatin1String("https") || scheme == QLatin1String("mailto")) return is("url", link);
    if (!scheme.isEmpty() && scheme != QLatin1String("file")) return is("missing", link);
    const QString path = localPath(link);
    const QFileInfo fi(path);
    if (path.isEmpty() || !fi.exists()) return is("missing", link);
    if (fi.isDir()) return is("folder", path);
    if (!fi.isFile()) return is("missing", link);
    const QString mark = link.section(QLatin1Char('#'), 1);
    static const QRegularExpression lineMark(QStringLiteral("^L(\\d{1,7})"));
    return is("file", path, lineMark.match(mark).captured(1).toInt());
}

#include "moc_markdownview.cpp"
