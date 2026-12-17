#include <QtTest>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include "fuzzy.h"
#include "fileindex.h"

static void touch(const QString &path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
}

class TstFuzzy : public QObject {
    Q_OBJECT
private slots:
    void subsequenceRequired() {
        QVERIFY(!fuzzyMatch(u"xyz", u"src/abc.cpp").ok);
        QVERIFY(fuzzyMatch(u"sac", u"src/abc.cpp").ok);
    }
    void caseInsensitive() {
        QVERIFY(fuzzyMatch(u"DOC", u"src/document.cpp").ok);
    }
    void basenameBeatsDirectory() {
        QVERIFY(fuzzyMatch(u"doc", u"src/document.cpp").score > fuzzyMatch(u"doc", u"docs/x.txt").score);
    }
    void consecutiveBonus() {
        QVERIFY(fuzzyMatch(u"main", u"src/main.cpp").score > fuzzyMatch(u"main", u"src/m_a_i_n.cpp").score);
    }
    void shorterPathWins() {
        QVERIFY(fuzzyMatch(u"main", u"main.cpp").score > fuzzyMatch(u"main", u"deeply/nested/dir/main.cpp").score);
    }
    void positionsPointIntoPath() {
        const FuzzyMatch m = fuzzyMatch(u"dc", u"src/document.cpp");
        QVERIFY(m.ok);
        QCOMPARE(m.positions, (QVector<int>{4, 6}));
    }
    void rankSortsAndCaps() {
        QStringList files;
        for (int i = 0; i < 200; ++i) files << QString("dir%1/file%1.txt").arg(i);
        files << "fast.txt";
        const auto r = FileIndex::rank(files, "f", 50);
        QCOMPARE(r.size(), 50);
        QCOMPARE(r.first().rel, QString("fast.txt"));
    }
    void rankHundredThousandFiles() {
        QStringList files;
        for (int i = 0; i < 100000; ++i) files << QString("src/module%1/sub%2/file_%3.cpp").arg(i % 97).arg(i % 13).arg(i);
        QElapsedTimer t; t.start();
        const auto r = FileIndex::rank(files, "modfile12", 60);
        qInfo() << "ms for 100k:" << t.elapsed();
        QVERIFY(!r.isEmpty());
        QVERIFY(t.elapsed() < 1000);
    }
    void indexIgnoresBuildDirs() {
        QTemporaryDir dir;
        touch(dir.filePath("src/z.cpp"));
        touch(dir.filePath("build/x.cpp"));
        touch(dir.filePath("node_modules/y.js"));
        touch(dir.filePath(".cache/c.txt"));
        FileIndex idx;
        idx.setRoot(dir.path());
        QTRY_VERIFY(idx.isReady());
        QCOMPARE(idx.files(), QStringList{"src/z.cpp"});
        QSignalSpy ready(&idx, &FileIndex::readyChanged);
        idx.refresh();
        QTest::qWait(300);
        QCOMPARE(ready.size(), 0);  // a background rescan must not re-announce readiness
    }
};
QTEST_GUILESS_MAIN(TstFuzzy)
#include "tst_fuzzy.moc"
