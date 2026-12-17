#include <QtTest>
#include "document.h"

static Cursor C(int l, int c) { return Cursor{{l, c}, {l, c}, -1}; }
static Cursor Sel(int al, int ac, int l, int c) { return Cursor{{l, c}, {al, ac}, -1}; }

class TstEditing : public QObject {
    Q_OBJECT
private slots:
    void autoIndentKeepsIndent() {
        Document d; d.setText("    foo");
        d.setCursors({C(0, 7)});
        d.newline();
        QCOMPARE(d.text(), QString("    foo\n    "));
        QCOMPARE(d.cursors().first().pos, (TextPos{1, 4}));
    }
    void autoIndentAfterOpener() {
        Document d; d.setText("if (x) {");
        d.setCursors({C(0, 8)});
        d.newline();
        QCOMPARE(d.text(), QString("if (x) {\n    "));
    }
    void autoIndentBetweenBraces() {
        Document d; d.setText("f() {}");
        d.setCursors({C(0, 5)});
        d.newline();
        QCOMPARE(d.text(), QString("f() {\n    \n}"));
        QCOMPARE(d.cursors().first().pos, (TextPos{1, 4}));
    }
    void bracketAutoClose() {
        Document d; d.setText("");
        d.type("(");
        QCOMPARE(d.text(), QString("()"));
        QCOMPARE(d.cursors().first().pos, (TextPos{0, 1}));
        d.type(")");
        QCOMPARE(d.text(), QString("()"));
        QCOMPARE(d.cursors().first().pos, (TextPos{0, 2}));
    }
    void noAutoCloseBeforeWord() {
        Document d; d.setText("abc");
        d.setCursors({C(0, 0)});
        d.type("(");
        QCOMPARE(d.text(), QString("(abc"));
    }
    void quoteAutoCloseRules() {
        Document d; d.setText("x = ");
        d.setCursors({C(0, 4)});
        d.type("\"");
        QCOMPARE(d.text(), QString("x = \"\""));
        d.type("\"");
        QCOMPARE(d.text(), QString("x = \"\""));
        d.setText("don");
        d.setCursors({C(0, 3)});
        d.type("'");
        QCOMPARE(d.text(), QString("don'"));
    }
    void wrapSelection() {
        Document d; d.setText("abc");
        d.setCursors({Sel(0, 0, 0, 3)});
        d.type("[");
        QCOMPARE(d.text(), QString("[abc]"));
        QCOMPARE(d.selectedText(), QString("abc"));
    }
    void backspaceDeletesEmptyPair() {
        Document d; d.setText("");
        d.type("{");
        d.backspace();
        QCOMPARE(d.text(), QString(""));
    }
    void overlappingBackspacePair() {
        Document d; d.setText("()x");
        d.setCursors({C(0, 1), C(0, 2)});
        d.backspace();
        QCOMPARE(d.text(), QString("x"));
    }
    void overlappingSoftTabBackspace() {
        Document d; d.setText("        x");
        d.setCursors({C(0, 5), C(0, 8)});
        d.backspace();
        QCOMPARE(d.text(), QString("    x"));
    }
    void backspaceToTabStop() {
        Document d; d.setText("      x");
        d.setCursors({C(0, 6)});
        d.backspace();
        QCOMPARE(d.text(), QString("    x"));
    }
    void tabInsertsToTabStop() {
        Document d; d.setText("ab");
        d.setCursors({C(0, 1)});
        d.indent();
        QCOMPARE(d.text(), QString("a   b"));
    }
    void tabIndentsSelection() {
        Document d; d.setText("a\nb\nc");
        d.setCursors({Sel(0, 0, 1, 1)});
        d.indent();
        QCOMPARE(d.text(), QString("    a\n    b\nc"));
        QCOMPARE(d.selectedText(), QString("    a\n    b"));
    }
    void shiftTabOutdents() {
        Document d; d.setText("    a\n  b\nc");
        d.setCursors({Sel(0, 0, 2, 1)});
        d.outdent();
        QCOMPARE(d.text(), QString("a\nb\nc"));
    }
    void toggleLineComment() {
        Document d; d.setText("a\n  b\n\nc");
        d.setCursors({Sel(0, 0, 3, 1)});
        d.toggleLineComment("//");
        QCOMPARE(d.text(), QString("// a\n//   b\n\n// c"));
        d.toggleLineComment("//");
        QCOMPARE(d.text(), QString("a\n  b\n\nc"));
    }
    void toggleLineCommentIndented() {
        Document d; d.setText("    x\n    y");
        d.setCursors({C(0, 4), C(1, 4)});
        d.toggleLineComment("#");
        QCOMPARE(d.text(), QString("    # x\n    # y"));
        QCOMPARE(d.cursors()[0].pos, (TextPos{0, 6}));
        d.undo();
        QCOMPARE(d.text(), QString("    x\n    y"));
    }
    void moveLineUp() {
        Document d; d.setText("a\nb\nc");
        d.setCursors({C(2, 1)});
        d.moveLines(-1);
        QCOMPARE(d.text(), QString("a\nc\nb"));
        QCOMPARE(d.cursors().first().pos, (TextPos{1, 1}));
        d.moveLines(1);
        QCOMPARE(d.text(), QString("a\nb\nc"));
        d.moveLines(1);  // already last line: no-op
        QCOMPARE(d.text(), QString("a\nb\nc"));
    }
    void duplicateLine() {
        Document d; d.setText("a\nb");
        d.setCursors({C(0, 1)});
        d.duplicateLines(1);
        QCOMPARE(d.text(), QString("a\na\nb"));
        QCOMPARE(d.cursors().first().pos, (TextPos{1, 1}));
    }
    void deleteLine() {
        Document d; d.setText("a\nb\nc");
        d.setCursors({C(1, 1)});
        d.deleteLines();
        QCOMPARE(d.text(), QString("a\nc"));
        QCOMPARE(d.cursors().first().pos.line, 1);
    }
};
QTEST_APPLESS_MAIN(TstEditing)
#include "tst_editing.moc"
