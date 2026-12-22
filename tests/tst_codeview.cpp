#include "openfile.h"
#include "diffinfo.h"
#include <QtTest>
#include <QQuickWindow>
#include <QPainter>
#include <QElapsedTimer>
#include "codeview.h"
#include "document.h"
#include "highlighter.h"

class TstCodeView : public QObject {
    Q_OBJECT
private slots:
    void typingGoesToDocument() {
        QQuickWindow w;
        w.resize(800, 600);
        Document d; d.setText("");
        CodeView v(w.contentItem());
        v.setSize(QSizeF(800, 600));
        v.setDocumentObject(&d);
        w.show();
        v.forceActiveFocus();
        for (char c : QByteArray("ab(")) QTest::keyClick(&w, c);
        QCOMPARE(d.text(), QString("ab()"));
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(d.text(), QString(""));
    }
    void editedLinesKeepTheirColours() {
        QQuickWindow w;
        w.resize(400, 200);
        Document d; d.setText("int a;\nint b;\nint c;");
        Highlighter h(&d);
        h.setDefinitionByName("C++");
        CodeView v(w.contentItem());
        v.setSize(QSizeF(400, 200));
        v.setDocumentObject(&d);
        v.setHighlighterObject(&h);
        w.show();
        v.forceActiveFocus();
        auto paint = [&] {
            QImage img(400, 200, QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::black);
            QPainter p(&img);
            v.paint(&p);
            return img;
        };
        paint();
        d.setCursor({1, 6});
        const QImage before = paint();
        d.type("x");
        d.backspace();
        QCOMPARE(paint(), before);
        QTest::keyClick(&w, Qt::Key_X);
        paint();
        QTest::keyClick(&w, Qt::Key_Backspace);
        QCOMPARE(paint(), before);
    }
    void ctrlSIsLeftForApplication() {
        QQuickWindow w;
        Document d;
        CodeView v(w.contentItem());
        v.setDocumentObject(&d);
        w.show();
        v.forceActiveFocus();
        QKeyEvent e(QEvent::KeyPress, Qt::Key_S, Qt::ControlModifier, "s");
        QCoreApplication::sendEvent(&w, &e);
        QVERIFY(!e.isAccepted());
        QCOMPARE(d.text(), QString(""));
    }
    void twoViewsKeepOwnCursors() {
        QQuickWindow w;
        w.resize(800, 600);
        Document d; d.setText("0\n1\n2\n3\n4\nabcdef\n6");
        CodeView a(w.contentItem()), b(w.contentItem());
        a.setSize(QSizeF(400, 600)); b.setSize(QSizeF(400, 600)); b.setX(400);
        a.setDocumentObject(&d);
        b.setDocumentObject(&d);
        w.show();
        b.forceActiveFocus();
        d.setCursor({5, 2});
        a.forceActiveFocus();
        QCOMPARE(d.primary().pos, (TextPos{0, 0}));  // A's own cursor
        d.setCursor({0, 0});
        d.type("\n");
        b.forceActiveFocus();
        QCOMPARE(d.primary().pos, (TextPos{6, 2}));  // B's cursor followed the edit
        QCOMPARE(d.cursorOwner(), &b);
    }
    void newViewStartsAtDocumentCursor() {
        QQuickWindow w;
        Document d; d.setText("0\n1\n2\n3\n4\nabcdef");
        CodeView a(w.contentItem());
        a.setDocumentObject(&d);
        w.show();
        a.forceActiveFocus();
        d.setCursor({5, 2});
        CodeView b(w.contentItem());
        b.setDocumentObject(&d);
        b.forceActiveFocus();
        QCOMPARE(d.primary().pos, (TextPos{5, 2}));
    }
    void runActionDrivesDocument() {
        QQuickWindow w;
        Document d; d.setText("abc");
        Highlighter h(&d);
        h.setDefinitionForFile("x.py");
        CodeView v(w.contentItem());
        v.setDocumentObject(&d);
        v.setHighlighterObject(&h);
        QVERIFY(v.runAction("toggleComment"));
        QCOMPARE(d.text(), QString("# abc"));
        QVERIFY(v.runAction("undo"));
        QCOMPARE(d.text(), QString("abc"));
        QVERIFY(!v.runAction("noSuchAction"));
        v.goToPosition(0, 2);
        QCOMPARE(d.primary().pos, (TextPos{0, 2}));
    }
    void typingLatencyOnLargeFile() {
        QStringList lines;
        for (int i = 0; i < 100000; ++i) lines << QString("int value%1 = %1; // line %1").arg(i);
        QQuickWindow w;
        w.resize(1200, 900);
        Document d; d.setText(lines.join('\n'));
        Highlighter h(&d);
        h.setDefinitionForFile("big.cpp");
        CodeView v(w.contentItem());
        v.setSize(QSizeF(1200, 900));
        v.setDocumentObject(&d);
        v.setHighlighterObject(&h);
        w.show();
        v.forceActiveFocus();
        v.goToLine(50000);
        w.grabWindow();
        QElapsedTimer t; t.start();
        for (int i = 0; i < 40; ++i) {
            QTest::keyClick(&w, Qt::Key_X);
            w.grabWindow();  // forces a full render
        }
        const double perKey = t.elapsed() / 40.0;
        qInfo() << "ms per keystroke incl. render:" << perKey;
        QVERIFY2(perKey < 40, qPrintable(QString::number(perKey)));
    }
    void refreshedDiffKeepsScrollPosition() {
        OpenFile f;
        f.makeDiff("/tmp/x.cpp", false);
        QStringList a, b;
        for (int i = 0; i < 400; ++i) { a << QString::number(i); b << QString::number(i); }
        b[10] = "changed";
        f.setDiff(buildInlineDiff(a, b, 1000));
        CodeView v;
        v.setSize(QSizeF(600, 300));
        v.setDocumentObject(f.doc());
        v.setDiffInfo(f.diffInfoObject());
        v.setContentY(2000);
        QVERIFY(v.contentY() > 1000);
        const qreal y = v.contentY();
        b[20] = "also changed";
        f.setDiff(buildInlineDiff(a, b, 1000));
        QCOMPARE(v.contentY(), y);
    }
};
QTEST_MAIN(TstCodeView)
#include "tst_codeview.moc"
