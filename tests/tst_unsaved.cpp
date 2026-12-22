#include <QtTest>
#include "workspace.h"
#include "openfile.h"
#include "document.h"
#include "editorgroup.h"
#include "prefs.h"
#include "terminalview.h"
#include "terminalsession.h"
#include <QFontDatabase>
#include <QPainter>
#include <QRawFont>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryDir>

static void put(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(text);
}
static QByteArray read(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<none>");
}

class TstUnsaved : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> m_state;
    QStringList stored() const {
        QStringList l;
        QDirIterator it(m_state->path(), QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) { it.next(); if (it.fileName().size() == 40) l << it.filePath(); }
        return l;
    }
private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("EditoriTest");
        QCoreApplication::setApplicationName("tst_unsaved");
    }
    void init() {
        QSettings().clear();
        m_state = std::make_unique<QTemporaryDir>();
        qputenv("XDG_STATE_HOME", m_state->path().toUtf8());
    }

    void comesBackAfterClosing() {
        QTemporaryDir d;
        put(d.filePath("a.txt"), "one\ntwo\nthree\n");
        put(d.filePath("b.txt"), "b\n");
        {
            Workspace w;
            w.openFolder(d.path());
            w.openFile(d.filePath("a.txt"));
            w.currentFile()->doc()->setCursor({1, 0});
            w.currentFile()->doc()->type("mine ");
            w.openFile(d.filePath("b.txt"));
            w.newFile();
            w.currentFile()->doc()->type("a note");
            w.newFile();   // empty: nothing to keep
            QVERIFY(w.saveSession({QVariantList{QVariantMap{}, QVariantMap{}, QVariantMap{{"line", 0}, {"col", 3}}}, QVariantList{}}, {}));
        }
        QCOMPARE(read(d.filePath("a.txt")), QByteArray("one\ntwo\nthree\n"));
        QCOMPARE(stored().size(), 2);
        QCOMPARE(QFileInfo(stored().first()).permissions() & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
        Workspace w;
        w.openFolder(d.path());
        QVERIFY(w.restoreSession());
        QCOMPARE(w.group(0)->count(), 3);
        OpenFile *a = w.group(0)->fileAt(0), *note = w.group(0)->fileAt(2);
        QCOMPARE(a->doc()->text(), QString("one\nmine two\nthree\n"));
        QVERIFY(a->isModified());
        QCOMPARE(w.notice(), QString());
        QVERIFY(!w.group(0)->fileAt(1)->isModified());
        QVERIFY(note->isUntitled() && note->isModified());
        QCOMPARE(note->name(), QString("Untitled-1"));
        QCOMPARE(note->doc()->text(), QString("a note"));
        QCOMPARE(w.takeView(0, note).value("col").toInt(), 3);
        // Undo gives the file as it is on disk; saving and closing leave nothing behind.
        a->doc()->undo();
        QCOMPARE(a->doc()->text(), QString("one\ntwo\nthree\n"));
        QVERIFY(!a->isModified());
        a->doc()->redo();
        QVERIFY(w.saveFile(a));
        QCOMPARE(read(d.filePath("a.txt")), QByteArray("one\nmine two\nthree\n"));
        w.closeTab(0, 2);
        QVERIFY(w.saveSession({}, {}));
        QCOMPARE(stored().size(), 0);
    }
    void anyDifferenceComesBack_data() {
        QTest::addColumn<QByteArray>("disk");
        QTest::addColumn<QByteArray>("mine");
        const char *texts[] = {"", "a", "a\n", "a\nb", "a\nb\n", "\n", "\n\n", "b\na", "a\nx\nb", "a\na\na\n", "x\na\na"};
        for (const char *x : texts) for (const char *y : texts) if (qstrcmp(x, y))
            QTest::newRow(QByteArray(QByteArray(x) + " -> " + y).replace('\n', '|').constData()) << QByteArray(x) << QByteArray(y);
    }
    void anyDifferenceComesBack() {
        QFETCH(QByteArray, disk);
        QFETCH(QByteArray, mine);
        QTemporaryDir d;
        put(d.filePath("f"), disk);
        OpenFile f;
        QString error;
        QVERIFY(f.load(d.filePath("f"), &error));
        QVERIFY(f.restoreUnsaved(mine, false));
        QCOMPARE(f.doc()->text().toUtf8(), mine);
        QVERIFY(f.isModified());
        f.doc()->undo();
        QCOMPARE(f.doc()->text().toUtf8(), disk);
        QVERIFY(!f.isModified());
    }
    void keepsLineEndingsAndMark() {
        QTemporaryDir d;
        put(d.filePath("f"), "\xEF\xBB\xBFone\r\ntwo\r\n");
        OpenFile f, g;
        QString error;
        QVERIFY(f.load(d.filePath("f"), &error));
        f.doc()->type("x");
        const QByteArray kept = f.fileBytes();
        QCOMPARE(kept, QByteArray("\xEF\xBB\xBFxone\r\ntwo\r\n"));
        QVERIFY(g.load(d.filePath("f"), &error));
        QVERIFY(g.restoreUnsaved(kept, false));
        QCOMPARE(g.fileBytes(), kept);
    }
    void saysWhenTheFileChangedMeanwhile() {
        QTemporaryDir d;
        put(d.filePath("a.txt"), "one\n");
        put(d.filePath("gone.txt"), "gone\n");
        {
            Workspace w;
            w.openFolder(d.path());
            for (const char *n : {"a.txt", "gone.txt"}) { w.openFile(d.filePath(n)); w.currentFile()->doc()->type("mine "); }
            QVERIFY(w.saveSession({}, {}));
        }
        put(d.filePath("a.txt"), "theirs\n");
        QFile::remove(d.filePath("gone.txt"));
        for (int run = 0; run < 2; ++run) {   // still known after another restart
            Workspace w;
            w.openFolder(d.path());
            QVERIFY(w.restoreSession());
            QVERIFY2(w.notice().contains("a.txt") && w.notice().contains("gone.txt"), qPrintable(w.notice()));
            QCOMPARE(w.group(0)->count(), 2);
            QCOMPARE(w.group(0)->fileAt(0)->doc()->text(), QString("mine one\n"));
            QVERIFY(w.group(0)->fileAt(0)->differsOnDisk());
            QCOMPARE(w.group(0)->fileAt(1)->path(), d.filePath("gone.txt"));
            QCOMPARE(w.group(0)->fileAt(1)->doc()->text(), QString("mine gone\n"));
            QVERIFY(w.group(0)->fileAt(1)->isModified());
            QVERIFY(w.saveSession({}, {}));
            if (run == 1) {
                QVERIFY(w.saveFile(w.group(0)->fileAt(1)));
                QCOMPARE(read(d.filePath("gone.txt")), QByteArray("mine gone\n"));
            }
        }
    }
    void unreadableFileGivesTheTextItsOwnTab() {
        QTemporaryDir d;
        put(d.filePath("a.txt"), "one\n");
        { Workspace w; w.openFolder(d.path()); w.openFile(d.filePath("a.txt")); w.currentFile()->doc()->type("mine "); QVERIFY(w.saveSession({}, {})); }
        put(d.filePath("a.txt"), QByteArray("\0\1\2", 3));
        Workspace w;
        w.openFolder(d.path());
        QVERIFY(w.restoreSession());
        QVERIFY(w.currentFile()->isUntitled());
        QCOMPARE(w.currentFile()->name(), QString("a.txt (recovered)"));
        QCOMPARE(w.currentFile()->doc()->text(), QString("mine one\n"));
    }
    void sameFileInTwoGroups() {
        QTemporaryDir d;
        {
            Workspace w;
            w.openFolder(d.path());
            w.newFile();
            w.currentFile()->doc()->type("x");
            w.splitRight();
            QVERIFY(w.saveSession({}, {}));
        }
        Workspace w;
        w.openFolder(d.path());
        QVERIFY(w.restoreSession());
        QCOMPARE(w.groupCount(), 2);
        QCOMPARE(w.group(0)->fileAt(0), w.group(1)->fileAt(0));
    }
    void discardingForgets() {
        QTemporaryDir d;
        put(d.filePath("a.txt"), "one\n");
        {
            Workspace w;
            w.openFolder(d.path());
            w.openFile(d.filePath("a.txt"));
            w.currentFile()->doc()->type("mine ");
            QVERIFY(w.saveSession({}, {}));
            QCOMPARE(stored().size(), 1);
            QVERIFY(!w.saveSession({}, {}, false));
        }
        QCOMPARE(stored().size(), 0);
        Workspace w;
        w.openFolder(d.path());
        QVERIFY(w.restoreSession());
        QVERIFY(!w.currentFile()->isModified());
    }
    void saysWhenItCantKeepThem() {
        QTemporaryDir d;
        put(d.filePath("a.txt"), "one\n");
        Workspace w;
        w.openFolder(d.path());
        w.openFile(d.filePath("a.txt"));
        QVERIFY(w.saveSession({}, {}));
        w.currentFile()->doc()->type("mine ");
        w.prefs()->setKeepUnsaved(false);
        QVERIFY(!w.saveSession({}, {}));
        w.prefs()->setKeepUnsaved(true);
        QVERIFY(w.saveSession({}, {}));
        w.prefs()->setRestoreSession(false);
        QVERIFY(!w.saveSession({}, {}));
        w.prefs()->setRestoreSession(true);
        Workspace single;   // a file opened on its own has no session
        single.openFromCommandLine(d.filePath("a.txt"));
        single.currentFile()->doc()->type("x");
        QVERIFY(!single.saveSession({}, {}));
        // Nowhere to write
        w.currentFile()->doc()->type("more ");
        qputenv("XDG_STATE_HOME", "/proc/nowhere");
        QVERIFY(!w.saveSession({}, {}));
        qputenv("XDG_STATE_HOME", m_state->path().toUtf8());
        QVERIFY(w.saveSession({}, {}));
    }
    void secondWindowLeavesTheFirstOnesWorkAlone() {
        QTemporaryDir d;
        put(d.filePath("a.txt"), "one\n");
        Workspace first;
        first.openFolder(d.path());
        first.openFile(d.filePath("a.txt"));
        first.currentFile()->doc()->type("mine ");
        QVERIFY(first.saveSession({}, {}));
        {
            Workspace second;
            second.openFolder(d.path());
            QVERIFY(second.restoreSession());
            QVERIFY(!second.currentFile()->isModified());   // as it is on disk
            QVERIFY(second.saveSession({}, {}));
            second.currentFile()->doc()->type("other ");
            QVERIFY(!second.saveSession({}, {}));           // so closing it asks
        }
        QCOMPARE(stored().size(), 1);
        QVERIFY(first.saveSession({}, {}));
        QCOMPARE(stored().size(), 1);
    }
    void folderTakesItsUnsavedWorkAlong() {
        QTemporaryDir one, two;
        put(one.filePath("a.txt"), "one\n");
        Workspace w;
        w.openFolder(one.path());
        w.openFile(one.filePath("a.txt"));
        w.currentFile()->doc()->type("mine ");
        w.switchFolder(two.path(), w.saveSession({}, {}));
        QCOMPARE(w.group(0)->count(), 0);
        w.newFile();
        w.currentFile()->doc()->type("in two");
        w.switchFolder(one.path(), w.saveSession({}, {}));
        QCOMPARE(w.group(0)->count(), 1);
        QCOMPARE(w.currentFile()->doc()->text(), QString("mine one\n"));
        w.switchFolder(two.path(), w.saveSession({}, {}));
        QCOMPARE(w.currentFile()->doc()->text(), QString("in two"));
    }

    void openTabsDontReplaceStoredWork() {
        QTemporaryDir a, b;
        put(a.filePath("n.txt"), "n\n");
        put(b.filePath("src/x.txt"), "x\n");
        put(b.filePath("src/y.txt"), "y\n");
        {
            Workspace w;
            w.openFolder(b.path());
            w.newFile();
            w.currentFile()->doc()->type("precious");
            for (const char *n : {"src/x.txt", "src/y.txt"}) { w.openFile(b.filePath(n)); w.currentFile()->doc()->type("stored "); }
            QVERIFY(w.saveSession({}, {}));
        }
        Workspace w;
        w.openFromCommandLine(a.filePath("n.txt"));
        w.newFile();
        w.currentFile()->doc()->type("scratch");
        w.openFile(b.filePath("src/x.txt"));
        w.currentFile()->doc()->type("newer ");
        w.openFile(b.filePath("src/y.txt"));   // open but not edited: gets its text
        w.switchFolder(b.path(), w.saveSession({}, {}));
        const auto texts = [&] {
            QStringList l;
            for (int i = 0; i < w.group(0)->count(); ++i) l << w.group(0)->fileAt(i)->name() + "=" + w.group(0)->fileAt(i)->doc()->text().trimmed();
            l.sort();
            return l;
        };
        QCOMPARE(texts(), QStringList({"Untitled-1=scratch", "Untitled-2=precious", "x.txt (recovered)=stored x", "x.txt=newer x", "y.txt=stored y"}));
        w.saveSession({}, {});
        w.saveSession({}, {});
        QVERIFY(stored().size() >= 3);
    }
    void turningTheSettingOnBringsThemBack() {
        QTemporaryDir d;
        put(d.filePath("a.txt"), "one\n");
        { Workspace w; w.openFolder(d.path()); w.openFile(d.filePath("a.txt")); w.currentFile()->doc()->type("mine "); QVERIFY(w.saveSession({}, {})); }
        Workspace w;
        w.prefs()->setRestoreSession(false);
        w.openFolder(d.path());
        QVERIFY(!w.restoreSession());
        QVERIFY(w.saveSession({}, {}));
        QCOMPARE(stored().size(), 1);
        w.prefs()->setRestoreSession(true);
        QVERIFY(w.saveSession({}, {}));
        QCOMPARE(stored().size(), 1);
        QCOMPARE(w.currentFile()->doc()->text(), QString("mine one\n"));
    }
    void oddTextComesBackToo() {
        QTemporaryDir d;
        const QString odd = QString("a") + QChar(0) + "b";
        { Workspace w; w.openFolder(d.path()); w.newFile(); w.currentFile()->doc()->type(odd); QVERIFY(w.saveSession({}, {})); }
        Workspace w;
        w.openFolder(d.path());
        QVERIFY(w.restoreSession());
        QCOMPARE(w.currentFile()->doc()->text(), odd);
    }
    void unreadableTextIsNotDeleted() {
        QTemporaryDir d;
        put(d.filePath("a.txt"), "one\n");
        { Workspace w; w.openFolder(d.path()); w.openFile(d.filePath("a.txt")); w.currentFile()->doc()->type("mine "); QVERIFY(w.saveSession({}, {})); }
        const QString kept = stored().first();
        QVERIFY(QFile::remove(kept));
        QVERIFY(QDir().mkpath(kept));   // can't be opened, whoever runs this
        Workspace w;
        w.openFolder(d.path());
        QVERIFY(w.restoreSession());
        QVERIFY2(w.notice().contains("a.txt") && w.notice().contains("unread-"), qPrintable(w.notice()));
        w.saveSession({}, {});
        QVERIFY(QFileInfo::exists(QFileInfo(kept).path() + "/unread-" + QFileInfo(kept).fileName()));
    }
    void damagedSessionKeepsTheTexts() {
        QTemporaryDir d;
        { Workspace w; w.openFolder(d.path()); w.newFile(); w.currentFile()->doc()->type("note"); QVERIFY(w.saveSession({}, {})); }
        const QString dir = QFileInfo(stored().first()).path();
        put(dir + ".json", "{ \"gro");
        Workspace w;
        w.openFolder(d.path());
        w.restoreSession();
        w.saveSession({}, {});
        QCOMPARE(QDir(dir).entryList({"unread-*"}).size(), 1);
    }
    void oddLocksAreTakenOver() {
        QTemporaryDir d;
        put(d.filePath("a.txt"), "one\n");
        { Workspace w; w.openFolder(d.path()); w.openFile(d.filePath("a.txt")); w.currentFile()->doc()->type("mine "); QVERIFY(w.saveSession({}, {})); }
        const QString lock = QFileInfo(stored().first()).path() + ".json.lock";
        for (const QByteArray &left : {QByteArray(), QByteArray("4194000\neditori\nold-name\n\n\n"), QByteArray("4194000\neditori\n") + QSysInfo::machineHostName().toUtf8() + "\n\n\n"}) {
            put(lock, left);
            Workspace w;
            w.openFolder(d.path());
            QVERIFY(w.restoreSession());
            QVERIFY2(w.currentFile()->isModified(), left);
            Workspace second;   // a live one isn't, and says so
            second.openFolder(d.path());
            second.restoreSession();
            QVERIFY(!second.currentFile()->isModified());
            QVERIFY(second.notice().contains("another Editori window"));
            QVERIFY(w.saveSession({}, {}));
        }
    }

    // Icons in the terminal wider than their cell
    void wideIconsAreNotCut() {
        QQuickWindow w;
        w.resize(400, 200);
        TerminalView v(w.contentItem());
        v.setSize(QSizeF(400, 200));
        TerminalSession s;
        v.setSessionObject(&s);
        // The same icon twice: before an empty cell with a background, and before one without
        s.start("/bin/sh", {"-c", "printf '\\033[42;30m\\357\\200\\225 \\033[0m\\n\\033[30m\\357\\200\\225 \\033[0m'; sleep 5"}, QDir::tempPath());
        w.show();
        QTRY_VERIFY(!s.cell(1, 0).text.isEmpty());
        // Without a font for it a box is drawn instead, too faint to measure
        const QStringList families = QFontDatabase::families();
        if (std::none_of(families.begin(), families.end(), [](const QString &f) { return QRawFont::fromFont(QFont(f)).supportsCharacter(uint(0xf015)); }))
            QSKIP("No font here has the icon");
        auto ink = [&](int row) {   // how far right the icon's own colour reaches
            QImage img(400, 200, QImage::Format_RGB32);
            img.fill(row == 0 ? s.cell(0, 1).bg : QColor(Qt::white));
            QPainter p(&img);
            v.paint(&p);
            p.end();
            const QRect r = v.cellRect(row, 0, 3).toRect();
            const QColor icon = s.cell(row, 0).fg;
            int right = -1;
            for (int y = r.top(); y < r.bottom(); ++y)
                for (int x = r.left(); x < r.right(); ++x) {
                    const QColor c = img.pixelColor(x, y);
                    if (qAbs(c.red() - icon.red()) + qAbs(c.green() - icon.green()) + qAbs(c.blue() - icon.blue()) < 60) right = qMax(right, x - r.left());
                }
            return right;
        };
        QVERIFY(ink(1) > 0);
        QVERIFY(qAbs(ink(0) - ink(1)) <= 1);
    }
};
QTEST_MAIN(TstUnsaved)
#include "tst_unsaved.moc"
