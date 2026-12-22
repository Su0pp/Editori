#include <QtTest>
#include "tasks.h"
#include "termlinks.h"
#include "terminallist.h"
#include "terminalview.h"
#include "workspace.h"
#include "openfile.h"
#include "document.h"
#include "prefs.h"
#include "tasklists.h"
#include <QQuickWindow>
#include <QStandardPaths>
#include <csignal>
#include <QTemporaryDir>

using TermLinks::Link;

static void put(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(text);
}
static QString command(const QVector<Tasks::Task> &l, const QString &name)
{
    for (const auto &t : l) if (t.name == name) return t.command;
    return {};
}
// Every reading of the text at the marked place: "path|line|col|covered text"
static QStringList readings(QString text)
{
    const int pos = text.indexOf(QChar(0xA7));   // §
    text.remove(pos, 1);
    QStringList out;
    for (const Link &l : TermLinks::at(text, pos))
        out << QStringLiteral("%1|%2|%3|%4").arg(l.target).arg(l.line).arg(l.col).arg(text.mid(l.start, l.length));
    return out;
}
static QString allText(const TerminalSession *s)
{
    QString t;
    for (int r = -s->scrollbackLines(); r < s->rows(); ++r) t += s->lineText(r) + QLatin1Char('\n');
    return t;
}

class TstTasks : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        qputenv("SHELL", "/bin/sh");
        QCoreApplication::setOrganizationName("EditoriTest");
    }

    // ----- links -----
    void findsUrls_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("target");
        QTest::newRow("plain") << "see https://ex§ample.com/a?b=c&d#e now" << "https://example.com/a?b=c&d#e";
        QTest::newRow("full stop") << "Go to https://exam§ple.com/a." << "https://example.com/a";
        QTest::newRow("in brackets") << "(https://exam§ple.com/a)," << "https://example.com/a";
        QTest::newRow("own brackets") << "https://en.wikipedia.org/wiki/A§_(b)" << "https://en.wikipedia.org/wiki/A_(b)";
        QTest::newRow("localhost") << "  Local: http://local§host:5173/" << "http://localhost:5173/";
    }
    void findsUrls() {
        QFETCH(QString, text);
        QFETCH(QString, target);
        const int pos = text.indexOf(QChar(0xA7));
        text.remove(pos, 1);
        const auto l = TermLinks::at(text, pos);
        QCOMPARE(l.size(), 1);
        QCOMPARE(l.first().kind, Link::Url);
        QCOMPARE(l.first().target, target);
    }
    void findsFiles_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("reading");
        QTest::newRow("gcc") << "src/ma§in.cpp:12:5: error: no" << "src/main.cpp|12|5|src/main.cpp:12:5";
        QTest::newRow("on the number") << "src/main.cpp:1§2:5: error: no" << "src/main.cpp|12|5|src/main.cpp:12:5";
        QTest::newRow("rustc") << "  --> src/ma§in.rs:3:9" << "src/main.rs|3|9|src/main.rs:3:9";
        QTest::newRow("grep") << "a.txt§:7:some text" << "a.txt|7|0|a.txt:7";
        QTest::newRow("grep without numbers") << "a.t§xt:some" << "a.txt|0|0|a.txt";
        QTest::newRow("tsc") << "src/a§.ts(4,2): error TS1" << "src/a.ts|4|2|src/a.ts(4,2)";
        QTest::newRow("node") << "    at f (/x/a§.js:10:3)" << "/x/a.js|10|3|/x/a.js:10:3";
        QTest::newRow("python") << "  File \"/x/my f§ile.py\", line 8, in f" << "/x/my file.py|8|0|/x/my file.py\", line 8";
        QTest::newRow("quoted with spaces") << "cannot open 'my §file.txt'" << "my file.txt|0|0|my file.txt";
        QTest::newRow("route folder") << "app/(shop)/[i§d]/page.tsx" << "app/(shop)/[id]/page.tsx|0|0|app/(shop)/[id]/page.tsx";
        QTest::newRow("in brackets") << "(see README§.md)." << "README.md|0|0|README.md";
        QTest::newRow("option") << "--config=conf/a§.json" << "conf/a.json|0|0|conf/a.json";
        QTest::newRow("node module") << "    at file:///x/a%20§b.mjs:10:3" << "/x/a b.mjs|10|3|file:///x/a%20b.mjs:10:3";
        QTest::newRow("tree") << QString::fromUtf8("├──ma§in.c") << "main.c|0|0|main.c";
    }
    void findsFiles() {
        QFETCH(QString, text);
        QFETCH(QString, reading);
        const QStringList all = readings(text);
        QVERIFY2(all.contains(reading), qPrintable(all.join("\n")));
    }
    void positionComesBeforeTheBareName() {
        QCOMPARE(readings("src/ma§in.cpp:12:5: error").first(), QString("src/main.cpp|12|5|src/main.cpp:12:5"));
    }
    void nothingOnSpaces() {
        QVERIFY(readings("a § b").isEmpty());
        QVERIFY(TermLinks::at("abc", 3).isEmpty());
        QVERIFY(TermLinks::at("abc", -1).isEmpty());
        QVERIFY(TermLinks::at("", 0).isEmpty());
    }

    void ctrlClickOpensFileInOutput() {
        QTemporaryDir d;
        put(d.filePath("sub/a b.txt"), "x");
        put(d.filePath("main.cpp"), "x");
        QQuickWindow w;
        w.resize(900, 300);
        TerminalView v(w.contentItem());
        v.setSize(QSizeF(900, 300));
        TerminalSession s;
        v.setSessionObject(&s);
        s.start("/bin/sh", {"-c", "printf 'main.cpp:3:7: error\\nhttps://example.com/x\\nnone.cpp:3:7\\n'; sleep 5"}, d.path());
        w.show();
        QTRY_COMPARE(s.lineText(2), QString("none.cpp:3:7"));
        QSignalSpy files(&v, &TerminalView::fileRequested), urls(&v, &TerminalView::urlRequested);
        const auto at = [&](int row, int col) { return v.cellRect(row, col).center().toPoint(); };
        QTest::mouseClick(&w, Qt::LeftButton, Qt::NoModifier, at(0, 2));
        QCOMPARE(files.size(), 0);
        QTest::mouseClick(&w, Qt::LeftButton, Qt::ControlModifier, at(0, 2));
        QCOMPARE(files.size(), 1);
        QCOMPARE(files.first().at(0).toString(), QFileInfo(d.filePath("main.cpp")).absoluteFilePath());
        QCOMPARE(files.first().at(1).toInt(), 3);
        QCOMPARE(files.first().at(2).toInt(), 7);
        QTest::qWait(500);   // not a double click with the one before
        QTest::mouseDClick(&w, Qt::LeftButton, Qt::ControlModifier, at(0, 2));
        QCOMPARE(files.size(), 2);   // once, not twice
        files.removeLast();
        QTest::mouseClick(&w, Qt::LeftButton, Qt::ControlModifier, at(1, 5));
        QCOMPARE(urls.size(), 1);
        QTest::mouseClick(&w, Qt::LeftButton, Qt::ControlModifier, at(2, 2));   // no such file
        QCOMPARE(files.size(), 1);
        // The pointer resting on it shows how
        QTest::mouseMove(&w, at(0, 3));
        QTRY_COMPARE(v.linkHint(), QString("Ctrl+click to open main.cpp at line 3"));
        QCOMPARE(v.linkRect().left(), v.cellRect(0, 0).left());
        QCOMPARE(v.linkRect().right(), v.cellRect(0, 11).right());
        QTest::mouseMove(&w, at(2, 3));
        QTRY_COMPARE(v.linkHint(), QString());
    }
    void wrappedLinkIsOne() {
        QTemporaryDir d;
        const QString name = "a_rather_long_file_name_that_wraps_around_the_edge.txt";
        put(d.filePath(name), "x");
        QQuickWindow w;
        w.resize(400, 300);
        TerminalView v(w.contentItem());
        v.setAutoResize(false);
        v.setSize(QSizeF(400, 300));
        TerminalSession s;
        s.resize(20, 10);
        v.setSessionObject(&s);
        s.start("/bin/sh", {"-c", "printf '" + name + ":9'; sleep 5"}, d.path());
        w.show();
        QTRY_VERIFY(s.lineText(2).endsWith(":9"));
        QSignalSpy files(&v, &TerminalView::fileRequested);
        for (int row = 0; row < 3; ++row) QTest::mouseClick(&w, Qt::LeftButton, Qt::ControlModifier, v.cellRect(row, 4).center().toPoint());
        QCOMPARE(files.size(), 3);
        QCOMPARE(files.last().at(1).toInt(), 9);
    }
    void programsWithMouseKeepTheirClicks() {
        QTemporaryDir d;
        put(d.filePath("main.cpp"), "x");
        QQuickWindow w;
        w.resize(900, 300);
        TerminalView v(w.contentItem());
        v.setSize(QSizeF(900, 300));
        TerminalSession s;
        v.setSessionObject(&s);
        s.start("/bin/sh", {"-c", "printf 'main.cpp:3\\033[?1000h'; sleep 5"}, d.path());
        w.show();
        QTRY_VERIFY(s.mouseReporting());
        QSignalSpy files(&v, &TerminalView::fileRequested);
        QTest::mouseClick(&w, Qt::LeftButton, Qt::ControlModifier, v.cellRect(0, 2).center().toPoint());
        QCOMPARE(files.size(), 0);
        QTest::mouseClick(&w, Qt::LeftButton, Qt::ControlModifier | Qt::ShiftModifier, v.cellRect(0, 2).center().toPoint());
        QCOMPARE(files.size(), 1);
    }
    void followsTheShellsFolder() {
        QTemporaryDir d;
        put(d.filePath("deep/er/x.txt"), "x");
        TerminalSession s;
        s.start("/bin/sh", {"-c", "cd deep/er; echo in; sleep 5"}, d.path());
        QTRY_COMPARE(s.lineText(0), QString("in"));
        QCOMPARE(s.resolveFile("x.txt", false), QFileInfo(d.filePath("deep/er/x.txt")).canonicalFilePath());
        QCOMPARE(s.resolveFile("a/x.txt", true), QFileInfo(d.filePath("deep/er/x.txt")).canonicalFilePath());   // git diff
        QCOMPARE(s.resolveFile("er", false), QString());
        QCOMPARE(s.resolveFile("/dev/null", true), QString());   // not a regular file
    }
    void findsFileNamedFromElsewhere() {
        QTemporaryDir d;
        put(d.filePath("src/only.cpp"), "x");
        put(d.filePath("a/twice.cpp"), "x");
        put(d.filePath("b/twice.cpp"), "x");
        Workspace ws;
        ws.openFolder(d.path());
        auto *index = ws.fileIndex();
        QTRY_VERIFY(index->property("ready").toBool());
        ws.newTerminal();
        auto *s = qobject_cast<TerminalSession *>(qobject_cast<TerminalList *>(ws.terminals())->current());
        QVERIFY(s);
        QCOMPARE(QFileInfo(s->resolveFile("../src/only.cpp", true)).fileName(), QString("only.cpp"));
        QCOMPARE(QFileInfo(s->resolveFile("only.cpp", true)).fileName(), QString("only.cpp"));
        QCOMPARE(s->resolveFile("only.cpp", false), QString());
        QCOMPARE(s->resolveFile("twice.cpp", true), QString());
    }

    // ----- split panes -----
    void splitSharesTheTab() {
        TerminalList l;
        l.newTerminal(QDir::tempPath());
        l.newTerminal(QDir::tempPath());
        const auto get = [&](int i, int role) { return l.data(l.index(i), role); };
        const int firstTab = get(0, TerminalList::TabRole).toInt();
        QCOMPARE(l.split(0), 1);
        QCOMPARE(l.count(), 3);
        QCOMPARE(l.currentIndex(), 1);
        QCOMPARE(get(1, TerminalList::TabRole).toInt(), firstTab);
        QCOMPARE(get(0, TerminalList::ShareRole).toDouble(), 0.5);
        QCOMPARE(get(1, TerminalList::OffsetRole).toDouble(), 0.5);
        QCOMPARE(get(0, TerminalList::FirstRole).toBool(), true);
        QCOMPARE(get(1, TerminalList::FirstRole).toBool(), false);
        QCOMPARE(get(0, TerminalList::PanesRole).toInt(), 2);
        QCOMPARE(get(2, TerminalList::OffsetRole).toDouble(), 0.0);
        l.moveEdge(0, 0.2);
        QCOMPARE(get(0, TerminalList::ShareRole).toDouble(), 0.7);
        QCOMPARE(get(1, TerminalList::OffsetRole).toDouble(), 0.7);
        l.moveEdge(0, 5);
        QVERIFY(qAbs(get(1, TerminalList::ShareRole).toDouble() - TerminalList::kMinShare) < 1e-9);
        l.moveEdge(1, 0.1);   // the next one is another tab
        QCOMPARE(get(2, TerminalList::ShareRole).toDouble(), 1.0);
        l.movePane(1);
        QCOMPARE(l.currentIndex(), 1);   // stays in the tab
        l.movePane(-1);
        QCOMPARE(l.currentIndex(), 0);
        l.setCurrentIndex(2);
        l.showTab(firstTab);
        QCOMPARE(l.currentIndex(), 0);   // where it was left
        l.close(0);
        QCOMPARE(l.currentIndex(), 0);
        QCOMPARE(get(0, TerminalList::TabRole).toInt(), firstTab);
        QCOMPARE(get(0, TerminalList::ShareRole).toDouble(), 1.0);
        QCOMPARE(get(0, TerminalList::FirstRole).toBool(), true);
    }
    void splitHasALimitAndClosesWhole() {
        TerminalList l;
        l.newTerminal(QDir::tempPath());
        const int tab = l.currentTab();
        l.newTerminal(QDir::tempPath());
        l.setCurrentIndex(0);
        for (int i = 1; i < TerminalList::kMaxPanes; ++i) QVERIFY(l.split(0) > 0);
        QVERIFY(!l.canSplit());
        QCOMPARE(l.split(0), -1);
        QCOMPARE(l.count(), TerminalList::kMaxPanes + 1);
        l.closeTab(tab);
        QCOMPARE(l.count(), 1);
        QCOMPARE(l.currentIndex(), 0);
        l.closeTab(l.currentTab());
        QCOMPARE(l.currentIndex(), -1);
        QCOMPARE(l.currentTab(), -1);
    }
    void splitStartsInTheSameFolder() {
        QTemporaryDir d;
        QDir().mkpath(d.filePath("here"));
        TerminalList l;
        l.newTerminal(d.path());
        auto *a = qobject_cast<TerminalSession *>(l.current());
        QTest::qWait(200);
        a->sendText("cd here; echo ok\r");
        QTRY_VERIFY(allText(a).contains("\nok"));
        l.split(0);
        auto *b = qobject_cast<TerminalSession *>(l.current());
        QTRY_VERIFY(!b->workingDirs().isEmpty());
        QTRY_COMPARE(b->workingDirs().last(), QFileInfo(d.filePath("here")).canonicalFilePath());
    }

    // ----- running -----
    void taskKeepsItsOutput() {
        TerminalList l;
        QSignalSpy ended(&l, &TerminalList::taskEnded);
        l.runTask("a", {"Say hi", "echo \"hi $WHO\"; exit 3", {}, QDir::tempPath(), {{"WHO", "you"}}});
        auto *s = qobject_cast<TerminalSession *>(l.current());
        QCOMPARE(s->taskState(), QString("running"));
        QTRY_COMPARE(ended.size(), 1);
        QCOMPARE(ended.first().at(2).toString(), QString("failed"));
        QCOMPARE(ended.first().at(3).toInt(), 3);
        QCOMPARE(l.count(), 1);
        QVERIFY2(allText(s).contains("hi you"), qPrintable(allText(s)));
        QVERIFY(allText(s).contains("Failed with exit code 3"));
        QCOMPARE(l.data(l.index(0), TerminalList::TabTitleRole).toString(), QString("Say hi"));
        // The same tab for the next run
        l.runTask("a", {"Say hi", "echo again", {}, QDir::tempPath(), {}});
        QCOMPARE(l.count(), 1);
        QTRY_COMPARE(s->taskState(), QString("ok"));
        QVERIFY(allText(s).contains("\nagain"));
        s->sendKey(Qt::Key_A, Qt::NoModifier, "a");
        QTest::qWait(30);
        QCOMPARE(l.count(), 1);
        s->sendKey(Qt::Key_Return, Qt::NoModifier, "\r");
        QTRY_COMPARE(l.count(), 0);
    }
    void runningTaskIsOnlyShown() {
        TerminalList l;
        l.runTask("a", {"Wait", "sleep 20", {}, QDir::tempPath(), {}});
        auto *s = qobject_cast<TerminalSession *>(l.current());
        const qint64 pid = s->pid();
        l.newTerminal(QDir::tempPath());
        l.runTask("a", {"Wait", "sleep 20", {}, QDir::tempPath(), {}});
        QCOMPARE(l.count(), 2);
        QCOMPARE(l.current(), s);
        QCOMPARE(s->pid(), pid);
    }
    void stopsAndRestarts() {
        TerminalList l;
        l.runTask("a", {"Server", "echo up; sleep 30", {}, QDir::tempPath(), {}});
        auto *s = qobject_cast<TerminalSession *>(l.current());
        QTRY_VERIFY(allText(s).contains("\nup"));
        const qint64 pid = s->pid();
        l.restartTask(l.currentTab());
        QTRY_VERIFY(s->isRunning() && s->pid() != pid && s->pid() > 0);
        QTRY_COMPARE(allText(s).count("\nup"), 2);
        l.stopTask(l.currentTab());
        QTRY_COMPARE(s->taskState(), QString("stopped"));
        QVERIFY(allText(s).contains("Stopped"));
        QCOMPARE(l.count(), 1);
    }
    void stopInsists() {   // a program that ignores Ctrl+C and hang-ups
        TerminalList l;
        l.runTask("a", {"Stubborn", "trap '' INT HUP; echo up; while :; do sleep 1; done", {}, QDir::tempPath(), {}});
        auto *s = qobject_cast<TerminalSession *>(l.current());
        QTRY_VERIFY(allText(s).contains("\nup"));
        l.stopTask(l.currentTab());
        QTRY_COMPARE_WITH_TIMEOUT(s->taskState(), QString("stopped"), 9000);
    }
    void stopWaitsForEverythingItStarted() {
        QTemporaryDir d;
        TerminalList l;
        l.runTask("a", {"Family", "(trap '' INT HUP; echo $$ > inner; sh -c 'echo $PPID > child'; while :; do sleep 0.2; done) & echo up; wait", {}, d.path(), {}});
        auto *s = qobject_cast<TerminalSession *>(l.current());
        QTRY_VERIFY(allText(s).contains("\nup") && QFileInfo(d.filePath("child")).size() > 0);
        QFile f(d.filePath("child"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const pid_t child = f.readAll().trimmed().toInt();
        QVERIFY(child > 0 && ::kill(child, 0) == 0);
        l.stopTask(l.currentTab());
        QTRY_COMPARE_WITH_TIMEOUT(s->taskState(), QString("stopped"), 9000);
        // Gone, or ended and only waiting to be collected (in a container there may be nobody to do that)
        const auto alive = [child] {
            QFile stat(QStringLiteral("/proc/%1/stat").arg(child));
            if (!stat.open(QIODevice::ReadOnly)) return false;
            const QByteArray line = stat.readAll();
            const char state = line.mid(line.lastIndexOf(')') + 2, 1).at(0);
            return state != 'Z' && state != 'X';
        };
        QTRY_VERIFY(!alive());
    }
    void nextRunStartsClean() {
        TerminalList l;
        const TerminalSession::Task messy{"Messy", "printf 'one\\ntwo\\033(0\\033[2;3r\\033[4h\\033[?7l\\033]0;unfinished'; exit 1", {}, QDir::tempPath(), {}};
        l.runTask("a", messy);
        auto *s = qobject_cast<TerminalSession *>(l.current());
        QTRY_COMPARE(s->taskState(), QString("failed"));
        QVERIFY2(allText(s).contains("\nFailed with exit code 1. Press Enter to close.\n"), qPrintable(allText(s)));
        l.runTask("a", {"Next", "for i in 1 2 3 4 5 6; do echo line $i; done", {}, QDir::tempPath(), {}});
        QTRY_COMPARE(s->taskState(), QString("ok"));
        QVERIFY2(allText(s).contains("\nline 1\nline 2\nline 3\nline 4\nline 5\nline 6\n"), qPrintable(allText(s)));
    }
    void cutOffLinesAreNoLinks() {
        QQuickWindow w;
        w.resize(900, 300);
        TerminalView v(w.contentItem());
        v.setAutoResize(false);
        v.setSize(QSizeF(900, 300));
        TerminalSession s;
        s.resize(60, 5);
        v.setSessionObject(&s);
        s.start("/bin/sh", {"-c", "echo https://example.com/a/long/address/that/goes/on; for i in 1 2 3 4 5 6; do echo next/line; done; sleep 5"}, QDir::tempPath());
        w.show();
        QTRY_VERIFY(s.scrollbackLines() >= 2);
        s.resize(30, 5);
        v.setScrollOffset(s.scrollbackLines());
        QSignalSpy urls(&v, &TerminalView::urlRequested);
        QTest::mouseClick(&w, Qt::LeftButton, Qt::ControlModifier, v.cellRect(0, 10).center().toPoint());
        QCOMPARE(urls.size(), 0);
        s.resize(60, 5);
        v.setScrollOffset(s.scrollbackLines());
        QTest::mouseClick(&w, Qt::LeftButton, Qt::ControlModifier, v.cellRect(0, 10).center().toPoint());
        QCOMPARE(urls.size(), 1);
        QCOMPARE(urls.first().first().toString(), QString("https://example.com/a/long/address/that/goes/on"));
    }
    void messageAfterFullScreenProgram() {
        TerminalList l;
        l.runTask("a", {"Full", "echo before; printf '\\033[?1049h\\033[?1000h\\033[?25lfull'; exit 1", {}, QDir::tempPath(), {}});
        auto *s = qobject_cast<TerminalSession *>(l.current());
        QTRY_COMPARE(s->taskState(), QString("failed"));
        QVERIFY(!s->altScreen());
        QVERIFY(!s->mouseReporting());
        QVERIFY(allText(s).contains("before"));
        QVERIFY(allText(s).contains("Failed with exit code 1"));
    }
    void missingFolderRunsNothing() {
        TerminalList l;
        QTemporaryDir d;
        l.runTask("a", {"x", "touch " + d.filePath("made"), {}, "/nowhere/at/all", {}});
        auto *s = qobject_cast<TerminalSession *>(l.current());
        QVERIFY(!s->isRunning());
        QCOMPARE(s->taskState(), QString("failed"));
        QVERIFY(!QFile::exists(d.filePath("made")));
    }

    // ----- finding -----
    void plainJsonKeepsStringsAndLines() {
        const QByteArray in = "{ // c\n \"a\": \"x // y, }\", /* z\n */ \"b\": [1, 2, ],\n \"q\": \"\\\"/*\",\n}";
        QJsonParseError e;
        const QJsonDocument doc = QJsonDocument::fromJson(Tasks::plainJson(in), &e);
        QCOMPARE(e.errorString(), QString("no error occurred"));
        QCOMPARE(doc.object().value("a").toString(), QString("x // y, }"));
        QCOMPARE(doc.object().value("q").toString(), QString("\"/*"));
        QCOMPARE(Tasks::plainJson(in).count('\n'), in.count('\n'));
    }
    void readsProjectFiles() {
        QTemporaryDir d;
        put(d.filePath("package.json"), R"({"scripts":{"dev":"vite","build":"x","prebuild":"y","we ird":"z"}})");
        put(d.filePath("pnpm-lock.yaml"), "");
        put(d.filePath("Makefile"), "CC := gcc\nVAR = a\nall: x.o\n\t@echo a:b\nx.o: x.c\n%.o: %.c\n.PHONY: clean\nclean install:\n\trm\nX::= 2\ninclude config.mk\nlast:\nexport FOO\n\nfinal: a\n");
        put(d.filePath("CMakeLists.txt"), "project(a)\nenable_testing()\nset(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)\n"
                                          "qt_add_executable(app main.cpp)\n# add_executable(no x.c)\nadd_executable(${n} y.c)\nadd_executable(z::z ALIAS app)\n");
        put(d.filePath("justfile"), "x := 1\ntest:\n  a\ngreet name:\n  b\n");
        put(d.filePath("Cargo.toml"), "[package]\n");
        QString error;
        const auto l = Tasks::find(d.path(), {d.path(), {}, 1}, &error);
        QCOMPARE(error, QString());
        QCOMPARE(command(l, "pnpm: dev"), QString("pnpm run dev"));
        QCOMPARE(command(l, "pnpm: we ird"), QString("pnpm run 'we ird'"));
        QCOMPARE(command(l, "pnpm: prebuild"), QString());
        QCOMPARE(command(l, "make: all"), QString("make all"));
        QCOMPARE(command(l, "make: last"), QString("make last"));
        QCOMPARE(command(l, "make: final"), QString("make final"));
        QCOMPARE(command(l, "make: install"), QString("make install"));
        for (const char *no : {"make: x.o", "make: CC", "make: VAR", "make: X", "make: include", "make: export", "make: x", "just: x", "just: greet", "cargo: run", "CMake: run no", "CMake: run z"})
            QCOMPARE(command(l, no), QString());
        QCOMPARE(command(l, "just: test"), QString("just test"));
        QCOMPARE(command(l, "cargo: test"), QString("cargo test"));
        QVERIFY(command(l, "CMake: build").startsWith("cmake -S . -B build && cmake --build build --parallel "));
        QVERIFY(command(l, "CMake: run app").endsWith(" && ./build/bin/app"));
        put(d.filePath("build-debug/CMakeCache.txt"), "");
        QVERIFY(command(Tasks::find(d.path(), {d.path(), {}, 1}, &error), "CMake: test").startsWith("cmake --build build-debug --parallel "));
    }
    void readsTaskLists() {
        QTemporaryDir d;
        const QString file = d.filePath("it's a.py");
        const Tasks::Context ctx{d.path(), file, 7};
        put(d.filePath(".editori/tasks.json"), kOwnList);
        put(d.filePath(".vscode/tasks.json"), kVsCodeList);
        QString error;
        const auto l = Tasks::find(d.path(), ctx, &error);
        QCOMPARE(error, QString());
        QCOMPARE(command(l, "One"), QString("run \"${EDITORI_file}\" \"${EDITORI_file}\" ''\"${EDITORI_file}\"'' ${HOME} \"${EDITORI_lineNumber}\""));
        QCOMPARE(l.first().env.value("EDITORI_file"), file);
        QCOMPARE(l.first().shown, "run " + file + " \"" + file + "\" '" + file + "' ${HOME} 7");
        QCOMPARE(l.first().dir, d.filePath("sub"));
        QCOMPARE(l.first().env.value("F"), QString("it's a.py"));
        QCOMPARE(command(l, "echo x"), QString("echo x"));
        QCOMPARE(command(l, "sh"), QString("ls -l 'a b' $HOME"));
        QCOMPARE(command(l, "proc"), QString("ls '$HOME'"));
        QCOMPARE(command(l, "npm: dev"), QString("npm run dev"));
        QCOMPARE(command(l, "lin"), QString("yes"));
        for (const auto &t : l) {
            const bool bad = QStringList{"Ask", "both", "ext"}.contains(t.name);
            QCOMPARE(!t.problem.isEmpty(), bad);
            if (t.name == "proc") QCOMPARE(t.dir, d.filePath("w"));
        }
    }
    void fileNamesCantInjectCommands() {
        QTemporaryDir d;
        const QString file = d.filePath("$(touch pwned)`touch pwned`;touch pwned'\".py");
        const Tasks::Context ctx{d.path(), file, 1};
        for (const QString &c : {QString("printf %s ${file}"), QString("printf %s \"${file}\""), QString("printf %s '${file}'"),
                                 QString("printf %s \"$(printf %s ${file})\""), QString("printf %s \"$(printf %s \"${file}\")\""),
                                 QString("printf %s \"$(printf %s '${file}')\""), QString("printf %s \"`printf %s ${file}`\""),
                                 QString("printf %s \"$( (printf %s ${file}) )\"")}) {
            TerminalSession s;
            s.resize(300, 10);
            QMap<QString, QString> env;
            const QString filled = Tasks::fillIn(c, ctx, d.path(), &env, nullptr);
            s.startTask({"t", filled, "shown", d.path(), env});
            QTRY_COMPARE(s.taskState(), QString("ok"));
            QCOMPARE(s.lineText(1), file);
        }
        QVERIFY(!QFile::exists(d.filePath("pwned")));
    }
    void similarTasksStayApart() {
        QTemporaryDir d;
        const QByteArray lng(70, 'x');
        put(d.filePath(".editori/tasks.json"), "[{\"command\":\"" + lng + " one\"},{\"command\":\"" + lng + " two\"},"
            "{\"name\":\"a\",\"command\":\"1\"},{\"name\":\"a\",\"command\":\"2\"},{\"name\":\"a\",\"command\":\"2\"}]");
        put(d.filePath(".vscode/tasks.json"), "[{\"type\":\"npm\",\"script\":\"dev\",\"path\":\"client\"},{\"type\":\"npm\",\"script\":\"dev\",\"path\":\"server\"}]");
        QString error;
        const auto l = Tasks::find(d.path(), {d.path(), {}, 1}, &error);
        QCOMPARE(l.size(), 7);
        QSet<QString> ids, slotKeys;
        for (const auto &t : l) { ids << t.id; slotKeys << t.slot; }
        QCOMPARE(ids.size(), 7);
        QCOMPARE(slotKeys.size(), 7);
    }
    void quotesOddNames() {
        QCOMPARE(Tasks::shellQuote("a/b-c.d"), QString("a/b-c.d"));
        QCOMPARE(Tasks::shellQuote("foo\n"), QString("'foo\n'"));
        QCOMPARE(Tasks::shellQuote(""), QString("''"));
    }
    void lastFileTaskIsThatFile() {
        QTemporaryDir d;
        put(d.filePath("a.sh"), "echo a\n");
        put(d.filePath("deploy.sh"), "echo deployed\n");
        Workspace ws;
        ws.openFolder(d.path());
        ws.openFile(d.filePath("a.sh"));
        ws.tasks(1);
        QVERIFY(ws.runTask("file\n" + d.filePath("a.sh")));
        ws.openFile(d.filePath("deploy.sh"));
        QCOMPARE(ws.lastTask(1), "file\n" + d.filePath("a.sh"));
        QVERIFY(ws.runTask(ws.lastTask(1)));
        QVERIFY(QFile::remove(d.filePath("a.sh")));
        QCOMPARE(ws.lastTask(1), QString());
    }
    void savingFirstNeverOverwritesOthersChanges() {
        QTemporaryDir d;
        put(d.filePath("n.txt"), "one\n");
        put(d.filePath("Makefile"), "all:\n\ttouch ran\n");
        Workspace ws;
        ws.openFolder(d.path());
        ws.openFile(d.filePath("n.txt"));
        ws.currentFile()->doc()->type("mine ");
        put(d.filePath("n.txt"), "theirs\n");
        QString make;
        for (const QVariant &v : ws.tasks(1)) if (v.toMap().value("name") == "make: all") make = v.toMap().value("id").toString();
        QVERIFY(!ws.runTask(make));
        QVERIFY(ws.notice().contains("n.txt"));
        QFile f(d.filePath("n.txt"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("theirs\n"));
        QCOMPARE(qobject_cast<TerminalList *>(ws.terminals())->count(), 0);
        QVERIFY(ws.currentFile()->isModified());
    }
    void brokenListSaysWhere() {
        QTemporaryDir d;
        put(d.filePath(".editori/tasks.json"), "{\n \"tasks\": [\n  { \"name\" }\n ]\n}");
        QString error;
        QVERIFY(Tasks::find(d.path(), {d.path(), {}, 1}, &error).isEmpty());
        QVERIFY2(error.startsWith(".editori/tasks.json, line 3: "), qPrintable(error));
    }
    void runsThroughTheWorkspace() {
        QTemporaryDir d;
        put(d.filePath("a.sh"), "echo old\n");
        put(d.filePath("Makefile"), "all:\n\techo made\n");
        Workspace ws;
        ws.openFolder(d.path());
        QVERIFY(ws.openFile(d.filePath("a.sh")));
        QCOMPARE(ws.lastTask(1), QString());
        QVariantList l = ws.tasks(1);
        QCOMPARE(l.first().toMap().value("name").toString(), QString("Run a.sh"));
        ws.currentFile()->doc()->type("echo new; ");
        QVERIFY(ws.runTask("file\n" + d.filePath("a.sh")));
        QVERIFY(!ws.currentFile()->isModified());   // saved first
        auto *s = qobject_cast<TerminalSession *>(qobject_cast<TerminalList *>(ws.terminals())->current());
        QTRY_COMPARE(s->taskState(), QString("ok"));
        QVERIFY(allText(s).contains("\nnew\nold"));
        QCOMPARE(ws.lastTask(1), "file\n" + d.filePath("a.sh"));
        QString make;
        for (const QVariant &v : l) if (v.toMap().value("name") == "make: all") make = v.toMap().value("id").toString();
        QVERIFY(ws.runTask(make));
        QCOMPARE(ws.tasks(1).first().toMap().value("id").toString(), make);   // used last, listed first
        QCOMPARE(ws.recentTasks(), QStringList({make, "file\n" + d.filePath("a.sh")}));
        QVERIFY(!ws.runTask("nonsense"));
        QVERIFY(ws.editTasks());
        QVERIFY(ws.currentFile()->path().endsWith("/.editori/tasks.json"));
        bool hello = false;
        for (const QVariant &v : ws.tasks(1)) hello = hello || v.toMap().value("name") == "Hello";
        QVERIFY(hello);   // the example is a valid list
        QCOMPARE(ws.notice(), QString());
    }
};
QTEST_MAIN(TstTasks)
#include "tst_tasks.moc"
