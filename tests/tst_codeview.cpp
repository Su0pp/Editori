#include <QtTest>
#include <QQuickWindow>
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
};
QTEST_MAIN(TstCodeView)
#include "tst_codeview.moc"
