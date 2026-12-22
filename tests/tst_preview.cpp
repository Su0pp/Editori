#include <QtTest>
#include "colorliterals.h"
#include "codeview.h"
#include "document.h"
#include "highlighter.h"
#include "markdown.h"
#include "markdownview.h"
#include <QClipboard>
#include <QGuiApplication>
#include <QPainter>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <sys/stat.h>

static void put(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(text);
}
static QStringList found(const QString &line, const QString &language)
{
    QStringList l;
    for (const auto &c : ColorLiterals::find(line, language)) l << line.mid(c.start, c.length) + " = " + c.color.name(QColor::HexArgb);
    return l;
}

class TstPreview : public QObject {
    Q_OBJECT
private slots:
    // ----- colours -----
    void findsColors_data() {
        QTest::addColumn<QString>("line");
        QTest::addColumn<QString>("language");
        QTest::addColumn<QStringList>("colors");
        const auto row = [](const char *n, const QString &line, const char *lang, const QStringList &c) { QTest::newRow(n) << line << QString(lang) << c; };
        row("css hex", "a { color: #7aa2f7; border: 1px solid #FFF; }", "CSS", {"#7aa2f7 = #ff7aa2f7", "#FFF = #ffffffff"});
        row("css alpha is last", "color: #7aa2f780;", "CSS", {"#7aa2f780 = #807aa2f7"});
        row("css selector", "#fade { top: 0 }", "CSS", {});
        row("css selectors", "#add, #bad.x {", "CSS", {});
        row("css functions", "background: rgb(1, 2, 3) rgba(255 0 0 / 50%) hsla(120, 100%, 50%, 1);", "SCSS", {"rgb(1, 2, 3) = #ff010203", "rgba(255 0 0 / 50%) = #80ff0000", "hsla(120, 100%, 50%, 1) = #ff00ff00"});
        row("css names", "color: red; content: blue; background-color: teal", "CSS", {"red = #ffff0000", "teal = #ff008080"});
        row("css gradient line", "  #ff0000 0%,", "CSS", {"#ff0000 = #ffff0000"});
        row("qml alpha is first", "color: \"#807aa2f7\"", "QML", {"#807aa2f7 = #807aa2f7"});
        row("qml", "color: Qt.rgba(1, 0.5, 0, 0.5); border.color: \"red\"; text: \"tan\"", "QML", {"Qt.rgba(1, 0.5, 0, 0.5) = #80ff8000", "red = #ffff0000"});
        row("c++", "QColor c(1,2,3); auto d = QColor(26, 27, 38); f(\"#1a1b26\")", "C++", {"QColor(26, 27, 38) = #ff1a1b26", "#1a1b26 = #ff1a1b26"});
        row("hyprland", "col.active_border = rgba(33ccffee) rgb(00ff99) 45deg", "", {"rgba(33ccffee) = #ee33ccff", "rgb(00ff99) = #ff00ff99"});
        row("config", "background #1a1b26", "", {"#1a1b26 = #ff1a1b26"});
        row("issues", "fixes #123, #123456 and #1234", "Markdown", {});
        row("include", "#include <add>", "C++", {});
        row("heading", "#add", "Markdown", {});
        row("address", "https://x.y/#abcdef &#123456;", "HTML", {});
        row("json", "\"accent\": \"#abc\"", "JSON", {"#abc = #ffaabbcc"});
        row("url", "background: url(images/gold.png) url(#abc) url(\"tan.png\") red;", "CSS", {"red = #ffff0000"});
        row("svg url", "fill: url(#fade);", "CSS", {});
        row("hover selector", "a:hover #add,", "CSS", {});
        row("selector list", "div #add,", "CSS", {});
        row("tight", "a{color:#abc}", "CSS", {"#abc = #ffaabbcc"});
        row("jquery", "$('#add').x(document.querySelector(\"#fade\"))", "JavaScript", {});
        row("anchor", "<a href=\"#cafe\"> <b style=\"color:#cafe\">", "HTML", {});
        row("fractions", "rgb(0.2, 0.4, 0.6)", "R Script", {});
        row("too big", "rgb(300, 0, 0) hsl(10, 200%, 0%)", "CSS", {});
    }
    void findsColors() {
        QFETCH(QString, line);
        QFETCH(QString, language);
        QTEST(found(line, language), "colors");
    }
    void writesThemTheSameWay_data() {
        QTest::addColumn<QString>("was");
        QTest::addColumn<QString>("language");
        QTest::addColumn<QString>("solid");
        QTest::addColumn<QString>("half");
        const auto row = [](const char *was, const char *lang, const char *solid, const char *half) { QTest::newRow(was) << QString(was) << QString(lang) << QString(solid) << QString(half); };
        row(": #7aa2f7", "CSS", ": #0a14c8", ": #0a14c880");
        row(": #ABC", "CSS", ": #0A14C8", ": #0A14C880");
        row(": \"#807aa2f7\"", "QML", ": \"#ff0a14c8\"", ": \"#800a14c8\"");
        row(": rgb(1, 2, 3)", "CSS", ": rgb(10, 20, 200)", ": rgba(10, 20, 200, 0.5)");
        row(": rgba(1, 2, 3, 0.1)", "CSS", ": rgba(10, 20, 200, 1)", ": rgba(10, 20, 200, 0.5)");
        row(": rgb(1 2 3)", "CSS", ": rgb(10 20 200)", ": rgb(10 20 200 / 0.5)");
        row(": hsl(1, 2%, 3%)", "CSS", ": hsl(237, 90%, 41%)", ": hsla(237, 90%, 41%, 0.5)");
        row("= rgb(00ff99)", "", "= rgb(0a14c8)", "= rgba(0a14c880)");
        row("= rgba(00ff99ff)", "", "= rgba(0a14c8ff)", "= rgba(0a14c880)");
        row("Qt.rgba(1, 1, 1, 1)", "QML", "Qt.rgba(0.039, 0.078, 0.784, 1)", "Qt.rgba(0.039, 0.078, 0.784, 0.5)");
        row("QColor(1, 2, 3)", "C++", "QColor(10, 20, 200)", "QColor(10, 20, 200, 128)");
        row("color: red;", "CSS", "color: #0a14c8;", "color: #0a14c880;");
    }
    void writesThemTheSameWay() {
        QFETCH(QString, was);
        QFETCH(QString, language);
        const auto l = ColorLiterals::find(was, language);
        QCOMPARE(l.size(), 1);
        const auto with = [&](const QColor &c) { QString s = was; return s.replace(l.first().start, l.first().length, ColorLiterals::write(was, l.first(), c)); };
        QTEST(with(QColor(10, 20, 200)), "solid");
        QTEST(with(QColor(10, 20, 200, 128)), "half");
        // and what is written is read back as (nearly) the same colour
        for (const QColor &c : {QColor(10, 20, 200), QColor(10, 20, 200, 128)}) {
            const auto again = ColorLiterals::find(with(c), language);
            QCOMPARE(again.size(), 1);
            QVERIFY(qAbs(again.first().color.blue() - 200) < 4 && qAbs(again.first().color.alpha() - c.alpha()) < 3);
        }
    }
    void swatchInTheEditor() {
        Document d;
        Highlighter hl(&d);
        hl.setDefinitionByName("CSS");
        d.setText("a { color: #ff0000; }\n#00ff00;\nplain");
        QQuickWindow w;
        w.resize(600, 200);
        CodeView v(w.contentItem());
        v.setSize(QSizeF(600, 200));
        v.setDocumentObject(&d);
        v.setHighlighterObject(&hl);
        w.show();
        v.forceActiveFocus();
        const qreal without = v.rectAt(0, 12).x();
        const qreal width = v.rectAt(0, 0).width();
        v.setSwatches(true);
        const qreal with = v.rectAt(0, 11).x();
        QVERIFY(with > without - width + 5);     // the text made room
        QCOMPARE(v.rectAt(2, 3).x(), v.rectAt(2, 0).x() + (v.rectAt(2, 1).x() - v.rectAt(2, 0).x()) * 3);
        QSignalSpy clicked(&v, &CodeView::swatchClicked);
        const QPoint at(int(with - 8), int(v.rectAt(0, 0).center().y()));
        QTest::mouseClick(&w, Qt::LeftButton, Qt::NoModifier, at);
        QCOMPARE(clicked.size(), 1);
        QCOMPARE(clicked.first().at(1).value<QColor>(), QColor("#ff0000"));
        QImage img(600, 200, QImage::Format_RGB32);
        QPainter p(&img);
        v.paint(&p);
        p.end();
        QCOMPARE(img.pixelColor(at), QColor("#ff0000"));
        const auto place = clicked.first().at(0).toMap();
        QCOMPARE(v.colorText(place, QColor("#0000ff")), QString("#0000ff"));
        QVERIFY(v.setColorAt(place, QColor("#0000ff")));
        QCOMPARE(d.line(0), QString("a { color: #0000ff; }"));
        QVERIFY(!v.setColorAt(place, QColor("#00ff00")));   // no longer what was clicked
        d.undo();
        QCOMPARE(d.line(0), QString("a { color: #ff0000; }"));
        QTest::mouseClick(&w, Qt::LeftButton, Qt::NoModifier, v.rectAt(0, 13).center().toPoint());   // beside it: an ordinary click
        QCOMPARE(clicked.size(), 1);
        QCOMPARE(d.primary().pos.line, 0);
    }

    // ----- Markdown -----
    void slugs() {
        QCOMPARE(Markdown::slug("Building from source"), QString("building-from-source"));
        QCOMPARE(Markdown::slug("What's new? (v1.5)"), QString("whats-new-v15"));
        QCOMPARE(Markdown::slug(QString::fromUtf8("Äiti & co")), QString::fromUtf8("äiti--co"));
    }
    void convertsMarkdown() {
        const auto html = [](const QString &s) { return Markdown::toHtml(s).html; };
        QCOMPARE(html("a <b> *c*"), QString("<p><a name=\"@0\"></a>a <b> <i>c</i></p>"));
        QVERIFY(html("x\n\n## Two\n\n## Two").contains("name=\"two\""));
        QVERIFY(html("x\n\n## Two\n\n## Two").contains("name=\"two-1\""));
        QVERIFY(html("x\n\n## Two").contains("name=\"@2\""));
        QVERIFY(html("---\na: b\n---\ntext").contains("<a name=\"@3\"></a>text"));
        QVERIFY(!html("---\na: b\n---\ntext").contains("a: b"));
        QCOMPARE(html("<script>evil()</script>\n\n<style>p{}</style>\n\n<!-- no\n\nno -->").trimmed(), QString());
        QVERIFY(html("`<script>` & x").contains("<code>&lt;script&gt;</code> &amp; x"));
        const auto r = Markdown::toHtml("![a \"b\"](x%20y.png) <img src='z.png' width=\"49%\" alt=\"&lt;q&gt;\"> <img width=40 height=\"20px\" src=w.svg>\n\n```c++ x\na\n```\n");
        QCOMPARE(r.images.size(), 3);
        QCOMPARE(r.images.at(0).source, QString("x%20y.png"));
        QCOMPARE(r.images.at(0).alt, QString("a \"b\""));
        QCOMPARE(r.images.at(1).percent, 49);
        QCOMPARE(r.images.at(1).alt, QString("<q>"));
        QCOMPARE(r.images.at(2).width, 40);
        QCOMPARE(r.images.at(2).height, 20);
        QCOMPARE(r.codes.size(), 1);
        QCOMPARE(r.codes.first().line, 3);
        QCOMPARE(r.codes.first().language, QString("c++"));
        for (const char *odd : {"", "\n", "<", "<a", "<img", "![", "```", "|a|\n|-|", "[x](<y>)", "\xEF\xBF\xBD", "<!--", "<style>", "> > > -", "1. - * +"}) Markdown::toHtml(odd);
        Markdown::toHtml(QString(QChar(0)) + "x");
    }
    void longFilesStayQuick() {
        QString prose, table("| a | b |\n|---|---|\n");
        for (int i = 0; i < 4000; ++i) prose += QString("Some *words* and `code` in [line](x) %1.\n%2").arg(i).arg(i % 4 ? "" : "\n");
        for (int i = 0; i < 5000; ++i) table += QString("| cell %1 | other `x` |\n").arg(i);
        QElapsedTimer t;
        t.start();
        Markdown::toHtml(prose);
        Markdown::toHtml(table);
        QVERIFY2(t.elapsed() < 1500, qPrintable(QString::number(t.elapsed())));
    }
    void deepNestingIsCut_data() {
        QTest::addColumn<QString>("text");
        QTest::newRow("tables") << QString("<table><tr><td>").repeated(3000);
        QTest::newRow("lists") << QString("- ").repeated(3000) + "x";
        QTest::newRow("quotes") << QString(">").repeated(5000) + "x";
        QTest::newRow("divs") << QString("<div>").repeated(50000);
        QTest::newRow("bold") << QString("<b>").repeated(20000) + "x";
        QTest::newRow("list items") << QString("<li>").repeated(3000) + "x";
        QTest::newRow("open") << QString("<a href=\"").repeated(20000);
        QTest::newRow("less than") << QString("<").repeated(50000);
    }
    void deepNestingIsCut() {
        QFETCH(QString, text);
        Document d;
        d.setText(text);
        MarkdownView v;
        v.setSize(QSizeF(500, 400));
        v.setActive(true);
        QElapsedTimer t;
        t.start();
        v.setDocumentObject(&d);
        QImage img(500, 400, QImage::Format_RGB32);
        QPainter p(&img);
        v.paint(&p);
        QVERIFY2(t.elapsed() < 3000, qPrintable(QString::number(t.elapsed())));
    }
    void nothingIsLoadedBehindOurBack() {
        QTemporaryDir dir;
        QCOMPARE(::mkfifo(dir.filePath("pipe.png").toLocal8Bit().constData(), 0600), 0);
        put(dir.filePath("a.svg"), "<svg xmlns='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' width='40' height='40'><rect width='40' height='40' fill='#f00'/>"
                                    "<image width='9' height='9' xlink:href='pipe.png'/><image width='9' height='9' href=\"&#112;ipe.png\"/></svg>");
        Document d;
        const QByteArray inner = "<svg xmlns='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' width='9' height='9'><image width='9' height='9' xlink:href='" + dir.filePath("pipe.png").toUtf8() + "'/></svg>";
        put(dir.filePath("b.png"), inner);   // a drawing under another name
        put(dir.filePath("c.svg"), "<svg xmlns='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' width='9' height='9'><image width='9' height='9' xlink:href='data:image/png;base64," + inner.toBase64() + "'/></svg>");
        put(dir.filePath("d.svg"), "<!DOCTYPE svg [<!ENTITY e \"<image width='9' height='9' xlink:hre&#102;='pipe.png'/>\">]><svg xmlns='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' width='9' height='9'>&e;</svg>");
        d.setText("<p style=\"background-image: url(file:///dev/zero)\">\n<table background=\"/dev/zero\"><tr><td>x</td></tr></table>\n<img src=\"/dev/zero\" alt=it's>\n< img src=\"/dev/zero\">\n\n"
                  "![x](pipe.png) ![y](a.svg) ![b](b.png) ![c](c.svg) ![d](d.svg)\n\n<p " + QString("x").repeated(400000) + ">\n<img src='/dev/zero'>\n<link rel=stylesheet href='file:///dev/zero'>");
        MarkdownView v;
        v.setSize(QSizeF(500, 400));
        v.setFolder(dir.path());
        v.setActive(true);
        v.setDocumentObject(&d);
        QImage img(500, 400, QImage::Format_RGB32);
        img.fill(Qt::black);
        QPainter p(&img);
        v.paint(&p);
        p.end();
        bool red = false;   // the drawing itself is there
        for (int y = 0; y < 400 && !red; ++y) for (int x = 0; x < 500 && !red; ++x) red = img.pixelColor(x, y) == QColor("#ff0000");
        QVERIFY(red);
    }
    void aVeryLongFileFollowsWhenSaved() {
        QString text;
        for (int i = 0; i < 9000; ++i) text += QString("Some *words* and `code` in [line](x) %1.\n\n").arg(i);
        Document d;
        d.setText(text);
        MarkdownView v;
        v.setSize(QSizeF(500, 400));
        v.setActive(true);
        QElapsedTimer t;
        t.start();
        v.setDocumentObject(&d);
        if (t.elapsed() < 600) QSKIP("This machine lays it out too quickly");
        const qreal before = v.contentHeight();
        d.setCursors({Cursor{}});
        d.type("# New\n\n");
        QTest::qWait(1800);
        QCOMPARE(v.contentHeight(), before);
        d.markSaved();
        QTRY_VERIFY_WITH_TIMEOUT(v.contentHeight() > before, 10000);
    }
    void rulesAreNotSettings() {
        QVERIFY(Markdown::toHtml("---\nJust some text here\n\n---\nmore").html.contains("Just some text"));
        QVERIFY(!Markdown::toHtml("---\ntitle: x\ntags:\n  - a\n- b\n# c\n---\nmore").html.contains("title"));
    }
    void lineEndWithManySwatchesCanBeReached() {
        Document d;
        Highlighter hl(&d);
        hl.setDefinitionByName("JSON");
        QString line = "[";
        for (int i = 0; i < 30; ++i) line += "\"#aabbcc\",";
        d.setText(line + "]\n\"a\t#1a1b26\"");
        QQuickWindow w;
        CodeView v(w.contentItem());
        v.setSize(QSizeF(600, 200));
        v.setDocumentObject(&d);
        v.setHighlighterObject(&hl);
        v.setSwatches(true);
        v.rectAt(0, 1);
        v.setContentX(1e6);
        QVERIFY(v.rectAt(0, line.size() + 1).x() < 600);
    }
    void previewFollowsTheText() {
        QTemporaryDir dir;
        put(dir.filePath("doc/other file.md"), "x");
        put(dir.filePath("LICENSE"), "x");
        Document d;
        QStringList lines{"# Top", "", "[there](other%20file.md) and [web](https://example.com) and [top](#top) [end](#the-end) [licence](/LICENSE#L3) [gone](no.md)", ""};
        for (int i = 0; i < 60; ++i) lines << QString("Paragraph %1").arg(i) << "";
        lines << "## The end" << "" << "```cpp" << "int a;" << "int b;" << "```";
        d.setText(lines.join('\n'));
        QQuickWindow w;
        w.resize(700, 400);
        MarkdownView v(w.contentItem());
        v.setSize(QSizeF(700, 400));
        v.setFolder(dir.filePath("doc"));
        v.setRoot(dir.path());
        v.setProperty("codeFamily", "monospace");
        v.setActive(true);
        v.setDocumentObject(&d);
        w.show();
        QVERIFY(v.contentHeight() > 1500);
        v.showLine(44);   // "Paragraph 20"
        QVERIFY(qAbs(v.topLine() - 44) < 0.2);
        QVERIFY(qAbs(v.rectOf("Paragraph 20").top() - 22) < 12);
        QSignalSpy byHand(&v, &MarkdownView::scrolledByHand);
        v.setContentY(0);
        QCOMPARE(byHand.size(), 0);
        v.scrollByHand(300);
        QCOMPARE(byHand.size(), 1);
        // Links
        v.setContentY(0);
        QSignalSpy link(&v, &MarkdownView::linkActivated);
        QTest::mouseClick(&w, Qt::LeftButton, Qt::NoModifier, v.rectOf("there").center().toPoint());
        QCOMPARE(link.size(), 1);
        auto to = v.resolve(link.first().first().toString());
        QCOMPARE(to.value("kind").toString(), QString("file"));
        QCOMPARE(QFileInfo(to.value("target").toString()).fileName(), QString("other file.md"));
        QCOMPARE(v.resolve("https://example.com").value("kind").toString(), QString("url"));
        QCOMPARE(v.resolve("/LICENSE#L3").value("line").toInt(), 3);
        for (const char *bad : {"no.md", "javascript:x", "file:///dev/null", ""}) QVERIFY2(v.resolve(bad).value("kind") != "file" && v.resolve(bad).value("kind") != "url", bad);
        QVERIFY(v.showHeading("the-end"));
        QVERIFY(v.rectOf("The end").top() < 400);
        QVERIFY(!v.showHeading("nowhere"));
        // Selecting and copying
        v.setContentY(0);
        const QRectF a = v.rectOf("Paragraph 0"), b = v.rectOf("Paragraph 1");
        QTest::mousePress(&w, Qt::LeftButton, Qt::NoModifier, QPoint(int(a.left()) + 1, int(a.center().y())));
        QTest::mouseMove(&w, QPoint(int(b.right()) + 30, int(b.center().y())));
        QTest::mouseRelease(&w, Qt::LeftButton, Qt::NoModifier, QPoint(int(b.right()) + 30, int(b.center().y())));
        QCOMPARE(v.selectedText(), QString("Paragraph 0\nParagraph 1"));
        QTest::keyClick(&w, Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QGuiApplication::clipboard()->text(), QString("Paragraph 0\nParagraph 1"));
        // Typing
        v.showLine(44);
        d.setCursor({0, 5});
        d.type("!");
        QTRY_VERIFY(v.plainText().startsWith("Top!"));
        QVERIFY(qAbs(v.topLine() - 44) < 0.3);   // stays where it was
        QImage img(700, 400, QImage::Format_RGB32);
        QPainter p(&img);
        v.paint(&p);
        v.setActive(false);
        d.type("?");
        QTest::qWait(150);
        QVERIFY(!v.plainText().startsWith("Top!?"));
        v.setActive(true);
        QVERIFY(v.plainText().startsWith("Top!?"));
    }
    void picturesInTablesShareThePage_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<int>("pictures");   // side by side
        QTest::newRow("two") << "| | |\n|---|---|\n| ![x](big.png) | ![y](big.png) |\n| One | Two |" << 2;
        QTest::newRow("three") << "| | | |\n|---|---|---|\n| ![x](big.png) | ![y](big.png) | ![z](big.png) |" << 3;
        QTest::newRow("with text") << "| Some words | ![x](big.png) | " + QString("many more words ").repeated(30) + "|\n|---|---|---|" << 1;
        QTest::newRow("html") << "<table><tr><td><img src='big.png' width='900'></td><td><img src='big.png' width='100%'></td></tr></table>" << 2;
        QTest::newRow("nested") << "<table><tr><td><table><tr><td><img src='big.png'></td><td><img src='big.png'></td></tr></table></td></tr></table>" << 2;
        QTest::newRow("list") << "- a\n  - ![x](big.png)" << 1;
    }
    void picturesInTablesShareThePage() {
        QFETCH(QString, text);
        QFETCH(int, pictures);
        QTemporaryDir dir;
        QImage big(3000, 1000, QImage::Format_RGB32);
        big.fill(Qt::red);
        QVERIFY(big.save(dir.filePath("big.png")));
        Document d;
        d.setText(text);
        MarkdownView v;
        v.setSize(QSizeF(700, 600));
        v.setFolder(dir.path());
        v.setActive(true);
        v.setDocumentObject(&d);
        for (int width : {700, 420, 700}) {
            v.setSize(QSizeF(width, 600));
            QImage img(width, 600, QImage::Format_RGB32);
            img.fill(Qt::black);
            QPainter p(&img);
            v.paint(&p);
            p.end();
            int most = 0, right = 0;
            for (int y = 0; y < 600; ++y) {
                int runs = 0;
                bool in = false;
                for (int x = 0; x < width; ++x) {
                    const QColor c = img.pixelColor(x, y);
                    const bool red = c.red() > 200 && c.green() < 60;
                    runs += red && !in;
                    in = red;
                    if (red) right = qMax(right, x);
                }
                most = qMax(most, runs);
            }
            QCOMPARE(most, pictures);
            QVERIFY2(right < width - 29, qPrintable(QString::number(right)));   // the page's edge
        }
    }
    void noGapUnderATallPicture() {
        QTemporaryDir dir;
        QImage big(800, 800, QImage::Format_RGB32);
        big.fill(Qt::red);
        QVERIFY(big.save(dir.filePath("big.png")));
        Document d;
        d.setText("![x](big.png)\n\nafter");
        MarkdownView v;
        v.setSize(QSizeF(500, 400));
        v.setFolder(dir.path());
        v.setActive(true);
        v.setDocumentObject(&d);
        QVERIFY2(v.contentHeight() < 440 + 150, qPrintable(QString::number(v.contentHeight())));
    }
    void picturesFitThePage() {
        QTemporaryDir dir;
        QImage big(3000, 1000, QImage::Format_RGB32);
        big.fill(Qt::red);
        QVERIFY(big.save(dir.filePath("big.png")));
        Document d;
        d.setText("![x](big.png)\n\n<img src=\"big.png\" width=\"50%\">\n\n![web](https://example.com/a.png)\n\n![dev](/dev/zero)");
        MarkdownView v;
        v.setSize(QSizeF(500, 400));
        v.setFolder(dir.path());
        v.setActive(true);
        v.setDocumentObject(&d);
        const qreal page = 500 - 60;
        QImage img(500, 400, QImage::Format_RGB32);
        img.fill(Qt::black);
        QPainter p(&img);
        v.paint(&p);
        p.end();
        const auto run = [&](int y) { int n = 0; for (int x = 0; x < 500; ++x) n += img.pixelColor(x, y).red() > 200 && img.pixelColor(x, y).green() < 60; return n; };
        QCOMPARE(run(60), int(page));
        bool half = false;
        for (int y = 160; y < 300; ++y) half = half || qAbs(run(y) - page / 2) <= 1;
        QVERIFY(half);
    }
};
QTEST_MAIN(TstPreview)
#include "tst_preview.moc"
