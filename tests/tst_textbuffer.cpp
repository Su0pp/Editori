#include <QtTest>
#include "textbuffer.h"

class TstTextBuffer : public QObject {
    Q_OBJECT
private slots:
    void insertMultiline() {
        TextBuffer b; b.setText("ab");
        TextPos end = b.insert({0, 1}, "x\ny");
        QCOMPARE(b.lineCount(), 2);
        QCOMPARE(b.line(0), QString("ax"));
        QCOMPARE(b.line(1), QString("yb"));
        QCOMPARE(end, (TextPos{1, 1}));
    }
    void removeAcrossLines() {
        TextBuffer b; b.setText("hello\nbig\nworld");
        QString removed = b.remove({0, 2}, {2, 3});
        QCOMPARE(removed, QString("llo\nbig\nwor"));
        QCOMPARE(b.lineCount(), 1);
        QCOMPARE(b.line(0), QString("held"));
    }
    void textRange() {
        TextBuffer b; b.setText("one\ntwo");
        QCOMPARE(b.text({0, 1}, {1, 2}), QString("ne\ntw"));
    }
    void crlfDetectedAndPreserved() {
        TextBuffer b; b.setText("a\r\nb\r\n");
        QCOMPARE(b.eol(), QString("\r\n"));
        QCOMPARE(b.lineCount(), 3);
        QCOMPARE(b.line(0), QString("a"));
        QCOMPARE(b.toPlainText(), QString("a\r\nb\r\n"));
    }
    void lfDefault() {
        TextBuffer b; b.setText("a\nb");
        QCOMPARE(b.eol(), QString("\n"));
        QCOMPARE(b.toPlainText(), QString("a\nb"));
    }
    void posOrdering() {
        QVERIFY((TextPos{0, 5}) < (TextPos{1, 0}));
        QVERIFY((TextPos{1, 2}) < (TextPos{1, 3}));
        QVERIFY(!((TextPos{1, 3}) < (TextPos{1, 3})));
    }
};
QTEST_APPLESS_MAIN(TstTextBuffer)
#include "tst_textbuffer.moc"
