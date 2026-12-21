#include <QtTest>
#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QImage>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include "document.h"
#include "editorgroup.h"
#include "filepicker.h"
#include "filetreemodel.h"
#include "openfile.h"
#include "workspace.h"

static void put(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}
static QByteArray get(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>");
}

// Stands in for xdg-desktop-portal.
class FakePortal : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.FileChooser")
public:
    uint code = 0;
    QString uri;
    bool hold = false;
    QVariantMap last;
    QString method;
public slots:
    QDBusObjectPath OpenFile(const QString &, const QString &, const QVariantMap &o) { method = "OpenFile"; return answer(o); }
    QDBusObjectPath SaveFile(const QString &, const QString &, const QVariantMap &o) { method = "SaveFile"; return answer(o); }
private:
    QDBusObjectPath answer(const QVariantMap &o)
    {
        last = o;
        QString who = message().service().mid(1);
        who.replace('.', '_');
        const QString path = "/org/freedesktop/portal/desktop/request/" + who + "/" + o.value("handle_token").toString();
        QDBusMessage r = QDBusMessage::createSignal(path, "org.freedesktop.portal.Request", "Response");
        r << code << QVariantMap{{"uris", QStringList{uri}}};
        if (!hold) QTimer::singleShot(20, this, [r] { QDBusConnection("portal").send(r); });
        return QDBusObjectPath(path);
    }
};

class TstFiles : public QObject {
    Q_OBJECT
    QTemporaryDir m_home;
    // On the same file system as the test folders, as the home Trash would be.
    QStringList trashed() const { return QDir(m_home.path() + "/data/Trash/files").entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System); }
private slots:
    void initTestCase() {
        QCoreApplication::setOrganizationName("EditoriTest");
        QCoreApplication::setApplicationName("tst_files");
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, m_home.path());
        qputenv("XDG_STATE_HOME", (m_home.path() + "/state").toUtf8());
        qputenv("XDG_DATA_HOME", (m_home.path() + "/data").toUtf8());
        QDir().mkpath(m_home.path() + "/data");
    }

    void creates() {
        QTemporaryDir dir;
        Workspace w;
        w.openFolder(dir.path());
        QCOMPARE(w.createEntry(dir.path(), "a.txt", false), dir.filePath("a.txt"));
        QCOMPARE(w.createEntry(dir.path(), "x/y/b.txt", false), dir.filePath("x/y/b.txt"));
        QCOMPARE(w.createEntry(dir.path(), "z", true), dir.filePath("z"));
        QVERIFY(QFileInfo(dir.filePath("z")).isDir());
        put(dir.filePath("a.txt"), "keep");
        for (const char *bad : {"a.txt", "", "  ", "..", "../out.txt", "x/../../out.txt"}) {
            w.clearNotice();
            QVERIFY2(w.createEntry(dir.path(), bad, false).isEmpty(), bad);
            QVERIFY2(!w.notice().isEmpty(), bad);
        }
        QCOMPARE(get(dir.filePath("a.txt")), QByteArray("keep"));
    }
    void openTabsFollowARename() {
        QTemporaryDir dir;
        put(dir.filePath("src/a.txt"), "one\n");
        put(dir.filePath("src/deep/b.cpp"), "int x;\n");
        put(dir.filePath("srcs.txt"), "other\n");
        Workspace w;
        w.openFolder(dir.path());
        w.openFile(dir.filePath("srcs.txt"));
        w.openFile(dir.filePath("src/a.txt"));
        OpenFile *a = w.currentFile();
        a->doc()->type("edited ");
        w.splitRight();
        w.openFile(dir.filePath("src/deep/b.cpp"));
        OpenFile *b = w.currentFile();
        QCOMPARE(w.renameEntry(dir.filePath("src"), "lib"), dir.filePath("lib"));
        QCOMPARE(a->path(), dir.filePath("lib/a.txt"));
        QCOMPARE(b->path(), dir.filePath("lib/deep/b.cpp"));
        QCOMPARE(w.group(0)->fileAt(0)->path(), dir.filePath("srcs.txt"));   // only looks alike
        QVERIFY(a->isModified());
        QVERIFY(w.saveFile(a));
        QCOMPARE(get(dir.filePath("lib/a.txt")), QByteArray("edited one\n"));
        QVERIFY(!QFileInfo::exists(dir.filePath("src")));
        a->doc()->undo();
        QCOMPARE(a->doc()->text(), QString("one\n"));
        QCOMPARE(w.renameEntry(b->path(), "b.py"), dir.filePath("lib/deep/b.py"));
        QCOMPARE(b->languageName(), QString("Python"));
        QTest::qWait(100);
        QVERIFY2(w.notice().isEmpty(), qPrintable(w.notice()));   // no "deleted on disk"
    }
    void movesButNeverOverwrites() {
        QTemporaryDir dir;
        put(dir.filePath("a.txt"), "A"); put(dir.filePath("d/a.txt"), "D"); put(dir.filePath("d/e/f.txt"), "F");
        Workspace w;
        w.openFolder(dir.path());
        QVERIFY(w.moveEntry(dir.filePath("a.txt"), dir.filePath("d")).isEmpty());
        QCOMPARE(get(dir.filePath("d/a.txt")), QByteArray("D"));
        QCOMPARE(get(dir.filePath("a.txt")), QByteArray("A"));
        QVERIFY(w.moveEntry(dir.filePath("d"), dir.filePath("d/e")).isEmpty());
        QVERIFY(w.moveEntry(dir.filePath("d"), dir.filePath("d")).isEmpty());
        QCOMPARE(w.moveEntry(dir.filePath("d/e"), dir.path()), dir.filePath("e"));
        QCOMPARE(get(dir.filePath("e/f.txt")), QByteArray("F"));
        QVERIFY(w.renameEntry(dir.filePath("a.txt"), "x/y").isEmpty());
        QCOMPARE(w.renameEntry(dir.filePath("a.txt"), "A.txt"), dir.filePath("A.txt"));
        QVERIFY(w.renameEntry(dir.filePath("A.txt"), "e").isEmpty());
        QVERIFY(QFile::link("/nowhere", dir.filePath("dangling")));
        QVERIFY(w.renameEntry(dir.filePath("A.txt"), "dangling").isEmpty());
    }
    void trashKeepsUnsavedWorkOpen() {
        QTemporaryDir dir(m_home.path() + "/proj-XXXXXX");
        put(dir.filePath("d/a.txt"), "a\n"); put(dir.filePath("d/b.txt"), "b\n");
        put(dir.filePath("real/keep.txt"), "k\n");
        QVERIFY(QFile::link(dir.filePath("real"), dir.filePath("link")));
        Workspace w;
        w.openFolder(dir.path());
        w.openFile(dir.filePath("d/a.txt"));
        w.openFile(dir.filePath("d/b.txt"));
        w.currentFile()->doc()->type("mine ");
        QCOMPARE(w.unsavedUnder(dir.filePath("d")), 1);
        QVERIFY(w.trashEntry(dir.filePath("d")));
        QVERIFY(!QFileInfo::exists(dir.filePath("d")));
        QVERIFY(trashed().contains("d"));
        QCOMPARE(w.group(0)->count(), 1);
        QCOMPARE(w.currentFile()->doc()->text(), QString("mine b\n"));
        QVERIFY(w.trashEntry(dir.filePath("link")));   // the link goes, not what it points to
        QCOMPARE(get(dir.filePath("real/keep.txt")), QByteArray("k\n"));
        QVERIFY(!QFileInfo(dir.filePath("link")).isSymLink());
        QVERIFY(!w.trashEntry(dir.path()));
        QVERIFY(!w.trashEntry("/etc/hostname"));
    }
    void deletedFilesTabIsNeverOverwritten() {
        QTemporaryDir dir(m_home.path() + "/proj-XXXXXX");
        put(dir.filePath("a.txt"), "a\n"); put(dir.filePath("b.txt"), "b\n"); put(dir.filePath("d/x.txt"), "x\n");
        Workspace w;
        w.openFolder(dir.path());
        w.openFile(dir.filePath("a.txt"));
        w.currentFile()->doc()->type("mine ");
        w.openFile(dir.filePath("b.txt"));
        QVERIFY(w.trashEntry(dir.filePath("a.txt")));
        QVERIFY(w.renameEntry(dir.filePath("b.txt"), "a.txt").isEmpty());   // that tab still stands for a.txt
        QVERIFY(w.createEntry(dir.path(), "a.txt", false).isEmpty());
        QVERIFY(w.notice().contains("a.txt"));
        QVERIFY(w.saveAll());
        QCOMPARE(get(dir.filePath("a.txt")), QByteArray("mine a\n"));
        QCOMPARE(get(dir.filePath("b.txt")), QByteArray("b\n"));
        w.openFile(dir.filePath("d/x.txt"));
        w.currentFile()->doc()->type("mine ");
        QVERIFY(w.trashEntry(dir.filePath("d")));
        QVERIFY(w.saveAll());   // brings the folder back
        QCOMPARE(get(dir.filePath("d/x.txt")), QByteArray("mine x\n"));
    }
    void rebuildingTheTreeEndsAnEdit() {
        QTemporaryDir dir;
        put(dir.filePath("a.txt"), "");
        FileTreeModel t;
        t.setRootPath(dir.path());
        QSignalSpy spy(&t, &FileTreeModel::interrupted);
        t.beginDraft(dir.path(), false);
        t.collapseAll();
        QCOMPARE(spy.size(), 1);
        QCOMPARE(t.rowCount(), 1);
        t.collapseAll();
        QCOMPARE(spy.size(), 1);
    }
    void treeHoldsStillWhileTyping() {
        QTemporaryDir dir;
        put(dir.filePath("d/x.txt"), ""); put(dir.filePath("d/sub/y.txt"), ""); put(dir.filePath("a.txt"), "");
        FileTreeModel t;
        t.setRootPath(dir.path());
        QCOMPARE(t.beginDraft(dir.filePath("d"), true), 1);
        t.endEdit();
        const int row = t.beginDraft(dir.filePath("d"), false);
        QCOMPARE(row, 2);   // after the sub folder, where files start
        QVERIFY(t.data(t.index(row), FileTreeModel::DraftRole).toBool());
        put(dir.filePath("d/new.txt"), "");
        QTest::qWait(150);
        QVERIFY(t.data(t.index(row), FileTreeModel::DraftRole).toBool());
        t.endEdit();
        QVERIFY(t.rowOf(dir.filePath("d/new.txt")) > 0);
        for (int i = 0; i < t.rowCount(); ++i) QVERIFY(!t.data(t.index(i), FileTreeModel::DraftRole).toBool());
    }
    void renamedFoldersStayExpanded() {
        QTemporaryDir dir;
        put(dir.filePath("d/sub/y.txt"), "");
        Workspace w;
        w.openFolder(dir.path());
        auto *t = qobject_cast<FileTreeModel *>(w.fileTree());
        QVERIFY(t->reveal(dir.filePath("d/sub/y.txt")) > 0);
        w.renameEntry(dir.filePath("d"), "e");
        QVERIFY(t->rowOf(dir.filePath("e/sub/y.txt")) > 0);
        QCOMPARE(t->rowOf(dir.filePath("d")), -1);
    }

    // ---- images ----
    void imagesAreShownAndNeverWritten() {
        QTemporaryDir dir;
        QImage img(8, 8, QImage::Format_RGB32);
        img.fill(Qt::red);
        QVERIFY(img.save(dir.filePath("p.png")));
        const QByteArray before = get(dir.filePath("p.png"));
        Workspace w;
        w.openFolder(dir.path());
        QVERIFY(w.openFile(dir.filePath("p.png")));
        OpenFile *f = w.currentFile();
        QVERIFY(f->isImage());
        f->doc()->type("x");
        QVERIFY(!f->isModified());
        QVERIFY(w.saveFile(f));
        w.saveFormatted(f);
        QVERIFY(w.saveAll());
        QVERIFY(!w.saveFileAs(f, dir.filePath("q.png")));
        QCOMPARE(get(dir.filePath("p.png")), before);
        QSignalSpy spy(f, &OpenFile::imageChanged);
        img.fill(Qt::blue);
        QVERIFY(img.save(dir.filePath("p.png")));
        QTRY_VERIFY(spy.size() > 0);
        QVERIFY(!OpenFile::isImagePath("icon.svg"));
        w.renameEntry(dir.filePath("p.png"), "p.txt");
        QCOMPARE(w.group(0)->count(), 0);   // it can't become an editor in place
    }

    // ---- system file picker ----
    void pickerFallsBackWithoutAPortal() {
        FilePicker p;
        QSignalSpy no(&p, &FilePicker::unavailable);
        p.open("folder", "Open", "/tmp");
        QTRY_COMPARE_WITH_TIMEOUT(no.size(), 1, 10000);
        QCOMPARE(no[0][0].toString(), QString("folder"));
    }
    void pickerUsesThePortal() {
        if (!QDBusConnection::sessionBus().isConnected()) QSKIP("no session bus");
        QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "portal");
        FakePortal portal;
        QVERIFY(bus.registerObject("/org/freedesktop/portal/desktop", &portal, QDBusConnection::ExportAllSlots));
        if (!bus.registerService("org.freedesktop.portal.Desktop")) QSKIP("a real portal is running");
        FilePicker p;
        QSignalSpy yes(&p, &FilePicker::picked), cancel(&p, &FilePicker::cancelled), no(&p, &FilePicker::unavailable);
        portal.uri = "file:///tmp/a%20b/%C3%A4";
        p.open("folder", "Open", "/tmp/x");
        QTRY_COMPARE(yes.size(), 1);
        QCOMPARE(yes[0][1].toString(), QString("/tmp/a b/ä"));
        QCOMPARE(portal.last.value("directory").toBool(), true);
        QCOMPARE(portal.last.value("current_folder").toByteArray(), QByteArray("/tmp/x\0", 7));
        p.open("save", "Save", "/tmp", "n.txt");
        QTRY_COMPARE(yes.size(), 2);
        QCOMPARE(portal.method, QString("SaveFile"));
        QCOMPARE(portal.last.value("current_name").toString(), QString("n.txt"));
        portal.code = 1;
        p.open("file", "Open", {});
        QTRY_COMPARE(cancel.size(), 1);
        portal.hold = true;        // still open...
        p.open("file", "Open", {});
        QTest::qWait(100);
        portal.hold = false;       // ...when a new one replaces it
        portal.code = 0;
        p.open("folder", "Open", {});
        QTRY_COMPARE(yes.size(), 3);
        QCOMPARE(yes[2][0].toString(), QString("folder"));
        QCOMPARE(no.size(), 0);
        bus.unregisterService("org.freedesktop.portal.Desktop");
    }
};
QTEST_MAIN(TstFiles)
#include "tst_files.moc"
