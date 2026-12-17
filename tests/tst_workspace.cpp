#include <QtTest>
#include <QTemporaryDir>
#include "workspace.h"
#include "filetreemodel.h"
#include "document.h"

static void writeFile(const QString &path, const QByteArray &data)
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

class TstWorkspace : public QObject {
    Q_OBJECT
private slots:
    void opensTextFile() {
        QTemporaryDir dir;
        writeFile(dir.filePath("a.cpp"), "int x;\n");
        Workspace w;
        QVERIFY(w.openFile(dir.filePath("a.cpp")));
        QCOMPARE(w.currentName(), QString("a.cpp"));
        QCOMPARE(w.languageName(), QString("C++"));
        QCOMPARE(w.doc()->text(), QString("int x;\n"));
        QVERIFY(w.notice().isEmpty());
    }
    void binaryFileRefused() {
        QTemporaryDir dir;
        writeFile(dir.filePath("b.bin"), QByteArray("abc\0def", 7));
        Workspace w;
        QVERIFY(!w.openFile(dir.filePath("b.bin")));
        QVERIFY(!w.notice().isEmpty());
        QVERIFY(w.currentPath().isEmpty());
    }
    void nonUtf8Refused() {
        QTemporaryDir dir;
        writeFile(dir.filePath("l1.txt"), QByteArray("caf\xe9 \xff\xfe text"));
        Workspace w;
        QVERIFY(!w.openFile(dir.filePath("l1.txt")));
        QVERIFY(!w.notice().isEmpty());
    }
    void saveKeepsCrlf() {
        QTemporaryDir dir;
        const QString p = dir.filePath("w.txt");
        writeFile(p, "one\r\ntwo\r\n");
        Workspace w;
        QVERIFY(w.openFile(p));
        w.doc()->setCursor({0, 3});
        w.doc()->type("!");
        QVERIFY(w.isModified());
        QVERIFY(w.save());
        QVERIFY(!w.isModified());
        QFile f(p);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("one!\r\ntwo\r\n"));
    }
    void externalReloadRejectsNonUtf8() {
        QTemporaryDir dir;
        const QString p = dir.filePath("r.txt");
        writeFile(p, "hello");
        Workspace w;
        QVERIFY(w.openFile(p));
        writeFile(p, QByteArray("caf\xe9"));
        w.reloadFromDisk();
        QCOMPARE(w.doc()->text(), QString("hello"));
        QVERIFY(!w.notice().isEmpty());
    }
    void externalReloadTracksBom() {
        QTemporaryDir dir;
        const QString p = dir.filePath("bom.txt");
        writeFile(p, "a");
        Workspace w;
        QVERIFY(w.openFile(p));
        writeFile(p, "\xEF\xBB\xBF" "b");
        w.reloadFromDisk();
        QCOMPARE(w.doc()->text(), QString("b"));
        QVERIFY(w.save());
        QFile f(p); QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("\xEF\xBB\xBF" "b"));
    }
    void fileTreeDirsFirstHidesGit() {
        QTemporaryDir dir;
        QDir(dir.path()).mkdir(".git");
        QDir(dir.path()).mkdir("src");
        writeFile(dir.filePath("b.txt"), "");
        writeFile(dir.filePath("A.txt"), "");
        writeFile(dir.filePath("src/main.cpp"), "");
        FileTreeModel m;
        m.setRootPath(dir.path());
        QCOMPARE(m.rowCount(), 3);
        QCOMPARE(m.data(m.index(0), FileTreeModel::NameRole).toString(), QString("src"));
        QCOMPARE(m.data(m.index(1), FileTreeModel::NameRole).toString(), QString("A.txt"));
        QCOMPARE(m.data(m.index(2), FileTreeModel::NameRole).toString(), QString("b.txt"));
        m.toggle(0);
        QCOMPARE(m.rowCount(), 4);
        QCOMPARE(m.data(m.index(1), FileTreeModel::NameRole).toString(), QString("main.cpp"));
        QCOMPARE(m.data(m.index(1), FileTreeModel::DepthRole).toInt(), 1);
        m.toggle(0);
        QCOMPARE(m.rowCount(), 3);
    }
    void fileTreeReveal() {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("a/b");
        writeFile(dir.filePath("a/b/deep.txt"), "");
        FileTreeModel m;
        m.setRootPath(dir.path());
        const int row = m.reveal(dir.filePath("a/b/deep.txt"));
        QCOMPARE(row, 2);
        QCOMPARE(m.data(m.index(row), FileTreeModel::NameRole).toString(), QString("deep.txt"));
    }
};
QTEST_GUILESS_MAIN(TstWorkspace)
#include "tst_workspace.moc"
