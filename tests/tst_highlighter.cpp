#include <QtTest>
#include <QElapsedTimer>
#include "document.h"
#include "highlighter.h"
#include "tokyotheme.h"

static QColor colorAt(const QVector<QTextLayout::FormatRange> &fr, int col)
{
    for (const auto &r : fr)
        if (col >= r.start && col < r.start + r.length) return r.format.foreground().color();
    return QColor();
}

class TstHighlighter : public QObject {
    Q_OBJECT
private slots:
    void cppKeywordColoured() {
        Document d; d.setText("int main() { return 0; }");
        Highlighter h(&d);
        h.setDefinitionForFile("x.cpp");
        QCOMPARE(h.definitionName(), QString("C++"));
        const auto fr = h.formats(0);
        QCOMPARE(colorAt(fr, 13), TokyoTheme::color(TokyoTheme::ControlFlow));  // return
        QCOMPARE(colorAt(fr, 20), TokyoTheme::color(TokyoTheme::Number));       // 0
    }
    void editRehighlightsLocally() {
        QStringList lines;
        for (int i = 0; i < 10000; ++i) lines << QString("int v%1 = %1; // c").arg(i);
        Document d; d.setText(lines.join('\n'));
        Highlighter h(&d);
        h.setDefinitionForFile("x.cpp");
        h.formats(9999);
        const int before = h.highlightedLineCount();
        d.setCursor({5000, 3});
        d.type("x");
        h.formats(9999);
        QVERIFY2(h.highlightedLineCount() - before < 50,
                 qPrintable(QString::number(h.highlightedLineCount() - before)));
    }
    void blockCommentPropagates() {
        Document d; d.setText("int a;\nint b;\nint c;");
        Highlighter h(&d);
        h.setDefinitionForFile("x.c");
        QCOMPARE(colorAt(h.formats(2), 0), TokyoTheme::color(TokyoTheme::DataType));
        d.setCursor({0, 0});
        d.type("/*");
        QCOMPARE(colorAt(h.formats(2), 0), TokyoTheme::color(TokyoTheme::Comment));
        d.undo();
        QCOMPARE(colorAt(h.formats(2), 0), TokyoTheme::color(TokyoTheme::DataType));
    }
    void staleChainAfterPartialRehighlight() {
        QStringList lines;
        for (int i = 0; i < 200; ++i) lines << "int a;";
        Document d; d.setText(lines.join('\n'));
        Highlighter h(&d);
        h.setDefinitionForFile("x.c");
        h.formats(199);
        d.setCursor({10, 0});
        for (const char *k : {"/", "*", " "}) {
            d.type(k);
            for (int l = 0; l < 50; ++l) h.formats(l);  // viewport repaint
        }
        QCOMPARE(colorAt(h.formats(120), 0), TokyoTheme::color(TokyoTheme::Comment));
    }
    void editAfterUnconvergedEdit() {
        QStringList lines;
        for (int i = 0; i < 200; ++i) lines << "int a;";
        Document d; d.setText(lines.join('\n'));
        Highlighter h(&d);
        h.setDefinitionForFile("x.c");
        h.formats(199);
        d.setCursor({10, 0});
        d.type("/*");
        for (int l = 0; l < 50; ++l) h.formats(l);
        d.setCursor({5, 0});
        d.type("x");
        QCOMPARE(colorAt(h.formats(150), 0), TokyoTheme::color(TokyoTheme::Comment));
    }
    void longLineTypingIsFast() {
        QString longLine = "var a=";
        for (int i = 0; i < 40000; ++i) longLine += QString::number(i) + ",";
        Document d; d.setText(longLine + ";\nvar b = 1;");
        Highlighter h(&d);
        h.setDefinitionForFile("x.js");
        h.formats(1);
        QElapsedTimer t; t.start();
        d.setCursor({0, 3});
        d.type("x");
        h.formats(1);
        QVERIFY2(t.elapsed() < 150, qPrintable(QString::number(t.elapsed()) + " ms"));
    }
    void lineCommentMarker() {
        Document d;
        Highlighter h(&d);
        h.setDefinitionForFile("x.py");
        QCOMPARE(h.lineCommentMarker(), QString("#"));
        h.setDefinitionForFile("a.unknownext");
        QCOMPARE(h.lineCommentMarker(), QString());
        QVERIFY(h.formats(0).isEmpty());
    }
};
QTEST_APPLESS_MAIN(TstHighlighter)
#include "tst_highlighter.moc"
