#include <QtTest>
#include <QImage>
#include <QPainter>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include "brackets.h"
#include "codeview.h"
#include "colorscheme.h"
#include "document.h"
#include "editorgroup.h"
#include "highlighter.h"
#include "indent.h"
#include "minimap.h"
#include "openfile.h"
#include "prefs.h"
#include "terminallist.h"
#include "terminalsession.h"
#include "tokyotheme.h"
#include "workspace.h"

static void put(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

class TstPolish : public QObject {
    Q_OBJECT
    QTemporaryDir m_home;
private slots:
    void initTestCase() {
        QCoreApplication::setOrganizationName("EditoriTest");
        QCoreApplication::setApplicationName("tst_polish");
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, m_home.path());
        qputenv("XDG_STATE_HOME", (m_home.path() + "/state").toUtf8());
    }
    void init() { QSettings().clear(); }

    // ---- indentation ----
    void detects_data() {
        QTest::addColumn<QStringList>("lines");
        QTest::addColumn<bool>("spaces");
        QTest::addColumn<int>("width");
        QTest::addColumn<bool>("found");
        QTest::newRow("two") << QStringList{"a", "  b", "    c", "  d"} << true << 2 << true;
        QTest::newRow("four") << QStringList{"a", "    b", "        c", "", "    d"} << true << 4 << true;
        QTest::newRow("tabs") << QStringList{"a", "\tb", "\t\tc", "  x"} << false << 4 << true;
        QTest::newRow("none") << QStringList{"a", "", "b"} << true << 4 << false;
        QTest::newRow("doc comments") << QStringList{"/**", " * one", " * two", " */", "a", "    b", "    /**", "     * c", "     */"} << true << 4 << true;
    }
    void detects() {
        QFETCH(QStringList, lines); QFETCH(bool, spaces); QFETCH(int, width); QFETCH(bool, found);
        const IndentStyle s = detectIndent(lines);
        QCOMPARE(s.found, found);
        QCOMPARE(s.spaces, spaces);
        QCOMPARE(s.width, width);
    }
    void typingFollowsTheFile() {
        QTemporaryDir dir;
        put(dir.filePath("two.js"), "a {\n  b\n}\n");
        put(dir.filePath("tab.c"), "a {\n\tb\n}\n");
        put(dir.filePath("Makefile"), "x = 1\n");
        Workspace w;
        w.openFolder(dir.path());
        w.openFile(dir.filePath("two.js"));
        QCOMPARE(w.currentFile()->indentName(), QString("Spaces: 2"));
        w.currentFile()->doc()->setCursor({0, 3});
        w.currentFile()->doc()->newline();
        QCOMPARE(w.currentFile()->doc()->line(1), QString("  "));
        w.currentFile()->doc()->indent();
        QCOMPARE(w.currentFile()->doc()->line(1), QString("    "));
        w.openFile(dir.filePath("tab.c"));
        Document *d = w.currentFile()->doc();
        QCOMPARE(w.currentFile()->indentName(), QString("Tabs: 4"));
        d->setCursor({0, 3});
        d->newline();
        d->indent();
        QCOMPARE(d->line(1), QString("\t\t"));
        d->backspace();
        QCOMPARE(d->line(1), QString("\t"));
        d->selectLines(1, 2);
        d->indent();
        QCOMPARE(d->line(2), QString("\t\tb"));
        d->outdent();
        QCOMPARE(d->line(2), QString("\tb"));
        w.openFile(dir.filePath("Makefile"));
        QCOMPARE(w.currentFile()->indentName(), QString("Tabs: 4"));
        w.prefs()->setIndent("8");
        QCOMPARE(w.currentFile()->indentName(), QString("Tabs: 8"));   // Makefiles need tabs
        w.openFile(dir.filePath("two.js"));
        QCOMPARE(w.currentFile()->indentName(), QString("Spaces: 8"));
        w.openFile(dir.filePath("Makefile"));
        w.currentFile()->chooseIndent(true, 3);
        w.prefs()->setIndent("auto");
        QCOMPARE(w.currentFile()->indentName(), QString("Spaces: 3"));   // a choice for one file stays
    }

    void indentationFollowsLanguageAndReloads() {
        QTemporaryDir dir;
        Workspace w;
        w.openFolder(dir.path());
        w.newFile();
        QCOMPARE(w.currentFile()->indentName(), QString("Spaces: 4"));
        w.currentFile()->setLanguage("Go");
        QCOMPARE(w.currentFile()->indentName(), QString("Tabs: 4"));
        w.newFile();
        QVERIFY(w.saveFileAs(w.currentFile(), dir.filePath("Makefile")));
        QCOMPARE(w.currentFile()->indentName(), QString("Tabs: 4"));
        put(dir.filePath("a.js"), "a\n    b\n        c\n");
        w.openFile(dir.filePath("a.js"));
        QCOMPARE(w.currentFile()->indentName(), QString("Spaces: 4"));
        put(dir.filePath("a.js"), "a\n  b\n    c\n");
        w.currentFile()->reloadFromDisk();
        QCOMPARE(w.currentFile()->indentName(), QString("Spaces: 2"));
    }

    // ---- brackets ----
    void bracketsMatch() {
        Document d;
        Highlighter h(&d);
        h.setDefinitionByName("C++");
        d.setText("f(a[1], \")\") {\n  // }\n  g();\n}\n");
        QCOMPARE(findBrackets(&d, &h, {0, 1}).waitingFor, 0);   // can't tell strings apart yet
        h.advance(99, 5000);
        BracketPair b = findBrackets(&d, &h, {0, 1});
        QVERIFY(b.ok);
        QVERIFY(b.close == (TextPos{0, 11}));   // not the one in the string
        b = findBrackets(&d, &h, {0, 13});
        QVERIFY(b.ok && b.close == (TextPos{3, 0}));   // not the one in the comment
        b = findBrackets(&d, &h, {3, 1});           // just after a closer
        QVERIFY(b.ok && b.open == (TextPos{0, 13}));
        QVERIFY(!findBrackets(&d, &h, {2, 1}).ok);
        d.setText("((");
        h.advance(99, 5000);
        QVERIFY(!findBrackets(&d, &h, {0, 0}).ok);
        d.setText("");
        QVERIFY(!findBrackets(&d, &h, {0, 0}).ok);
    }
    void unmatchedBracketInHugeFileIsQuick() {
        Document d;
        Highlighter h(&d);
        h.setDefinitionByName("C++");
        d.setText("{\n" + QString("  int x = f(1);\n").repeated(200000));
        QElapsedTimer t; t.start();
        QVERIFY(!findBrackets(&d, &h, {0, 0}).ok);
        QVERIFY2(t.elapsed() < 50, qPrintable(QString::number(t.elapsed())));
        QVERIFY(h.highlightedLineCount() == 0);   // left to the background
    }
    void bracketsInMinifiedLinesAreQuick() {
        Document d;
        Highlighter h(&d);
        h.setDefinitionByName("JavaScript");
        d.setText("{\n" + (QString("a={b:[1,'x'],c:(2)};").repeated(450) + "\n").repeated(40));
        h.advance(100, 60000);
        QElapsedTimer t; t.start();
        QVERIFY(!findBrackets(&d, &h, {0, 0}).ok);
        QVERIFY2(t.elapsed() < 150, qPrintable(QString::number(t.elapsed())));
    }
    void farAwayLinesAreHighlightedInSlices() {
        OpenFile f;
        f.setLanguage("C++");
        f.doc()->setText(QString("  int x = f(1); // note\n").repeated(30000));
        CodeView v;
        v.setSize(QSizeF(400, 300));
        v.setDocumentObject(f.doc());
        v.setHighlighterObject(f.hl());
        v.restoreView(29000, 0, 29000 * v.lineHeight());
        QImage img(400, 300, QImage::Format_ARGB32_Premultiplied);
        QPainter p(&img);
        QElapsedTimer t; t.start();
        v.paint(&p);
        QVERIFY2(t.elapsed() < 300, qPrintable(QString::number(t.elapsed())));
        QVERIFY(!f.hl()->ready(29000));
        QSignalSpy spy(f.hl(), &Highlighter::progressed);
        QTRY_VERIFY_WITH_TIMEOUT(f.hl()->ready(29000), 30000);
        QTRY_VERIFY(spy.size() > 0);
    }
    void jumpsBetweenBrackets() {
        OpenFile f;
        f.doc()->setText("a (b\nc)");
        CodeView v;
        v.setSize(QSizeF(400, 300));
        v.setDocumentObject(f.doc());
        v.claimCursors();
        f.doc()->setCursor({0, 2});
        QVERIFY(v.runAction("jumpToBracket"));
        QVERIFY(f.doc()->primary().pos == (TextPos{1, 1}));
        QVERIFY(v.runAction("jumpToBracket"));
        QVERIFY(f.doc()->primary().pos == (TextPos{0, 2}));
    }

    // ---- minimap ----
    void minimapFollowsAndDrives() {
        OpenFile f;
        f.doc()->setText(QString("line of code\n").repeated(2000));
        CodeView v;
        v.setSize(QSizeF(500, 400));
        v.setDocumentObject(f.doc());
        MiniMap m;
        m.setSize(QSizeF(90, 400));
        m.setViewObject(&v);
        QCOMPARE(m.offset(), 0.0);
        QCOMPARE(m.slider().y(), 0.0);
        v.setContentY(1e9);
        QVERIFY(qAbs(m.offset() - (2001 * MiniMap::kLine - 400)) < 0.01);
        QVERIFY(m.slider().y() < 400);
        // Dragging the slider by n pixels moves it by n pixels, however long the file.
        v.setContentY(0);
        QMouseEvent press(QEvent::MouseButtonPress, {40, 5}, {40, 5}, Qt::LeftButton, Qt::LeftButton, {});
        QCoreApplication::sendEvent(&m, &press);
        QMouseEvent move(QEvent::MouseMove, {40, 105}, {40, 105}, Qt::NoButton, Qt::LeftButton, {});
        QCoreApplication::sendEvent(&m, &move);
        QVERIFY2(qAbs(m.slider().y() - 100) < 1, qPrintable(QString::number(m.slider().y())));
        QVERIFY(v.contentY() > 1000);
    }

    // ---- settings ----
    void prefsAreRememberedAndReset() {
        { Prefs p; p.setFontSize(14); p.setMinimap(false); p.setIndent("tab"); p.setScrollSpeed(99); }
        Prefs p;
        QCOMPARE(p.fontSize(), 14.0);
        QCOMPARE(p.minimap(), false);
        QCOMPARE(p.indent(), QString("tab"));
        QCOMPARE(p.scrollSpeed(), 5.0);
        QSignalSpy spy(&p, &Prefs::minimapChanged);
        p.reset();
        QCOMPARE(spy.size(), 1);
        QCOMPARE(Prefs().fontSize(), 11.0);
    }

    // ---- colours ----
    void wallpaperColoursReachCodeAndTerminal() {
        const QColor keyword = TokyoTheme::color(TokyoTheme::Keyword), red = TerminalSession::paletteColor(1);
        put(m_home.path() + "/state/newshell/palette.json", "{\"source\": \"#ff8a3d\"}");
        Workspace w;
        w.colorScheme()->refresh();
        QTRY_VERIFY(w.colorScheme()->fromWallpaper());
        QTRY_VERIFY(w.colorScheme()->colors().value("blue").value<QColor>().hue() < 60);
        QTest::qWait(600);
        QVERIFY(TokyoTheme::color(TokyoTheme::Keyword) != keyword);
        QVERIFY(TerminalSession::paletteColor(1) != red);
        // They lean but stay distinct: strings green, numbers orange.
        QVERIFY(TokyoTheme::color(TokyoTheme::String).hue() > 60);
        w.colorScheme()->setMode("tokyonight");
        QTRY_COMPARE(TokyoTheme::color(TokyoTheme::Keyword).name(), keyword.name());
        QCOMPARE(TerminalSession::paletteColor(1).name(), red.name());
        QDir(m_home.path() + "/state/newshell").removeRecursively();
    }

    // ---- sessions ----
    void sessionRoundTrip() {
        QTemporaryDir dir;
        for (const char *n : {"a.txt", "b.txt", "c.txt", "gone.txt"}) put(dir.filePath(n), "1\n2\n3\n");
        {
            Workspace w;
            w.openFolder(dir.path());
            QVERIFY(!w.restoreSession());
            w.openFile(dir.filePath("a.txt"));
            w.openFile(dir.filePath("gone.txt"));
            w.openFile(dir.filePath("b.txt"));
            w.newFile();
            w.activateTab(0, 2);
            w.splitRight();
            w.openFile(dir.filePath("c.txt"), true);
            w.saveSession({QVariantList{QVariantMap{{"line", 2}, {"col", 1}, {"y", 40}}, {}, QVariantMap{{"line", 1}}}, QVariantList{}}, {{"sidebar", 300}});
        }
        QFile::remove(dir.filePath("gone.txt"));
        Workspace w;
        w.openFolder(dir.path());
        QVERIFY(w.restoreSession());
        QCOMPARE(w.groupCount(), 2);
        QCOMPARE(w.group(0)->count(), 2);   // no untitled, no deleted file
        QCOMPARE(w.group(0)->currentFile()->name(), QString("b.txt"));
        QCOMPARE(w.group(1)->count(), 2);
        QCOMPARE(w.currentFile()->name(), QString("c.txt"));
        QVERIFY(w.group(1)->isPreview(1));
        QCOMPARE(w.sessionUi().value("sidebar").toInt(), 300);
        QCOMPARE(w.takeView(0, w.group(0)->fileAt(0)).value("line").toInt(), 2);
        QVERIFY(w.takeView(0, w.group(0)->fileAt(0)).isEmpty());
        QVERIFY(w.notice().isEmpty());
    }
    void switchingFoldersSwapsTabsButKeepsUnsavedWork() {
        QTemporaryDir one, two;
        put(one.filePath("a.txt"), "a\n"); put(one.filePath("b.txt"), "b\n");
        put(two.filePath("x.txt"), "x\n");
        Workspace w;
        w.openFolder(one.path());
        w.openFile(one.filePath("a.txt"));
        w.openFile(one.filePath("b.txt"));
        w.currentFile()->doc()->type("unsaved ");
        w.saveSession({}, {});
        w.switchFolder(two.path());
        QCOMPARE(w.rootPath(), two.path());
        QCOMPARE(w.group(0)->count(), 1);
        QCOMPARE(w.currentFile()->doc()->text(), QString("unsaved b\n"));
        w.openFile(two.filePath("x.txt"));
        w.saveSession({}, {});
        w.switchFolder(one.path());
        QCOMPARE(w.group(0)->count(), 2);   // b (still unsaved, not opened twice) and a again
        QVERIFY(w.modifiedFiles().size() == 1);
        w.prefs()->setRestoreSession(false);
        w.switchFolder(two.path());
        QCOMPARE(w.group(0)->count(), 2);   // turned off: tabs are left alone
    }
    void openingOneFileLeavesTheSessionAlone() {
        QTemporaryDir dir;
        for (const char *n : {"a.txt", "b.txt", "c.txt"}) put(dir.filePath(n), "x\n");
        { Workspace w; w.openFolder(dir.path()); w.openFile(dir.filePath("a.txt")); w.openFile(dir.filePath("b.txt")); w.saveSession({}, {}); }
        { Workspace w; w.openFromCommandLine(dir.filePath("c.txt")); w.saveSession({}, {}); }
        Workspace w;
        w.openFolder(dir.path());
        QVERIFY(w.restoreSession());
        QCOMPARE(w.group(0)->count(), 2);
    }
    void leftoversDontJoinTheNextFoldersSession() {
        QTemporaryDir one, two;
        put(one.filePath("a.txt"), "a\n");
        put(two.filePath("x.txt"), "x\n");
        { Workspace w; w.openFolder(one.path()); w.openFile(one.filePath("a.txt")); w.currentFile()->doc()->type("!");
          w.switchFolder(two.path()); w.openFile(two.filePath("x.txt")); QCOMPARE(w.group(0)->count(), 2); w.saveSession({}, {}); }
        Workspace w;
        w.openFolder(two.path());
        QVERIFY(w.restoreSession());
        QCOMPARE(w.group(0)->count(), 1);
    }
    void brokenSessionFileIsIgnored() {
        QTemporaryDir dir;
        put(dir.filePath("a.txt"), "a\n");
        { Workspace w; w.openFolder(dir.path()); w.openFile(dir.filePath("a.txt")); w.saveSession({}, {}); }
        QDir s(m_home.path() + "/state/editori/sessions");
        for (const QString &n : s.entryList(QDir::Files)) put(s.filePath(n), "{\"groups\":[{\"tabs\":[7,{\"path\":3}],\"current\":99},5],\"active\":-4");
        Workspace w;
        w.openFolder(dir.path());
        QVERIFY(!w.restoreSession());
        for (const QString &n : s.entryList(QDir::Files)) put(s.filePath(n), "{\"groups\":[{\"tabs\":[7,{\"path\":3}],\"current\":99},5],\"active\":-4}");
        QVERIFY(!w.restoreSession());
        QCOMPARE(w.groupCount(), 1);
    }
};
QTEST_MAIN(TstPolish)
#include "tst_polish.moc"
