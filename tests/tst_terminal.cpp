#include <QtTest>
#include <QTemporaryDir>
#include "terminalsession.h"
#include "terminallist.h"
#include "terminalview.h"
#include <QQuickWindow>
#include <csignal>
#include <QElapsedTimer>

static TerminalSession *run(const QString &script, int cols = 40, int rows = 10)
{
    auto *s = new TerminalSession;
    s->resize(cols, rows);
    s->start("/bin/sh", {"-c", script}, QDir::tempPath());
    return s;
}

class TstTerminal : public QObject {
    Q_OBJECT
private slots:
    void shellFromAnotherSystem() {   // settings that name a place this system doesn't have
        TerminalSession s;
        QVERIFY(s.startShell(QDir::tempPath(), "/nowhere/bin/bash -c 'printf ok; sleep 5'"));
        QCOMPARE(s.title(), QString("bash"));
        QTRY_COMPARE(s.cell(0, 0).text, QString("o"));   // closing it before it has started is another matter
        QTemporaryDir dir;   // otherwise the login shell: here one that says so
        QFile login(dir.filePath("myshell"));
        QVERIFY(login.open(QIODevice::WriteOnly));
        login.write("#!/bin/sh\nprintf ok\nsleep 5\n");
        login.close();
        login.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        const QByteArray before = qgetenv("SHELL");
        qputenv("SHELL", login.fileName().toLocal8Bit());
        TerminalSession none;
        const bool started = none.startShell(QDir::tempPath(), "/nowhere/bin/no-such-shell");
        qputenv("SHELL", before);
        QVERIFY(started);
        QCOMPARE(none.title(), QString("myshell"));
        QTRY_COMPARE(none.cell(0, 0).text, QString("o"));
    }
    void printsOutput() {
        QScopedPointer<TerminalSession> s(run("printf hello; sleep 1"));
        QTRY_COMPARE(s->lineText(0), QString("hello"));
    }
    void parsesColour() {
        QScopedPointer<TerminalSession> s(run("printf '\\033[31mred\\033[0m'; sleep 1"));
        QTRY_COMPARE(s->lineText(0), QString("red"));
        QCOMPARE(s->cell(0, 0).fg, TerminalSession::paletteColor(1));
        QCOMPARE(s->cell(0, 3).fg, s->defaultForeground());
    }
    void echoesInput() {
        QScopedPointer<TerminalSession> s(run("stty -echo; cat"));
        QTest::qWait(150);
        s->sendText("ping\r");
        QTRY_COMPARE(s->lineText(0), QString("ping"));
    }
    void scrollbackKeepsOldLines() {
        QScopedPointer<TerminalSession> s(run("seq 1 100; sleep 1", 20, 10));
        QTRY_VERIFY(s->scrollbackLines() >= 90);
        QCOMPARE(s->lineText(-s->scrollbackLines()), QString("1"));
    }
    void resizeUpdatesPty() {
        QScopedPointer<TerminalSession> s(run("sleep 0.3; stty size; sleep 1", 40, 10));
        s->resize(50, 15);
        QTRY_COMPARE(s->lineText(0), QString("15 50"));
    }
    void exitIsReported() {
        QScopedPointer<TerminalSession> s(run("exit 3"));
        QSignalSpy done(s.data(), &TerminalSession::finished);
        QTRY_VERIFY(!s->isRunning());
        QCOMPARE(s->exitCode(), 3);
    }
    void wideCharTakesTwoCells() {
        QScopedPointer<TerminalSession> s(run("printf '\\344\\270\\255x'; sleep 1"));  // 中x
        QTRY_COMPARE(s->cell(0, 2).text, QString("x"));
        QCOMPARE(s->cell(0, 0).text, QString::fromUtf8("\xe4\xb8\xad"));
        QCOMPARE(s->cell(0, 0).width, 2);
    }
    void utf8SplitAcrossReads() {
        QScopedPointer<TerminalSession> s(run("printf '\\303'; sleep 0.3; printf '\\251'; sleep 1"));  // é in two writes
        QTRY_COMPARE(s->lineText(0), QString::fromUtf8("\xc3\xa9"));
    }
    void keysAreEncoded() {
        QScopedPointer<TerminalSession> s(run("stty -echo raw; head -c 5 | od -An -c; sleep 2", 60));
        QTest::qWait(200);
        s->sendKey(Qt::Key_Up, Qt::NoModifier, QString());       // ESC [ A
        s->sendKey(Qt::Key_C, Qt::ControlModifier, QString());   // raw mode: ^C arrives as byte 003
        s->sendKey(Qt::Key_X, Qt::NoModifier, "x");
        QTRY_VERIFY(s->lineText(0).contains("033   [   A 003   x"));
    }
    void bigPasteDoesNotBlock() {
        QScopedPointer<TerminalSession> s(run("stty raw -echo; sleep 2"));
        QTest::qWait(150);
        QElapsedTimer t; t.start();
        s->paste(QString(300 * 1024, 'x'));
        QVERIFY2(t.elapsed() < 300, qPrintable(QString::number(t.elapsed()) + " ms"));
        QTRY_VERIFY_WITH_TIMEOUT(!s->isRunning(), 8000);   // child exits; queued input is dropped
    }
    void exitWhileBackgroundHoldsTty() {
        QScopedPointer<TerminalSession> s(run("trap '' HUP; sleep 30 & exit 0"));
        QTRY_VERIFY_WITH_TIMEOUT(!s->isRunning(), 2500);
        QCOMPARE(s->exitCode(), 0);
    }
    void closeDoesNotBlockOnStubbornShell() {
        auto *s = run("trap '' HUP TERM; sleep 30");
        QTest::qWait(150);
        const qint64 pid = s->pid();
        QElapsedTimer t; t.start();
        delete s;
        QVERIFY2(t.elapsed() < 50, qPrintable(QString::number(t.elapsed()) + " ms"));
        QTRY_VERIFY(::kill(pid_t(pid), 0) != 0);   // still killed and reaped in the background
    }
    void controlKeysReachShell() {
        QScopedPointer<TerminalSession> s(run("stty -echo raw; head -c 4 | od -An -tx1; sleep 2", 60));
        QTest::qWait(200);
        s->sendKey(Qt::Key_Slash, Qt::ControlModifier, "/");          // 1f
        s->sendKey(Qt::Key_Underscore, Qt::ControlModifier | Qt::ShiftModifier, "_");  // 1f
        s->sendKey(Qt::Key_AsciiCircum, Qt::ControlModifier | Qt::ShiftModifier, "^"); // 1e
        s->sendKey(Qt::Key_2, Qt::ControlModifier, "2");              // 00
        QTRY_VERIFY(s->lineText(0).contains("1f 1f 1e 00"));
    }
    void heavyOutputIsFast() {
        QElapsedTimer t; t.start();
        QScopedPointer<TerminalSession> s(run("yes | head -n 200000; echo DONE; sleep 3", 126, 13));
        bool done = false;
        while (!done && t.elapsed() < 20000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
            for (int r = 0; r < 13 && !done; ++r) done = s->lineText(r) == "DONE";
        }
        QVERIFY(done);
        QVERIFY2(t.elapsed() < 3000, qPrintable(QString::number(t.elapsed()) + " ms"));
        QCOMPARE(s->scrollbackLines(), TerminalSession::kScrollback);
        QCOMPARE(s->lineText(-1), QString("y"));
    }
    void listCreatesAndClosesSessions() {
        TerminalList list;
        const int i = list.newTerminal(QDir::tempPath());
        QCOMPARE(i, 0);
        QCOMPARE(list.rowCount(), 1);
        auto *s = qobject_cast<TerminalSession *>(list.sessionAt(0));
        QVERIFY(s);
        QTRY_VERIFY(s->isRunning());
        const qint64 pid = s->pid();
        QVERIFY(pid > 0);
        list.close(0);
        QCOMPARE(list.rowCount(), 0);
        QTRY_VERIFY(::kill(pid_t(pid), 0) != 0);  // process is gone (and reaped)
    }
    void exitedShellClosesItsTab() {
        TerminalList list;
        list.newTerminal(QDir::tempPath());
        list.newTerminal(QDir::tempPath());
        auto *s = qobject_cast<TerminalSession *>(list.sessionAt(0));
        QTest::qWait(300);
        s->sendText("exit\r");
        QTRY_COMPARE(list.rowCount(), 1);
    }
    void viewTypingReachesShell() {
        QQuickWindow w;
        w.resize(600, 300);
        TerminalSession s;
        TerminalView v(w.contentItem());
        v.setSize(QSizeF(600, 300));
        v.setSessionObject(&s);
        s.start("/bin/sh", {"-c", "stty -echo; cat"}, QDir::tempPath());
        w.show();
        v.forceActiveFocus();
        QTest::qWait(150);
        QTest::keyClick(&w, Qt::Key_H);
        QTest::keyClick(&w, Qt::Key_I);
        QTest::keyClick(&w, Qt::Key_Return);
        QTRY_COMPARE(s.lineText(0), QString("hi"));
        QVERIFY(s.cols() > 10 && s.rows() > 3);   // the view sized the terminal to fit
    }
    void hiddenPanelDoesNotResizePty() {
        QQuickWindow w;
        w.resize(600, 300);
        TerminalSession s;
        TerminalView v(w.contentItem());
        v.setSize(QSizeF(600, 300));
        v.setSessionObject(&s);
        const int rows = s.rows();
        v.setAutoResize(false);
        v.setSize(QSizeF(600, 10));                 // panel animating closed
        QCOMPARE(s.rows(), rows);
        v.setSize(QSizeF(600, 200));
        v.setAutoResize(true);                      // settled: fit once
        QVERIFY(s.rows() < rows && s.rows() > 2);
    }
    void powerlineAndBlocksFillTheirCells() {
        QQuickWindow w;
        w.resize(400, 120);
        w.setColor(Qt::black);
        TerminalSession s;
        TerminalView v(w.contentItem());
        v.setSize(QSizeF(400, 120));
        v.setSessionObject(&s);
        // full block, right rounded cap, left triangle cap; red on default background
        s.start("/bin/sh", {"-c", "printf '\\033[31m\\342\\226\\210\\356\\202\\264\\356\\202\\262'; sleep 2"}, QDir::tempPath());
        w.show();
        QTRY_VERIFY(s.cell(0, 2).text == QString(QChar(0xE0B2)));
        const QRectF c0 = v.cellRect(0, 0), c1 = v.cellRect(0, 1), c2 = v.cellRect(0, 2);
        const QImage img = w.grabWindow();
        const QColor red = TerminalSession::paletteColor(1);
        auto px = [&](qreal x, qreal y) { return img.pixelColor(int(x), int(y)); };
        auto isRed = [&](const QColor &c) { return qAbs(c.red() - red.red()) < 40 && qAbs(c.green() - red.green()) < 40 && qAbs(c.blue() - red.blue()) < 40; };
        // the block covers the whole cell, including the line-spacing rows at top and bottom
        QVERIFY(isRed(px(c0.center().x(), c0.top() + 0.5)));
        QVERIFY(isRed(px(c0.center().x(), c0.bottom() - 1)));
        // rounded cap: filled at its flat left edge mid-height, empty in its top-right corner
        QVERIFY(isRed(px(c1.left() + 1, c1.center().y())));
        QVERIFY(!isRed(px(c1.right() - 1, c1.top() + 1)));
        // left triangle: filled at the right edge near the top, empty at the left edge near the top
        QVERIFY(isRed(px(c2.right() - 1, c2.top() + 1)));
        QVERIFY(!isRed(px(c2.left() + 1, c2.top() + 1)));
    }
    void shellKeysAreNotAppShortcuts() {
        // Which keys the window takes in a terminal is decided in the list of commands: "all" and "always" ones do.
        QFile f(QStringLiteral(MAIN_QML));
        QVERIFY(f.open(QIODevice::ReadOnly));
        static const QRegularExpression command("\\{ id: \"([^\"]+)\", title: \"[^\"]*\", keys: \\[([^\\]]*)\\], where: \"(\\w+)\"");
        QSet<QString> ids;
        QStringList taken;
        for (auto it = command.globalMatch(QString::fromUtf8(f.readAll())); it.hasNext();) {
            const auto m = it.next();
            QVERIFY2(!ids.contains(m.captured(1)), qPrintable(m.captured(1)));
            ids << m.captured(1);
            if (m.captured(3) == "all" || m.captured(3) == "always" || m.captured(3) == "terminal")
                for (const QString &k : m.captured(2).split(',', Qt::SkipEmptyParts)) taken << k.trimmed().remove('"');
        }
        QVERIFY(ids.size() > 80);
        for (const char *k : {"Ctrl+P", "Ctrl+Shift+P", "Ctrl+`", "Ctrl+Shift+W", "Ctrl+Tab", "Ctrl+Shift+5"}) QVERIFY2(taken.contains(k), k);
        for (const QString &k : taken) {
            if (QStringList{"Ctrl+P", "Ctrl+B", "Ctrl+Q", "Ctrl+Tab", "Ctrl+PgDown", "Ctrl+PgUp"}.contains(k)) continue;
            static const QRegularExpression shell("^((Shift\\+)?F([2-9]|1\\d)|(Ctrl|Alt)\\+[A-Z\\[\\]\\\\/]|[^+]+)$");
            QVERIFY2(k == "F1" || !shell.match(k).hasMatch(), qPrintable(k));
        }
        // The rest goes to the shell; the desktop's keys don't.
        TerminalView v;
        TerminalSession s;
        v.setSessionObject(&s);
        QKeyEvent ctrlW(QEvent::KeyPress, Qt::Key_W, Qt::ControlModifier, "\x17");
        QCoreApplication::sendEvent(&v, &ctrlW);
        QVERIFY(ctrlW.isAccepted());
        QKeyEvent super(QEvent::KeyPress, Qt::Key_W, Qt::MetaModifier, "w");
        QCoreApplication::sendEvent(&v, &super);
        QVERIFY(!super.isAccepted());
        const qreal size = v.fontSize();   // zoom is the terminal's own
        QKeyEvent zoom(QEvent::KeyPress, Qt::Key_Equal, Qt::ControlModifier, QString());
        QCoreApplication::sendEvent(&v, &zoom);
        QVERIFY(v.fontSize() > size);
    }
};
QTEST_MAIN(TstTerminal)
#include "tst_terminal.moc"
