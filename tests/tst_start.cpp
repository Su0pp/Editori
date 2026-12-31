#include <QtTest>
#include "codeview.h"
#include "document.h"
#include "fileindex.h"
#include "gitclone.h"
#include "highlighter.h"
#include "minimap.h"
#include "terminalsession.h"
#include "terminalview.h"
#include "workspace.h"
#include <QClipboard>
#include <QPainter>
#include <QQuickWindow>
#include <QSettings>
#include <QStandardPaths>
#include <QStyleHints>
#include <QTemporaryDir>
#include <sys/stat.h>
#include <unistd.h>

static void put(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(text);
}
static void git(const QString &dir, const QStringList &args)
{
    QProcess p;
    p.setWorkingDirectory(dir);
    p.start("git", QStringList{"-c", "user.name=T", "-c", "user.email=t@example.com"} + args);
    QVERIFY(p.waitForFinished() && p.exitCode() == 0);
}

class TstStart : public QObject {
    Q_OBJECT
    QTemporaryDir m_state;
private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("EditoriTest");
        QCoreApplication::setApplicationName("tst_start");
        qputenv("XDG_STATE_HOME", m_state.path().toUtf8());
    }
    void init() { QSettings().clear(); }

    // ----- clicks, the way Qt delivers them -----
    void clicksInTheEditor() {
        Document d;
        d.setText("int first = second;\nnext line");
        QQuickWindow w;
        w.resize(600, 200);
        CodeView v(w.contentItem());
        v.setSize(QSizeF(600, 200));
        v.setDocumentObject(&d);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto selected = [&] { const Cursor c = d.primary(); return d.buffer().text(c.start(), c.end()); };
        const QPoint at = v.rectAt(0, 6).center().toPoint();
        QTest::mouseClick(&w, Qt::LeftButton, {}, at);
        QCOMPARE(selected(), QString());
        const int pause = QGuiApplication::styleHints()->mouseDoubleClickInterval() + 60;
        QTest::qWait(pause);
        QTest::mouseDClick(&w, Qt::LeftButton, {}, at, 900);
        QCOMPARE(selected(), QString("first"));
        QTest::mouseClick(&w, Qt::LeftButton, {}, at);
        QCOMPARE(selected(), QString("int first = second;\n"));
        QTest::qWait(pause);
        QTest::mouseDClick(&w, Qt::LeftButton, {}, v.rectAt(0, 13).center().toPoint(), 900);   // and it starts over
        QCOMPARE(selected(), QString("second"));
    }
    void clicksInTheTerminal() {
        QQuickWindow w;
        w.resize(600, 200);
        TerminalView v(w.contentItem());
        v.setSize(QSizeF(600, 200));
        TerminalSession s;
        v.setSessionObject(&s);
        s.start("/bin/sh", {"-c", "printf 'some words here'; sleep 5"}, QDir::tempPath());
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTRY_VERIFY(!s.cell(0, 14).text.isEmpty());
        const QPoint at = v.cellRect(0, 6, 1).center().toPoint();
        QTest::mouseDClick(&w, Qt::LeftButton, {}, at, 900);
        QCOMPARE(v.selectedText(), QString("words"));
        QTest::mouseClick(&w, Qt::LeftButton, {}, at);
        QCOMPARE(v.selectedText().trimmed(), QString("some words here"));
    }

    // ----- recent folders -----
    void recentFolders() {
        QTemporaryDir d;
        for (int i = 0; i < 9; ++i) QDir(d.path()).mkdir(QString("p%1").arg(i));
        Workspace w;
        QVERIFY(w.recentFolders().isEmpty());
        for (int i = 0; i < 9; ++i) w.openFolder(d.filePath(QString("p%1").arg(i)));
        const auto names = [](Workspace &x) { QStringList out; for (const QVariant &v : x.recentFolders()) out << v.toMap().value("name").toString(); return out; };
        QCOMPARE(names(w), QStringList({"p7", "p6", "p5", "p4", "p3", "p2"}));   // not the open one
        w.openFolder(d.filePath("p4"));
        QCOMPARE(names(w), QStringList({"p8", "p7", "p6", "p5", "p3", "p2"}));
        QDir(d.path()).rmdir("p7");
        QCOMPARE(names(w), QStringList({"p8", "p6", "p5", "p3", "p2", "p1"}));
        put(d.filePath("elsewhere/a.txt"), "x");
        Workspace alone;   // a single file's folder wasn't asked for
        alone.openFromCommandLine(d.filePath("elsewhere/a.txt"));
        QCOMPARE(names(alone).first(), QString("p4"));
        QVERIFY(!names(alone).contains("elsewhere"));
    }
    void recentFoldersFromOlderVersions() {
        QTemporaryDir d;
        QDir(d.path()).mkdir("old");
        put(m_state.filePath("editori/sessions/0123456789abcdef.json"), "{\"folder\":\"" + d.filePath("old").toUtf8() + "\"}");
        Workspace w;
        QCOMPARE(w.recentFolders().size(), 1);
        QDir(d.path()).mkdir("new");
        w.openFolder(d.filePath("new"));
        QCOMPARE(w.recentFolders().size(), 1);
        QCOMPARE(QSettings().value("recentFolders").toStringList(), QStringList({d.filePath("new"), d.filePath("old")}));
        QFile::remove(m_state.filePath("editori/sessions/0123456789abcdef.json"));
    }

    // ----- cloning -----
    void addresses_data() {
        QTest::addColumn<QString>("typed");
        QTest::addColumn<QString>("address");
        QTest::addColumn<QString>("folder");
        QTest::newRow("https") << " https://github.com/Su0pp/Kuva.git\n" << "https://github.com/Su0pp/Kuva.git" << "Kuva";
        QTest::newRow("short") << "Su0pp/Kuva" << "https://github.com/Su0pp/Kuva" << "Kuva";
        QTest::newRow("page") << "https://github.com/Su0pp/Kuva/tree/main/src?x=1" << "https://github.com/Su0pp/Kuva" << "Kuva";
        QTest::newRow("anchor") << "https://codeberg.org/a/b#readme" << "https://codeberg.org/a/b" << "b";
        QTest::newRow("group") << "https://gitlab.com/a/b/c" << "https://gitlab.com/a/b/c" << "c";
        QTest::newRow("ssh") << "git@github.com:Su0pp/Kuva.git" << "git@github.com:Su0pp/Kuva.git" << "Kuva";
        QTest::newRow("command") << "git clone https://x.org/a.git" << "https://x.org/a.git" << "a";
        QTest::newRow("slash") << "https://x.org/a/" << "https://x.org/a/" << "a";
        QTest::newRow("local") << "/srv/repo/.git" << "/srv/repo/.git" << "repo";
        QTest::newRow("word") << "hello" << "hello" << "";
        QTest::newRow("empty") << "" << "" << "";
        QTest::newRow("up") << "https://x.org/.." << "https://x.org/.." << "";
        QTest::newRow("hidden slash") << "https://x.org/a%2f..%2fb" << "https://x.org/a%2f..%2fb" << "";
    }
    void addresses() {
        QFETCH(QString, typed);
        QTEST(GitClone::address(typed), "address");
        QTEST(GitClone::folderName(typed), "folder");
    }
    void clipboard() {
        const auto of = [](const QString &t) { QGuiApplication::clipboard()->setText(t); return GitClone::fromClipboard(); };
        QCOMPARE(of("https://github.com/Su0pp/Kuva"), QString("https://github.com/Su0pp/Kuva"));
        QCOMPARE(of("git@github.com:a/b.git"), QString("git@github.com:a/b.git"));
        QCOMPARE(of("https://example.com/news/today"), QString());
        QCOMPARE(of("a/b"), QString());
        QCOMPARE(of("secret words"), QString());
    }
    void clones() {
        QTemporaryDir d;
        QDir(d.path()).mkpath("from/thing");
        QDir(d.path()).mkdir("into");
        put(d.filePath("from/thing/a.txt"), "hello");
        const QString from = d.filePath("from/thing");
        git(from, {"init", "-q"});
        git(from, {"add", "."});
        git(from, {"commit", "-qm", "one"});
        GitClone c;
        QSignalSpy done(&c, &GitClone::done);
        QVERIFY(c.start("file://" + from, d.filePath("into")));
        QVERIFY(c.isRunning());
        QVERIFY(!c.start("file://" + from, d.filePath("into")));   // one at a time
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 10000);
        QCOMPARE(done.first().first().toString(), d.filePath("into/thing"));
        QVERIFY(QFileInfo::exists(d.filePath("into/thing/a.txt")));
        QCOMPARE(c.place("/usr/share"), d.filePath("into"));
        QVERIFY(!c.start("file://" + from, d.filePath("into")));   // in the way now
        QVERIFY(c.error().contains("already"));
        QVERIFY(c.start("file://" + d.filePath("from/none"), d.filePath("into")));
        QTRY_VERIFY_WITH_TIMEOUT(!c.isRunning(), 10000);
        QVERIFY2(!c.error().isEmpty() && !c.error().startsWith("fatal"), qPrintable(c.error()));
        QVERIFY(!QFileInfo::exists(d.filePath("into/none")));
        QCOMPARE(done.size(), 1);
    }
    void optionsAreNotAddresses() {
        QTemporaryDir d;
        GitClone c;
        c.start("--upload-pack=touch " + d.filePath("x") + "/y", d.path());
        QTRY_VERIFY_WITH_TIMEOUT(!c.isRunning(), 10000);
        c.start("ext::sh -c touch% " + d.filePath("made") + "/z", d.path());
        QTRY_VERIFY_WITH_TIMEOUT(!c.isRunning(), 10000);
        QVERIFY(QDir(d.path()).isEmpty());
    }
    void stopsCloning() {
        QTemporaryDir d;
        QDir(d.path()).mkdir("bin");
        put(d.filePath("bin/git"), "#!/bin/sh\nprintf 'Receiving objects:  42%% (4/9)\\r' >&2\nexec sleep 30\n");
        ::chmod(d.filePath("bin/git").toUtf8().constData(), 0755);
        const QByteArray path = qgetenv("PATH");
        qputenv("PATH", d.filePath("bin").toUtf8() + ":" + path);
        GitClone c;
        QVERIFY(c.start("https://x.org/a.git", d.path()));
        QTRY_COMPARE(c.progress(), 0.42);
        QCOMPARE(c.step(), QString("Receiving objects"));
        c.cancel();
        QTRY_VERIFY(!c.isRunning());
        QVERIFY(c.error().isEmpty());
        qputenv("PATH", path);
    }

    // ----- what the optimisations must keep -----
    void scanFindsTheSameFiles() {
        QTemporaryDir d;
        for (const char *f : {"a.txt", "sub/b.txt", "sub/.hidden/c", "node_modules/x", "build-debug/y", "ä/ö.txt"}) put(d.filePath(f), "x");
        QCOMPARE(::symlink("a.txt", d.filePath("link.txt").toUtf8().constData()), 0);
        QCOMPARE(::symlink(".", d.filePath("loop").toUtf8().constData()), 0);
        QCOMPARE(::symlink("nowhere", d.filePath("broken").toUtf8().constData()), 0);
        ::mkfifo(d.filePath("pipe").toUtf8().constData(), 0600);
        QCOMPARE(FileIndex::scan(d.path()), QStringList({"a.txt", "link.txt", "sub/.hidden/c", "sub/b.txt", "ä/ö.txt"}));
    }
    void hiddenEditorsComeBack() {   // their pictures are given up while hidden
        Document d;
        Highlighter hl(&d);
        hl.setDefinitionByName("C++");
        d.setText("int a = 1; // note");
        QQuickWindow w;
        w.setColor(Qt::black);
        w.resize(400, 100);
        CodeView v(w.contentItem());
        v.setSize(QSizeF(400, 100));
        v.setDocumentObject(&d);
        v.setHighlighterObject(&hl);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const QImage before = w.grabWindow();
        v.setVisible(false);
        const QImage hidden = w.grabWindow();
        QVERIFY(hidden != before);
        v.setVisible(true);
        QCOMPARE(w.grabWindow(), before);
        v.setVisible(false);
        w.grabWindow();
        d.type("x");
        v.setVisible(true);
        QVERIFY(w.grabWindow() != before);
    }
    void caretBlinksByItself() {
        Document d;
        d.setText("text");
        QQuickWindow w;
        w.resize(400, 100);
        CodeView v(w.contentItem());
        v.setSize(QSizeF(400, 100));
        v.setDocumentObject(&d);
        w.show();
        w.requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        v.forceActiveFocus();
        QCOMPARE(v.caretRects().size(), 1);
        const QImage on = w.grabWindow();
        QTRY_VERIFY(v.caretRects().isEmpty());
        const QImage off = w.grabWindow();
        QRect changed;
        for (int y = 0; y < on.height(); ++y) for (int x = 0; x < on.width(); ++x) if (on.pixel(x, y) != off.pixel(x, y)) changed |= QRect(x, y, 1, 1);
        QTRY_COMPARE(v.caretRects().size(), 1);
        QVERIFY2(!changed.isEmpty() && v.caretRects().first().toAlignedRect().adjusted(-1, -1, 1, 1).contains(changed), qPrintable(QDebug::toString(changed)));
        d.setCursors({Cursor{}, Cursor{{0, 2}, {0, 2}, -1}});
        QCOMPARE(v.caretRects().size(), 2);
    }
    void minimapStripFollows() {   // drawn from the kept strip or anew, it's the same
        Document d;
        QString text;
        for (int i = 0; i < 3000; ++i) text += QString(i % 37, 'x') + "\n";
        d.setText(text);
        QQuickWindow w;
        CodeView v(w.contentItem());
        v.setSize(QSizeF(400, 300));
        v.setDocumentObject(&d);
        MiniMap kept(w.contentItem());
        kept.setSize(QSizeF(100, 300));
        kept.setViewObject(&v);
        const auto shot = [](MiniMap &m) { QImage i(100, 300, QImage::Format_RGB32); i.fill(Qt::black); QPainter p(&i); m.paint(&p); return i; };
        for (qreal y : {0., 120., 900., 20000., 20100., 1e9, 500.}) {
            v.setContentY(y);
            MiniMap fresh(w.contentItem());
            fresh.setSize(QSizeF(100, 300));
            fresh.setViewObject(&v);
            QVERIFY(shot(kept) == shot(fresh));
        }
        const QImage before = shot(kept);
        d.setCursor({int(500 / v.lineHeight()) + 3, 0});
        d.type("yyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyy");
        QVERIFY(shot(kept) != before);
    }
};
QTEST_MAIN(TstStart)
#include "tst_start.moc"
