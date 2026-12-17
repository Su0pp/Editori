#include <QtTest>
#include <QTemporaryDir>
#include "workspace.h"
#include "projectsearch.h"
#include "openfile.h"
#include "document.h"

static void writeFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

static QByteArray readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

class TstProjectSearch : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    ProjectSearch *ps(Workspace &w) { return qobject_cast<ProjectSearch *>(w.projectSearch()); }
    void run(ProjectSearch *s, const QString &p, const QString &inc = {}, const QString &exc = {}, bool regex = false) {
        s->search(p, false, false, regex, inc, exc);
        QTRY_VERIFY(!s->isSearching());
    }
private slots:
    void init() {
        dir.remove();
        QVERIFY(QDir().mkpath(dir.path()));
        writeFile(dir.filePath("a.cpp"), "int foo;\nfoo();\n");
        writeFile(dir.filePath("sub/b.py"), "foo = 1\n");
        writeFile(dir.filePath("c.txt"), "nothing here\n");
        writeFile(dir.filePath("bin.dat"), QByteArray("foo\0foo", 7));
        writeFile(dir.filePath("build/x.cpp"), "foo\n");
    }
    void findsAcrossFiles() {
        Workspace w; w.openFolder(dir.path());
        run(ps(w), "foo");
        QCOMPARE(ps(w)->fileCount(), 2);
        QCOMPARE(ps(w)->matchCount(), 3);
        // first row is a file header, followed by its matches
        QCOMPARE(ps(w)->data(ps(w)->index(0), ProjectSearch::KindRole).toString(), QString("file"));
        QCOMPARE(ps(w)->data(ps(w)->index(1), ProjectSearch::KindRole).toString(), QString("match"));
        QCOMPARE(ps(w)->rowCount(), 5);
        QVERIFY(ps(w)->data(ps(w)->index(1), ProjectSearch::PreviewRole).toString().contains("<b>"));
    }
    void collapseHidesMatches() {
        Workspace w; w.openFolder(dir.path());
        run(ps(w), "foo");
        ps(w)->toggle(0);
        QCOMPARE(ps(w)->rowCount(), 5 - 2);
        ps(w)->toggle(0);
        QCOMPARE(ps(w)->rowCount(), 5);
    }
    void includeExcludeGlobs() {
        Workspace w; w.openFolder(dir.path());
        run(ps(w), "foo", "*.py");
        QCOMPARE(ps(w)->fileCount(), 1);
        run(ps(w), "foo", "", "sub");
        QCOMPARE(ps(w)->fileCount(), 1);
        QCOMPARE(ps(w)->data(ps(w)->index(0), ProjectSearch::RelRole).toString(), QString("a.cpp"));
        run(ps(w), "foo", "src/**, *.cpp");
        QCOMPARE(ps(w)->fileCount(), 1);
    }
    void invalidRegexSetsError() {
        Workspace w; w.openFolder(dir.path());
        run(ps(w), "(", {}, {}, true);
        QVERIFY(!ps(w)->error().isEmpty());
        QCOMPARE(ps(w)->rowCount(), 0);
    }
    void usesUnsavedBufferText() {
        Workspace w; w.openFolder(dir.path());
        QVERIFY(w.openFile(dir.filePath("a.cpp")));
        w.currentFile()->doc()->setText("nope\n");
        run(ps(w), "foo");
        QCOMPARE(ps(w)->fileCount(), 1);
        QCOMPARE(ps(w)->data(ps(w)->index(0), ProjectSearch::RelRole).toString(), QString("sub/b.py"));
    }
    void newSearchCancelsOld() {
        Workspace w; w.openFolder(dir.path());
        ps(w)->search("foo", false, false, false, {}, {});
        run(ps(w), "nothing");
        QTest::qWait(200);
        QCOMPARE(ps(w)->fileCount(), 1);
        QCOMPARE(ps(w)->rowCount(), 2);
    }
    void replaceAllClosedFilesKeepCrlf() {
        writeFile(dir.filePath("crlf.txt"), "\xEF\xBB\xBF" "qux\r\nbar qux\r\n");
        Workspace w; w.openFolder(dir.path());
        run(ps(w), "qux");
        QCOMPARE(ps(w)->replaceAll("baz"), 2);
        QCOMPARE(readFile(dir.filePath("crlf.txt")), QByteArray("\xEF\xBB\xBF" "baz\r\nbar baz\r\n"));
        QTRY_VERIFY(!ps(w)->isSearching());
        QCOMPARE(ps(w)->matchCount(), 0);
    }
    void replaceAllOpenFileIsUndoable() {
        Workspace w; w.openFolder(dir.path());
        QVERIFY(w.openFile(dir.filePath("a.cpp")));
        run(ps(w), "foo", "*.cpp");
        QCOMPARE(ps(w)->replaceAll("bar"), 2);
        Document *d = w.currentFile()->doc();
        QCOMPARE(d->text(), QString("int bar;\nbar();\n"));
        QVERIFY(d->isModified());
        QCOMPARE(readFile(dir.filePath("a.cpp")), QByteArray("int foo;\nfoo();\n"));  // disk untouched
        d->undo();
        QCOMPARE(d->text(), QString("int foo;\nfoo();\n"));
    }
};
QTEST_GUILESS_MAIN(TstProjectSearch)
#include "tst_projectsearch.moc"
