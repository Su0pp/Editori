#include <QtTest>
#include "document.h"

static Cursor C(int l, int c) { return Cursor{{l, c}, {l, c}, -1}; }
static Cursor Sel(int al, int ac, int l, int c) { return Cursor{{l, c}, {al, ac}, -1}; }

class TstDocument : public QObject {
    Q_OBJECT
private slots:
    void typeReplacesSelection() {
        Document d; d.setText("hello world");
        d.setCursors({Sel(0, 0, 0, 5)});
        d.type("bye");
        QCOMPARE(d.text(), QString("bye world"));
        QCOMPARE(d.cursors().first().pos, (TextPos{0, 3}));
    }
    void multiCursorTyping() {
        Document d; d.setText("aa\nbb");
        d.setCursors({C(0, 1), C(1, 1)});
        d.type("x");
        QCOMPARE(d.text(), QString("axa\nbxb"));
        QCOMPARE(d.cursors().size(), 2);
        QCOMPARE(d.cursors()[0].pos, (TextPos{0, 2}));
        QCOMPARE(d.cursors()[1].pos, (TextPos{1, 2}));
    }
    void multiCursorSameLine() {
        Document d; d.setText("a a a");
        d.setCursors({C(0, 1), C(0, 3), C(0, 5)});
        d.type("!");
        QCOMPARE(d.text(), QString("a! a! a!"));
        QCOMPARE(d.cursors()[2].pos, (TextPos{0, 8}));
        d.newline();
        QCOMPARE(d.text(), QString("a!\n a!\n a!\n"));
        QCOMPARE(d.cursors()[2].pos, (TextPos{3, 0}));
    }
    void undoGroupsTyping() {
        Document d; d.setText("");
        d.setCursors({C(0, 0)});
        d.type("a"); d.type("b"); d.type("c");
        d.newline();
        d.type("d");
        d.undo();
        QCOMPARE(d.text(), QString("abc\n"));
        d.undo();
        QCOMPARE(d.text(), QString("abc"));
        d.undo();
        QCOMPARE(d.text(), QString(""));
        QCOMPARE(d.cursors().first().pos, (TextPos{0, 0}));
        d.redo();
        QCOMPARE(d.text(), QString("abc"));
        QCOMPARE(d.cursors().first().pos, (TextPos{0, 3}));
    }
    void undoMultiCursor() {
        Document d; d.setText("aa\nbb");
        d.setCursors({C(0, 1), C(1, 1)});
        d.type("\nq");
        QCOMPARE(d.text(), QString("a\nqa\nb\nqb"));
        d.undo();
        QCOMPARE(d.text(), QString("aa\nbb"));
        d.redo();
        QCOMPARE(d.text(), QString("a\nqa\nb\nqb"));
    }
    void modifiedTracksSavePoint() {
        Document d; d.setText("x");
        QVERIFY(!d.isModified());
        d.setCursors({C(0, 1)});
        d.type("y");
        QVERIFY(d.isModified());
        d.markSaved();
        QVERIFY(!d.isModified());
        d.type("z");
        QVERIFY(d.isModified());
        d.undo();
        QVERIFY(!d.isModified());
    }
    void backspaceJoinsLines() {
        Document d; d.setText("ab\ncd");
        d.setCursors({C(1, 0)});
        d.backspace();
        QCOMPARE(d.text(), QString("abcd"));
        QCOMPARE(d.cursors().first().pos, (TextPos{0, 2}));
    }
    void backspaceSurrogatePair() {
        Document d; d.setText(QString::fromUtf8("a\xF0\x9F\x98\x80" "b"));  // a😀b
        d.setCursors({C(0, 3)});
        d.backspace();
        QCOMPARE(d.text(), QString("ab"));
    }
    void moveRightSkipsSurrogatePair() {
        Document d; d.setText(QString::fromUtf8("\xF0\x9F\x98\x80" "b"));
        d.setCursors({C(0, 0)});
        d.moveCursors(Document::Right, false);
        QCOMPARE(d.cursors().first().pos, (TextPos{0, 2}));
    }
    void deleteForward() {
        Document d; d.setText("ab\ncd");
        d.setCursors({C(0, 2)});
        d.del();
        QCOMPARE(d.text(), QString("abcd"));
    }
    void overlappingCursorsMerge() {
        Document d; d.setText("hello world");
        d.setCursors({Sel(0, 0, 0, 5), Sel(0, 3, 0, 8), C(0, 8)});
        QCOMPARE(d.cursors().size(), 1);
        QCOMPARE(d.cursors().first().anchor, (TextPos{0, 0}));
        QCOMPARE(d.cursors().first().pos, (TextPos{0, 8}));
    }
    void cursorsMergeAfterMove() {
        Document d; d.setText("ab");
        d.setCursors({C(0, 0), C(0, 1)});
        d.moveCursors(Document::LineStart, false);
        QCOMPARE(d.cursors().size(), 1);
    }
    void ctrlDSelectsWordThenNextOccurrence() {
        Document d; d.setText("foo bar foo baz foo");
        d.setCursors({C(0, 1)});
        d.addCursorAtNextOccurrence();
        QCOMPARE(d.cursors().size(), 1);
        QCOMPARE(d.selectedText(), QString("foo"));
        d.addCursorAtNextOccurrence();
        QCOMPARE(d.cursors().size(), 2);
        QCOMPARE(d.cursors()[1].anchor, (TextPos{0, 8}));
        QCOMPARE(d.cursors()[1].pos, (TextPos{0, 11}));
        d.addCursorAtNextOccurrence();
        d.addCursorAtNextOccurrence();  // wraps, all found: no duplicate
        QCOMPARE(d.cursors().size(), 3);
    }
    void addCursorBelowKeepsColumn() {
        Document d; d.setText("abcdef\nab\nabcdef");
        d.setCursors({C(0, 4)});
        d.addCursorBelow();
        d.addCursorBelow();
        QCOMPARE(d.cursors().size(), 3);
        QCOMPARE(d.cursors()[1].pos, (TextPos{1, 2}));
        QCOMPARE(d.cursors()[2].pos, (TextPos{2, 4}));
    }
    void upDownKeepsPreferredColumn() {
        Document d; d.setText("abcdef\nab\nabcdef");
        d.setCursors({C(0, 5)});
        d.moveCursors(Document::Down, false);
        QCOMPARE(d.cursors().first().pos, (TextPos{1, 2}));
        d.moveCursors(Document::Down, false);
        QCOMPARE(d.cursors().first().pos, (TextPos{2, 5}));
    }
    void wordMovement() {
        Document d; d.setText("foo.bar  baz");
        d.setCursors({C(0, 0)});
        d.moveCursors(Document::WordRight, false);
        QCOMPARE(d.cursors().first().pos.col, 3);
        d.moveCursors(Document::WordRight, false);
        QCOMPARE(d.cursors().first().pos.col, 7);
        d.moveCursors(Document::WordLeft, true);
        QCOMPARE(d.selectedText(), QString("bar"));
    }
    void smartHome() {
        Document d; d.setText("    code");
        d.setCursors({C(0, 6)});
        d.moveCursors(Document::LineStart, false);
        QCOMPARE(d.cursors().first().pos.col, 4);
        d.moveCursors(Document::LineStart, false);
        QCOMPARE(d.cursors().first().pos.col, 0);
    }
    void pasteDistributesLines() {
        Document d; d.setText("a\nb");
        d.setCursors({C(0, 1), C(1, 1)});
        d.paste("1\n2");
        QCOMPARE(d.text(), QString("a1\nb2"));
        d.setCursors({C(0, 0)});
        d.paste("x\ny");
        QCOMPARE(d.text(), QString("x\nya1\nb2"));
    }
    void linesReplacedSignal() {
        Document d; d.setText("a\nb\nc");
        QSignalSpy spy(&d, &Document::linesReplaced);
        d.setCursors({Sel(0, 1, 1, 1)});
        d.type("x\ny\nz");
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy[0][0].toInt(), 0);  // from
        QCOMPARE(spy[0][1].toInt(), 2);  // removed lines
        QCOMPARE(spy[0][2].toInt(), 3);  // inserted lines
    }
};
QTEST_APPLESS_MAIN(TstDocument)
#include "tst_document.moc"
