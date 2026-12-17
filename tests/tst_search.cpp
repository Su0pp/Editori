#include <QtTest>
#include <QElapsedTimer>
#include "document.h"
#include "textsearch.h"

static SearchQuery Q(const QString &p, bool cs = false, bool ww = false, bool rx = false)
{
    SearchQuery q; q.pattern = p; q.caseSensitive = cs; q.wholeWord = ww; q.regex = rx;
    return q;
}

class TstSearch : public QObject {
    Q_OBJECT
private slots:
    void escapesPlainText() {
        QString err;
        const auto re = Q("a.b(").compile(&err);
        QVERIFY(err.isEmpty());
        QCOMPARE(findInLine("a.b( axb(", re, 100).size(), 1);
    }
    void wholeWordAndCase() {
        QString err;
        QCOMPARE(findInLine("Foo foo food", Q("foo").compile(&err), 100).size(), 3);
        QCOMPARE(findInLine("Foo foo food", Q("foo", true).compile(&err), 100).size(), 2);
        QCOMPARE(findInLine("Foo foo food", Q("foo", false, true).compile(&err), 100).size(), 2);
        QCOMPARE(findInLine("Foo foo food", Q("foo", true, true).compile(&err), 100),
                 (QVector<QPair<int, int>>{{4, 3}}));
    }
    void invalidRegexReportsError() {
        QString err;
        const auto re = Q("(", false, false, true).compile(&err);
        QVERIFY(!err.isEmpty());
        QVERIFY(!re.isValid());
        Document d; d.setText("((");
        FindController f; f.setDocumentObject(&d);
        f.setQuery(Q("(", false, false, true));
        QCOMPARE(f.count(), 0);
        QVERIFY(!f.error().isEmpty());
    }
    void emptyMatchesDoNotLoop() {
        QString err;
        QCOMPARE(findInLine("abc", Q("x*", false, false, true).compile(&err), 100).size(), 0);
        QCOMPARE(findInLine("aab", Q("a*", false, false, true).compile(&err), 100),
                 (QVector<QPair<int, int>>{{0, 2}}));
        QCOMPARE(findInLine("abc", Q("^", false, false, true).compile(&err), 100).size(), 0);
    }
    void countAndWrap() {
        Document d; d.setText("one two\ntwo three\nfour two");
        FindController f; f.setDocumentObject(&d);
        f.setQuery(Q("two"));
        QCOMPARE(f.count(), 3);
        d.setCursor({1, 5});
        f.next();
        QCOMPARE(f.current(), 3);
        QCOMPARE(d.selectedText(), QString("two"));
        QCOMPARE(d.primary().start(), (TextPos{2, 5}));
        f.next();  // wraps
        QCOMPARE(f.current(), 1);
        f.previous();  // wraps back
        QCOMPARE(f.current(), 3);
    }
    void followsEdits() {
        Document d; d.setText("ab ab");
        FindController f; f.setDocumentObject(&d);
        f.setQuery(Q("ab"));
        QCOMPARE(f.count(), 2);
        d.setCursor({0, 5});
        d.type(" ab");
        QCOMPARE(f.count(), 3);
        d.undo();
        QCOMPARE(f.count(), 2);
    }
    void replaceAllIsOneUndo() {
        Document d; d.setText("cat\ncat dog cat");
        FindController f; f.setDocumentObject(&d);
        f.setQuery(Q("cat"));
        QCOMPARE(f.replaceAll("bird"), 3);
        QCOMPARE(d.text(), QString("bird\nbird dog bird"));
        QCOMPARE(f.count(), 0);
        d.undo();
        QCOMPARE(d.text(), QString("cat\ncat dog cat"));
    }
    void regexCaptureReplacement() {
        Document d; d.setText("x=1, y=22");
        FindController f; f.setDocumentObject(&d);
        f.setQuery(Q("(\\w)=(\\d+)", false, false, true));
        f.replaceAll("$2:$1$$\\t");
        QCOMPARE(d.text(), QString("1:x$\t, 22:y$\t"));
    }
    void replaceCurrentAdvances() {
        Document d; d.setText("a a a");
        FindController f; f.setDocumentObject(&d);
        f.setQuery(Q("a"));
        d.setCursor({0, 0});
        f.replaceCurrent("bb");   // nothing selected yet: just selects the first match
        QCOMPARE(d.text(), QString("a a a"));
        f.replaceCurrent("bb");
        QCOMPARE(d.text(), QString("bb a a"));
        QCOMPARE(d.primary().start(), (TextPos{0, 3}));  // next match selected
        QCOMPARE(f.count(), 2);
    }
    void selectAllMakesCursors() {
        Document d; d.setText("x y x y x");
        FindController f; f.setDocumentObject(&d);
        f.setQuery(Q("x"));
        f.selectAll();
        QCOMPARE(d.cursors().size(), 3);
        d.type("z");
        QCOMPARE(d.text(), QString("z y z y z"));
    }
    void capAt20000() {
        Document d; d.setText(QString("a ").repeated(25000));
        FindController f; f.setDocumentObject(&d);
        f.setQuery(Q("a"));
        QCOMPARE(f.count(), 20000);
        QVERIFY(f.isLimited());
    }
    void typingSearchesFromOrigin() {
        Document d; d.setText("ab abc abcd");
        FindController f; f.setDocumentObject(&d);
        d.setCursor({0, 1});
        f.markOrigin();
        f.setPattern("ab"); f.jumpFromOrigin();
        QCOMPARE(d.primary().start(), (TextPos{0, 3}));   // first match after the origin
        f.setPattern("abc"); f.jumpFromOrigin();
        QCOMPARE(d.primary().start(), (TextPos{0, 3}));   // same spot, not skipped
        f.setPattern("zzz"); f.jumpFromOrigin();
        QCOMPARE(d.primary().pos, (TextPos{0, 1}));       // no match: back at the origin
    }
    void catastrophicRegexDoesNotBlock() {
        Document d; d.setText(QStringList(60, QString(22, 'a') + "!").join('\n'));
        FindController f; f.setDocumentObject(&d);
        QElapsedTimer t; t.start();
        f.setQuery(Q("^(a+)+$", false, false, true));
        QVERIFY2(t.elapsed() < 400, qPrintable(QString::number(t.elapsed())));
        t.restart();
        d.setCursor({0, 0});
        d.type("b");                       // edits must not block either
        QVERIFY2(t.elapsed() < 400, qPrintable(QString::number(t.elapsed())));
        QVERIFY(f.isScanning());           // still working in the background
    }
    void slicedScanFinishesWithRightCount() {
        QStringList lines;
        for (int i = 0; i < 3000; ++i) lines << QString("line %1 with foo and more text").arg(i);
        Document d; d.setText(lines.join('\n'));
        FindController f; f.setDocumentObject(&d);
        f.setQuery(Q("f(o)+", false, false, true));
        QTRY_VERIFY(!f.isScanning());
        QCOMPARE(f.count(), 3000);
        d.setCursor({0, 0});
        d.type("foo ");
        QTRY_VERIFY(!f.isScanning());
        QCOMPARE(f.count(), 3001);
    }
    void replaceInLargeDocumentUsesFreshMatches() {
        QStringList lines(25000, "x");
        lines[5] = "foo foo foo";
        Document d; d.setText(lines.join('\n'));
        FindController f; f.setDocumentObject(&d);
        f.setQuery(Q("foo"));
        d.setCursor({5, 0});
        f.next();
        f.replaceCurrent("barbaz");
        QCOMPARE(d.selectedText(), QString("foo"));
        f.replaceCurrent("barbaz");
        QCOMPARE(d.line(5), QString("barbaz barbaz foo"));
    }
    void findNextWorksAfterBarClosed() {
        Document d; d.setText("a foo b foo");
        FindController f; f.setDocumentObject(&d);
        f.setQuery(Q("foo"));
        f.setActive(false);
        d.setCursor({0, 0});
        f.next();
        QCOMPARE(d.primary().start(), (TextPos{0, 2}));
        d.setCursor({0, 0});
        d.type("foo ");                    // edited while inactive
        d.setCursor({0, 0});
        f.next();
        QCOMPARE(d.primary().start(), (TextPos{0, 0}));
    }
    void regexReplacementMatchesHighlightedText() {
        Document d; d.setText("axb");
        FindController f; f.setDocumentObject(&d);
        f.setQuery(Q("x*?", false, false, true));
        QCOMPARE(f.count(), 1);
        f.replaceAll("[$0]");
        QCOMPARE(d.text(), QString("a[x]b"));
    }
    void matchesInLinesRange() {
        Document d; d.setText("a\nb\na\na");
        FindController f; f.setDocumentObject(&d);
        f.setQuery(Q("a"));
        const auto r = f.matchesInLines(1, 2);
        QCOMPARE(r.second - r.first, 1);
        QCOMPARE(f.matches().at(r.first).a, (TextPos{2, 0}));
    }
};
QTEST_APPLESS_MAIN(TstSearch)
#include "tst_search.moc"
