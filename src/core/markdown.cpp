#include "markdown.h"
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
extern "C" {
#include "md4c.h"
}

namespace Markdown {
namespace {
struct Builder {
    const char *begin = nullptr;
    QVector<qsizetype> lineStarts;
    Result out;
    QHash<QString, int> slugs;
    QString html;
    int anchorAt = -1;       // where the open block's anchor goes, once its first text is seen
    QString heading;         // text of the open heading
    int headingAt = -1;
    int imageDepth = 0;
    QString alt;
    bool inCode = false, codeStarted = false;
    QVector<bool> tight;

    int lineOf(const char *p) const
    {
        const qsizetype o = p - begin;
        return int(std::upper_bound(lineStarts.cbegin(), lineStarts.cend(), o) - lineStarts.cbegin()) - 1;
    }
    void openBlock(const QString &tag)
    {
        html += tag;
        anchorAt = html.size();
    }
    // md4c hands over pieces of the text itself, so where a piece is says what line it's on.
    void seen(const char *p, MD_SIZE n)
    {
        if (anchorAt < 0 || n == 0 || p < begin || p >= begin + lineStarts.last()) return;
        const QString a = QStringLiteral("<a name=\"@%1\"></a>").arg(lineOf(p));
        html.insert(anchorAt, a);
        if (headingAt >= anchorAt) headingAt += a.size();
        anchorAt = -1;
    }
};

QString attribute(const MD_ATTRIBUTE &a) { return QString::fromUtf8(a.text, int(a.size)); }

// Attributes keep their entities (&amp;), which the HTML reader resolves; only quotes need care.
QString quoted(QString s) { return s.replace(QLatin1Char('"'), QLatin1String("&quot;")).replace(QLatin1Char('<'), QLatin1String("&lt;")); }

QString align(MD_ALIGN a)
{
    return a == MD_ALIGN_CENTER ? QStringLiteral(" align=\"center\"") : a == MD_ALIGN_RIGHT ? QStringLiteral(" align=\"right\"") : QString();
}

int enterBlock(MD_BLOCKTYPE type, void *detail, void *user)
{
    auto &b = *static_cast<Builder *>(user);
    switch (type) {
    case MD_BLOCK_DOC: break;
    case MD_BLOCK_QUOTE: b.html += QLatin1String("<blockquote>"); break;
    case MD_BLOCK_UL: b.html += QLatin1String("<ul>"); break;
    case MD_BLOCK_OL: b.html += QStringLiteral("<ol start=\"%1\">").arg(static_cast<MD_BLOCK_OL_DETAIL *>(detail)->start); break;
    case MD_BLOCK_LI: {
        const auto *d = static_cast<MD_BLOCK_LI_DETAIL *>(detail);
        b.openBlock(d->is_task ? (d->task_mark == ' ' ? QStringLiteral("<li class=\"unchecked\">") : QStringLiteral("<li class=\"checked\">")) : QStringLiteral("<li>"));
        break;
    }
    case MD_BLOCK_HR: b.html += QLatin1String("<hr>"); break;
    case MD_BLOCK_H:
        b.openBlock(QStringLiteral("<h%1>").arg(static_cast<MD_BLOCK_H_DETAIL *>(detail)->level));
        b.heading.clear();
        b.headingAt = b.html.size();
        break;
    case MD_BLOCK_CODE: {
        const auto *d = static_cast<MD_BLOCK_CODE_DETAIL *>(detail);
        b.out.codes.append({0, attribute(d->lang).section(QRegularExpression(QStringLiteral("[\\s{,:]")), 0, 0)});
        b.inCode = true;
        b.codeStarted = false;
        b.openBlock(QStringLiteral("<pre>"));
        break;
    }
    case MD_BLOCK_HTML: break;
    case MD_BLOCK_P: b.openBlock(QStringLiteral("<p>")); break;
    case MD_BLOCK_TABLE: b.html += QLatin1String("<table cellspacing=\"0\" cellpadding=\"7\" border=\"1\">"); break;
    case MD_BLOCK_THEAD: case MD_BLOCK_TBODY: break;
    case MD_BLOCK_TR: b.html += QLatin1String("<tr>"); break;
    case MD_BLOCK_TH: b.openBlock(QStringLiteral("<th%1>").arg(align(static_cast<MD_BLOCK_TD_DETAIL *>(detail)->align))); break;
    case MD_BLOCK_TD: b.openBlock(QStringLiteral("<td%1>").arg(align(static_cast<MD_BLOCK_TD_DETAIL *>(detail)->align))); break;
    }
    return 0;
}

int leaveBlock(MD_BLOCKTYPE type, void *detail, void *user)
{
    auto &b = *static_cast<Builder *>(user);
    switch (type) {
    case MD_BLOCK_DOC: break;
    case MD_BLOCK_QUOTE: b.html += QLatin1String("</blockquote>"); break;
    case MD_BLOCK_UL: b.html += QLatin1String("</ul>"); break;
    case MD_BLOCK_OL: b.html += QLatin1String("</ol>"); break;
    case MD_BLOCK_LI: b.html += QLatin1String("</li>"); break;
    case MD_BLOCK_HR: break;
    case MD_BLOCK_H: {
        QString s = slug(b.heading);
        const int n = b.slugs[s]++;
        if (n > 0) s += QStringLiteral("-%1").arg(n);
        b.html.insert(b.headingAt, QStringLiteral("<a name=\"%1\"></a>").arg(quoted(s)));
        b.headingAt = -1;
        b.html += QStringLiteral("</h%1>").arg(static_cast<MD_BLOCK_H_DETAIL *>(detail)->level);
        break;
    }
    case MD_BLOCK_CODE:
        if (b.html.endsWith(QLatin1Char('\n'))) b.html.chop(1);
        if (!b.codeStarted) b.html += QLatin1String("&nbsp;");
        b.inCode = false;
        b.html += QLatin1String("</pre>");
        break;
    case MD_BLOCK_HTML: b.html += QLatin1Char('\n'); break;
    case MD_BLOCK_P: b.html += QLatin1String("</p>"); break;
    case MD_BLOCK_TABLE: b.html += QLatin1String("</table>"); break;
    case MD_BLOCK_THEAD: case MD_BLOCK_TBODY: break;
    case MD_BLOCK_TR: b.html += QLatin1String("</tr>"); break;
    case MD_BLOCK_TH: b.html += QLatin1String("</th>"); break;
    case MD_BLOCK_TD: b.html += QLatin1String("</td>"); break;
    }
    b.anchorAt = -1;
    return 0;
}

int enterSpan(MD_SPANTYPE type, void *detail, void *user)
{
    auto &b = *static_cast<Builder *>(user);
    if (type == MD_SPAN_IMG) {
        if (b.imageDepth++ == 0) b.alt.clear();
        return 0;
    }
    if (b.imageDepth > 0) return 0;
    switch (type) {
    case MD_SPAN_EM: b.html += QLatin1String("<i>"); break;
    case MD_SPAN_STRONG: b.html += QLatin1String("<b>"); break;
    case MD_SPAN_A: b.html += QStringLiteral("<a href=\"%1\">").arg(quoted(attribute(static_cast<MD_SPAN_A_DETAIL *>(detail)->href))); break;
    case MD_SPAN_CODE: b.html += QLatin1String("<code>"); break;
    case MD_SPAN_DEL: b.html += QLatin1String("<s>"); break;
    default: break;
    }
    return 0;
}

int leaveSpan(MD_SPANTYPE type, void *detail, void *user)
{
    auto &b = *static_cast<Builder *>(user);
    if (type == MD_SPAN_IMG) {
        if (--b.imageDepth == 0)
            b.html += QStringLiteral("<img src=\"%1\" alt=\"%2\">").arg(quoted(attribute(static_cast<MD_SPAN_IMG_DETAIL *>(detail)->src)), quoted(b.alt));
        return 0;
    }
    if (b.imageDepth > 0) return 0;
    switch (type) {
    case MD_SPAN_EM: b.html += QLatin1String("</i>"); break;
    case MD_SPAN_STRONG: b.html += QLatin1String("</b>"); break;
    case MD_SPAN_A: b.html += QLatin1String("</a>"); break;
    case MD_SPAN_CODE: b.html += QLatin1String("</code>"); break;
    case MD_SPAN_DEL: b.html += QLatin1String("</s>"); break;
    default: break;
    }
    return 0;
}

int text(MD_TEXTTYPE type, const MD_CHAR *p, MD_SIZE n, void *user)
{
    auto &b = *static_cast<Builder *>(user);
    const QString s = QString::fromUtf8(p, int(n));
    if (b.imageDepth > 0) {
        b.alt += type == MD_TEXT_BR || type == MD_TEXT_SOFTBR ? QStringLiteral(" ") : type == MD_TEXT_ENTITY ? s : s.toHtmlEscaped();
        return 0;
    }
    if (b.inCode && !b.codeStarted) {
        b.out.codes.last().line = p >= b.begin && p < b.begin + b.lineStarts.last() ? b.lineOf(p) : -1;
        b.codeStarted = true;
    }
    b.seen(p, n);
    switch (type) {
    case MD_TEXT_NULLCHAR: b.html += QChar(0xFFFD); break;
    case MD_TEXT_BR: b.html += QLatin1String("<br>"); break;
    case MD_TEXT_SOFTBR: b.html += QLatin1Char('\n'); break;
    case MD_TEXT_HTML: b.html += s; break;
    case MD_TEXT_ENTITY: b.html += s; break;
    default: b.html += s.toHtmlEscaped(); break;
    }
    if (b.headingAt >= 0 && type != MD_TEXT_HTML) b.heading += s;
    return 0;
}

QString plain(QString s)
{
    s.replace(QLatin1String("&quot;"), QLatin1String("\"")).replace(QLatin1String("&lt;"), QLatin1String("<")).replace(QLatin1String("&gt;"), QLatin1String(">"));
    return s.replace(QLatin1String("&nbsp;"), QLatin1String(" ")).replace(QLatin1String("&amp;"), QLatin1String("&"));
}

// One tag as it stands in the text.
struct Tag {
    QString name;                       // lower case
    bool closing = false;
    QHash<QString, QString> attributes; // names in lower case, values as written
    qsizetype end = 0;                  // after the '>'
};

// Reads the tag that starts at `at`. False if that '<' doesn't start one.
bool readTag(const QString &s, qsizetype at, Tag *t)
{
    qsizetype i = at + 1;
    const auto more = [&] { return i < s.size(); };
    if (more() && s.at(i) == QLatin1Char('/')) { t->closing = true; ++i; }
    const qsizetype name = i;
    while (more() && s.at(i).unicode() < 128 && (s.at(i).isLetterOrNumber() || (i > name && s.at(i) == QLatin1Char('-')))) ++i;
    if (i == name || !s.at(name).isLetter()) return false;
    t->name = s.mid(name, i - name).toLower();
    while (more()) {
        const QChar c = s.at(i);
        if (c == QLatin1Char('>')) { t->end = i + 1; return true; }
        if (c == QLatin1Char('<')) return false;   // never closed
        if (c.isSpace() || c == QLatin1Char('/') || c == QLatin1Char('"') || c == QLatin1Char('\'') || c == QLatin1Char('=')) { ++i; continue; }
        const qsizetype from = i;
        while (more() && !s.at(i).isSpace() && !QStringLiteral("=/<>\"'").contains(s.at(i))) ++i;
        const QString key = s.mid(from, i - from).toLower();
        qsizetype v = i;
        while (v < s.size() && s.at(v).isSpace()) ++v;
        QString value;
        if (v < s.size() && s.at(v) == QLatin1Char('=')) {
            for (++v; v < s.size() && s.at(v).isSpace(); ++v) {}
            if (v < s.size() && (s.at(v) == QLatin1Char('"') || s.at(v) == QLatin1Char('\''))) {
                const qsizetype close = s.indexOf(s.at(v), v + 1);
                if (close < 0) return false;
                value = s.mid(v + 1, close - v - 1);
                i = close + 1;
            } else {
                i = v;
                while (more() && !s.at(i).isSpace() && s.at(i) != QLatin1Char('>')) ++i;
                value = s.mid(v, i - v);
            }
        }
        if (t->attributes.size() < 50 && !t->attributes.contains(key)) t->attributes.insert(key, value);
    }
    return false;
}

// Writes the HTML anew from the tags and attributes known here, the file's own among them. So nothing in a file
// can make QTextDocument load something, and nothing is nested deeper than it copes with.
QString finish(const QString &in, Result &out)
{
    static const QHash<QString, QString> known = [] {   // name -> what it becomes
        QHash<QString, QString> h;
        for (const char *n : {"p", "div", "span", "h1", "h2", "h3", "h4", "h5", "h6", "a", "b", "i", "u", "s", "code", "pre", "ul", "ol", "li", "dl", "dt", "dd",
                              "blockquote", "table", "tr", "td", "th", "sub", "sup", "small", "big"}) h.insert(QLatin1String(n), QLatin1String(n));
        h.insert(QStringLiteral("strong"), QStringLiteral("b"));
        h.insert(QStringLiteral("em"), QStringLiteral("i"));
        h.insert(QStringLiteral("cite"), QStringLiteral("i"));
        h.insert(QStringLiteral("ins"), QStringLiteral("u"));
        h.insert(QStringLiteral("del"), QStringLiteral("s"));
        h.insert(QStringLiteral("strike"), QStringLiteral("s"));
        h.insert(QStringLiteral("kbd"), QStringLiteral("code"));
        h.insert(QStringLiteral("samp"), QStringLiteral("code"));
        h.insert(QStringLiteral("tt"), QStringLiteral("code"));
        h.insert(QStringLiteral("center"), QStringLiteral("div"));
        h.insert(QStringLiteral("summary"), QStringLiteral("p"));
        h.insert(QStringLiteral("caption"), QStringLiteral("p"));
        h.insert(QStringLiteral("section"), QStringLiteral("div"));
        h.insert(QStringLiteral("header"), QStringLiteral("div"));
        h.insert(QStringLiteral("footer"), QStringLiteral("div"));
        return h;
    }();
    static const QSet<QString> hidden = {QStringLiteral("style"), QStringLiteral("script"), QStringLiteral("title"), QStringLiteral("template"), QStringLiteral("iframe"),
                                         QStringLiteral("svg"), QStringLiteral("object"), QStringLiteral("noscript"), QStringLiteral("textarea"), QStringLiteral("select")};
    static const QRegularExpression number(QStringLiteral("^\\d{1,5}"));
    struct Open { QString name; bool written; };
    QVector<Open> open;
    int blocks = 0, tables = 0, inlines = 0;
    // Which limit a tag counts towards; the ones HTML closes by itself have none.
    const auto counter = [&](const QString &n) -> int * {
        if (n == QLatin1String("table")) return &tables;
        if (n == QLatin1String("ul") || n == QLatin1String("ol") || n == QLatin1String("dl") || n == QLatin1String("blockquote") || n == QLatin1String("div")) return &blocks;
        static const QSet<QString> loose = {QStringLiteral("p"), QStringLiteral("li"), QStringLiteral("tr"), QStringLiteral("td"), QStringLiteral("th"), QStringLiteral("dt"), QStringLiteral("dd")};
        return loose.contains(n) ? nullptr : &inlines;
    };
    const auto limit = [&](const int *c) { return c == &tables ? 3 : c == &blocks ? 24 : 40; };
    QHash<QString, int> openNow;   // by name, so that a stray closing tag is known at once
    int skipped = 0;               // rows and cells of tables that were left out
    QString s;
    s.reserve(in.size() + in.size() / 8);
    qsizetype at = 0;
    while (at < in.size()) {
        const qsizetype lt = in.indexOf(QLatin1Char('<'), at);
        if (lt < 0) break;
        s += QStringView(in).mid(at, lt - at);
        if (QStringView(in).mid(lt, 4) == QLatin1String("<!--")) {
            const qsizetype end = in.indexOf(QLatin1String("-->"), lt + 4);
            at = end < 0 ? in.size() : end + 3;
            continue;
        }
        Tag t;
        if (!readTag(in, lt, &t)) { s += QLatin1String("&lt;"); at = lt + 1; continue; }
        at = t.end;
        if (hidden.contains(t.name)) {
            if (t.closing) continue;
            const qsizetype end = in.indexOf(QLatin1String("</") + t.name, at, Qt::CaseInsensitive);
            at = end < 0 ? in.size() : end;
            continue;
        }
        if (t.name == QLatin1String("br")) { s += QLatin1String("<br>"); continue; }
        if (t.name == QLatin1String("hr")) { s += QLatin1String("<hr>"); continue; }
        if (t.name == QLatin1String("img")) {
            Image i;
            i.source = plain(t.attributes.value(QStringLiteral("src")));
            i.alt = plain(t.attributes.value(QStringLiteral("alt")));
            const QString w = t.attributes.value(QStringLiteral("width")).trimmed(), h = t.attributes.value(QStringLiteral("height")).trimmed();
            const int wn = number.match(w).captured().toInt(), hn = number.match(h).captured().toInt();
            if (w.endsWith(QLatin1Char('%'))) i.percent = wn > 0 ? qMin(wn, 100) : 0;
            else i.width = wn;
            if (!h.endsWith(QLatin1Char('%'))) i.height = hn;
            s += QStringLiteral("<img src=\"md:%1\">").arg(out.images.size());
            out.images.append(i);
            continue;
        }
        const QString n = known.value(t.name);
        if (n.isEmpty()) continue;
        int *count = counter(n);
        const bool cell = n == QLatin1String("tr") || n == QLatin1String("td") || n == QLatin1String("th");
        if (t.closing) {
            if (openNow.value(n) == 0) continue;
            for (qsizetype k = open.size() - 1; k >= 0; --k) {
                if (open.at(k).name != n) continue;
                --openNow[n];
                if (open.at(k).written) {
                    if (count) --*count;
                    if (t.name == QLatin1String("summary")) s += QLatin1String("</b>");
                    s += QLatin1String("</") + n + QLatin1Char('>');
                } else if (n == QLatin1String("table")) --skipped;
                open.removeAt(k);
                break;
            }
            continue;
        }
        const bool written = (!count || *count < limit(count)) && !(cell && (skipped > 0 || tables == 0));
        if (!count) {   // closed by the next one of its kind, so only one is kept track of at a time
            if (openNow.value(n) < 60) { open.append({n, written}); ++openNow[n]; }
        } else {
            open.append({n, written});
            ++openNow[n];
        }
        if (!written) { if (n == QLatin1String("table")) ++skipped; continue; }
        if (count) ++*count;
        s += QLatin1Char('<') + n;
        const auto attribute = [&](const char *a) { return t.attributes.value(QLatin1String(a)); };
        const QString align = t.name == QLatin1String("center") ? QStringLiteral("center") : attribute("align").trimmed().toLower();
        if (align == QLatin1String("center") || align == QLatin1String("right") || align == QLatin1String("left")) s += QLatin1String(" align=\"") + align + QLatin1Char('"');
        if (n == QLatin1String("a")) {
            if (t.attributes.contains(QStringLiteral("href"))) s += QLatin1String(" href=\"") + quoted(attribute("href")) + QLatin1Char('"');
            const QString id = t.attributes.contains(QStringLiteral("name")) ? attribute("name") : attribute("id");
            if (!id.isEmpty()) s += QLatin1String(" name=\"") + quoted(id) + QLatin1Char('"');
        } else if (n == QLatin1String("li")) {
            const QString c = attribute("class");
            if (c == QLatin1String("checked") || c == QLatin1String("unchecked")) s += QLatin1String(" class=\"") + c + QLatin1Char('"');
        } else if (n == QLatin1String("ol")) {
            const QString start = number.match(attribute("start")).captured();
            if (!start.isEmpty()) s += QLatin1String(" start=\"") + start + QLatin1Char('"');
        } else if (n == QLatin1String("table")) {
            s += QLatin1String(" cellspacing=\"0\" cellpadding=\"7\" border=\"1\"");
        } else if (cell) {
            for (const char *span : {"colspan", "rowspan"}) {
                const int k = qBound(1, number.match(attribute(span)).captured().toInt(), 50);
                if (k > 1) s += QStringLiteral(" %1=\"%2\"").arg(QLatin1String(span)).arg(k);
            }
        }
        s += QLatin1Char('>');
        if (n != QLatin1String("a") && !attribute("id").isEmpty()) s += QLatin1String("<a name=\"") + quoted(attribute("id")) + QLatin1String("\"></a>");
        if (t.name == QLatin1String("summary")) s += QLatin1String("<b>▾ ");
    }
    if (at < in.size()) s += QStringView(in).mid(at);
    return s;
}

// The settings a file may start with: "key: value" lines between two rules.
qsizetype frontMatter(const QByteArray &text)
{
    if (!text.startsWith("---\n")) return 0;
    const qsizetype end = text.indexOf("\n---\n", 3);
    if (end <= 3) return 0;
    static const QRegularExpression setting(QStringLiteral("^(?:[\\w.-]+\\s*:.*|\\s+.*|- .*|#.*|)$"));
    bool any = false;
    for (const QByteArray &l : text.mid(4, end - 4).split('\n')) {
        const QString line = QString::fromUtf8(l);
        if (!setting.match(line).hasMatch()) return 0;
        any = any || (line.contains(QLatin1Char(':')) && !line.startsWith(QLatin1Char('#')));
    }
    return any ? end + 4 : 0;
}
}

QString slug(const QString &heading)
{
    QString s;
    for (const QChar c : heading.trimmed().toLower())
        if (c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_')) s += c;
        else if (c == QLatin1Char(' ')) s += QLatin1Char('-');
    return s;
}

Result toHtml(const QString &source)
{
    QByteArray utf8 = source.toUtf8();
    // Those aren't for reading. Blanks keep the lines where they are.
    for (qsizetype i = 0, end = frontMatter(utf8); i < end; ++i) if (utf8.at(i) != '\n') utf8[i] = ' ';
    Builder b;
    b.begin = utf8.constData();
    b.lineStarts << 0;
    for (qsizetype i = 0; i < utf8.size(); ++i) if (utf8.at(i) == '\n') b.lineStarts << i + 1;
    b.lineStarts << utf8.size() + 1;
    MD_PARSER parser{};
    parser.flags = MD_DIALECT_GITHUB;
    parser.enter_block = enterBlock;
    parser.leave_block = leaveBlock;
    parser.enter_span = enterSpan;
    parser.leave_span = leaveSpan;
    parser.text = text;
    md_parse(utf8.constData(), MD_SIZE(utf8.size()), &parser, &b);
    b.out.html = finish(b.html, b.out);
    return b.out;
}
}
