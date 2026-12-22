#include <QtTest>
#include <QElapsedTimer>
#include "linediff.h"
#include "diffinfo.h"
#include "gitgutter.h"
#include "document.h"
#include "gitrepo.h"
#include "workspace.h"
#include "openfile.h"
#include "editorgroup.h"
#include <QTemporaryDir>
#include <QProcess>
#include <QSignalSpy>

static QStringList L(const char *s) { return QString(s).split('\n'); }

static void sh(const QString &dir, const QString &cmd)
{
    QProcess p;
    p.setWorkingDirectory(dir);
    p.start("/bin/sh", {"-c", cmd});
    QVERIFY(p.waitForFinished(10000));
    QVERIFY2(p.exitCode() == 0, qPrintable(cmd + "\n" + p.readAllStandardError()));
}

static void makeRepo(const QString &dir)
{
    sh(dir, "git init -q -b main && git config user.name T && git config user.email t@t "
            "&& printf 'one\\ntwo\\n' > a.txt && printf 'x\\n' > old.txt && git add . && git commit -q -m init");
}

static QMap<QString, QString> entries(GitRepo &g)
{
    QMap<QString, QString> m;  // "rel|staged" -> status letter
    auto *model = g.changes();
    for (int i = 0; i < model->rowCount(); ++i) {
        const QModelIndex ix = model->index(i, 0);
        m.insert(model->data(ix, GitChanges::RelRole).toString() + (model->data(ix, GitChanges::StagedRole).toBool() ? "|S" : "|W"),
                 model->data(ix, GitChanges::StatusRole).toString());
    }
    return m;
}

class TstGit : public QObject {
    Q_OBJECT
private slots:
    void detectsNonRepo() {
        QTemporaryDir dir;
        GitRepo g;
        g.setRoot(dir.path());
        QTRY_VERIFY(g.isReady());
        QVERIFY(!g.isRepo());
        QCOMPARE(g.changes()->rowCount(), 0);
    }
    void parsesStatusWithSpacesUnicodeAndRenames() {
        QTemporaryDir dir;
        makeRepo(dir.path());
        sh(dir.path(), "printf 'one\\nTWO\\n' > a.txt && printf 'u' > 'my file \303\274.txt' "
                       "&& printf 'b' > b.txt && git add b.txt && git mv old.txt new.txt");
        GitRepo g;
        g.setRoot(dir.path());
        QTRY_VERIFY(g.isReady() && !g.isBusy());
        QVERIFY(g.isRepo());
        QCOMPARE(g.branch(), QString("main"));
        const auto e = entries(g);
        QCOMPARE(e.value("a.txt|W"), QString("M"));
        QCOMPARE(e.value(QString::fromUtf8("my file \xc3\xbc.txt|W")), QString("U"));
        QCOMPARE(e.value("b.txt|S"), QString("A"));
        QCOMPARE(e.value("new.txt|S"), QString("R"));
        QCOMPARE(g.fileStatus("a.txt"), QString("M"));
    }
    void stageUnstageCommit() {
        QTemporaryDir dir;
        makeRepo(dir.path());
        sh(dir.path(), "printf 'changed\\n' > a.txt");
        GitRepo g;
        g.setRoot(dir.path());
        QTRY_VERIFY(g.isReady() && !g.isBusy());
        g.stage({"a.txt"});
        QTRY_VERIFY(!g.isBusy() && entries(g).contains("a.txt|S"));
        g.unstage({"a.txt"});
        QTRY_VERIFY(!g.isBusy() && entries(g).contains("a.txt|W"));
        g.stage({"a.txt"});
        QTRY_VERIFY(!g.isBusy() && entries(g).contains("a.txt|S"));
        QSignalSpy done(&g, &GitRepo::operationFinished);
        g.commit("change a", false);
        QTRY_VERIFY(!g.isBusy() && done.size() >= 1);
        QVERIFY(done.last().at(0).toBool());
        QTRY_COMPARE(g.changes()->rowCount(), 0);
    }
    void emptyCommitMessageRefused() {
        QTemporaryDir dir;
        makeRepo(dir.path());
        GitRepo g;
        g.setRoot(dir.path());
        QTRY_VERIFY(g.isReady());
        QSignalSpy done(&g, &GitRepo::operationFinished);
        g.commit("   ", false);
        QCOMPARE(done.size(), 1);
        QVERIFY(!done.first().at(0).toBool());
    }
    void discardModifiedAndUntracked() {
        QTemporaryDir dir;
        makeRepo(dir.path());
        sh(dir.path(), "printf 'zzz\\n' > a.txt && printf 'n' > untracked.txt");
        GitRepo g;
        g.setRoot(dir.path());
        QTRY_VERIFY(g.isReady() && !g.isBusy());
        g.discard({"a.txt", "untracked.txt"});
        QTRY_VERIFY(!g.isBusy() && g.changes()->rowCount() == 0);
        QFile f(dir.filePath("a.txt"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("one\ntwo\n"));
        QVERIFY(!QFile::exists(dir.filePath("untracked.txt")));
    }
    void branchesAndCheckout() {
        QTemporaryDir dir;
        makeRepo(dir.path());
        GitRepo g;
        g.setRoot(dir.path());
        QTRY_VERIFY(g.isReady() && !g.isBusy());
        g.createBranch("feature");
        QTRY_COMPARE(g.branch(), QString("feature"));
        QSignalSpy spy(&g, &GitRepo::branchesReady);
        g.listBranches();
        QTRY_COMPARE(spy.size(), 1);
        const QStringList local = spy.first().at(0).toStringList();
        QVERIFY(local.contains("main") && local.contains("feature"));
        g.checkout("main");
        QTRY_COMPARE(g.branch(), QString("main"));
    }
    void workspaceGutterComparesWithIndex() {
        QTemporaryDir dir;
        makeRepo(dir.path());
        Workspace w;
        w.openFolder(dir.path());
        auto *g = qobject_cast<GitRepo *>(w.git());
        QTRY_VERIFY(g->isReady() && g->isRepo());
        QVERIFY(w.openFile(dir.filePath("a.txt")));
        OpenFile *f = w.currentFile();
        auto *gutter = qobject_cast<GitGutter *>(f->gitGutterObject());
        QTRY_VERIFY(gutter->hasBase());
        f->doc()->setCursor({1, 0});
        f->doc()->type("X");
        gutter->recompute();
        QTRY_COMPARE(gutter->markAt(1), int(GutterMark::Modified));
        QString err;
        QVERIFY(f->save(&err));
        sh(dir.path(), "git add a.txt");   // staging makes the index match: markers clear
        QTRY_COMPARE(gutter->markAt(1), 0);
    }
    void readOnlyBlocksEdits() {
        Document d; d.setText("abc");
        d.setReadOnly(true);
        d.setCursor({0, 1});
        d.type("x");
        d.backspace();
        d.newline();
        d.paste("zz");
        QCOMPARE(d.text(), QString("abc"));
        QVERIFY(!d.isModified());
    }
    void inlineDiffWithContext() {
        QStringList a, b;
        for (int i = 1; i <= 20; ++i) a << QString("l%1").arg(i);
        b = a;
        b[9] = "L10";          // modified line 10
        b.removeAt(15);        // removed line 16
        const InlineDiff d = buildInlineDiff(a, b, 2);
        // hunk 1: l8 l9 -l10 +L10 l11 l12 ; separator ; hunk 2: l14 l15 -l16 l17 l18 ; trailing separator
        QCOMPARE(d.kinds.at(0), int(DiffLineKind::Separator));   // 7 unchanged lines folded
        QVERIFY(d.lines.at(0).contains("7"));
        QCOMPARE(d.lines.at(1), QString("l8"));
        QCOMPARE(d.kinds.at(3), int(DiffLineKind::Removed));
        QCOMPARE(d.lines.at(3), QString("l10"));
        QCOMPARE(d.kinds.at(4), int(DiffLineKind::Added));
        QCOMPARE(d.lines.at(4), QString("L10"));
        QCOMPARE(d.newNumbers.at(4), 10);
        QCOMPARE(d.oldNumbers.at(3), 10);
        const int removed16 = d.lines.indexOf("l16");
        QCOMPARE(d.kinds.at(removed16), int(DiffLineKind::Removed));
        QCOMPARE(d.kinds.last(), int(DiffLineKind::Separator));
    }
    void openDiffCreatesReadOnlyTab() {
        QTemporaryDir dir;
        makeRepo(dir.path());
        sh(dir.path(), "printf 'one\\nTWO\\nthree\\n' > a.txt");
        Workspace w;
        w.openFolder(dir.path());
        auto *g = qobject_cast<GitRepo *>(w.git());
        QTRY_VERIFY(g->isReady() && !g->isBusy());
        QVERIFY(w.openDiff(dir.filePath("a.txt"), false));
        QTRY_VERIFY(w.currentFile() && w.currentFile()->isDiff() && w.currentFile()->doc()->lineCount() >= 4);
        OpenFile *f = w.currentFile();
        QVERIFY(f->doc()->isReadOnly());
        QCOMPARE(f->name(), QString("a.txt (changes)"));
        auto *info = qobject_cast<DiffInfo *>(f->diffInfoObject());
        const int removed = f->doc()->buffer().lines().indexOf("two");
        QVERIFY(removed >= 0);
        QCOMPARE(info->kindAt(removed), int(DiffLineKind::Removed));
        QVERIFY(!w.tabNeedsPrompt(0, w.group(0)->currentIndex()));
        QVERIFY(w.openDiff(dir.filePath("a.txt"), false));   // reopening reuses the tab
        QCOMPARE(w.group(0)->count(), 1);
    }
    void folderStatusAndInit() {
        QTemporaryDir dir;
        sh(dir.path(), "mkdir -p src/deep && printf x > src/deep/f.txt");
        GitRepo g;
        g.setRoot(dir.path());
        QTRY_VERIFY(g.isReady());
        QVERIFY(!g.isRepo());
        g.initRepo();
        QTRY_VERIFY(g.isRepo() && !g.isBusy());
        QCOMPARE(g.fileStatus("src/deep/f.txt"), QString("U"));
        QCOMPARE(g.folderStatus("src"), QString("U"));
        QCOMPARE(g.folderStatus("src/deep"), QString("U"));
        QCOMPARE(g.folderStatus("other"), QString());
        QVERIFY(g.statusRevision() > 0);
    }
    void readsIndexBlob() {
        QTemporaryDir dir;
        makeRepo(dir.path());
        sh(dir.path(), "printf 'staged\\n' > a.txt && git add a.txt && printf 'worktree\\n' > a.txt");
        GitRepo g;
        g.setRoot(dir.path());
        QTRY_VERIFY(g.isReady());
        bool got = false, ok = false;
        QByteArray data;
        g.readBlob(":a.txt", [&](bool k, const QByteArray &d) { got = true; ok = k; data = d; });
        QTRY_VERIFY(got);
        QVERIFY(ok);
        QCOMPARE(data, QByteArray("staged\n"));
        got = false;
        g.readBlob(":nope.txt", [&](bool k, const QByteArray &) { got = true; ok = k; });
        QTRY_VERIFY(got);
        QVERIFY(!ok);
    }

    void diffIdentical() {
        QVERIFY(diffLines(L("a\nb\nc"), L("a\nb\nc")).isEmpty());
    }
    void diffInsertDelete() {
        const auto h = diffLines(L("a\nb\nc"), L("a\nx\nb"));
        QCOMPARE(h.size(), 2);
        QCOMPARE(h[0].aStart, 1); QCOMPARE(h[0].aCount, 0); QCOMPARE(h[0].bStart, 1); QCOMPARE(h[0].bCount, 1);  // x inserted
        QCOMPARE(h[1].aStart, 2); QCOMPARE(h[1].aCount, 1); QCOMPARE(h[1].bStart, 3); QCOMPARE(h[1].bCount, 0);  // c deleted
    }
    void diffReplaceIsOneHunk() {
        const auto h = diffLines(L("a\nb\nc"), L("a\nB\nc"));
        QCOMPARE(h.size(), 1);
        QCOMPARE(h[0].aCount, 1);
        QCOMPARE(h[0].bCount, 1);
    }
    void marksAddedModifiedDeleted() {
        const auto m = gutterMarks(L("one\ntwo\nthree\nfour\nfive"), L("one\nTWO\nnew\nthree\nfive"));
        QCOMPARE(m.size(), 5);
        QCOMPARE(m[0], 0);
        QCOMPARE(m[1], int(GutterMark::Modified));
        QCOMPARE(m[2], int(GutterMark::Modified));   // replaced region (two -> TWO,new) is all modified
        QCOMPARE(m[3], 0);
        QCOMPARE(m[4], int(GutterMark::DeletedAbove));  // "four" removed before "five"
        const auto add = gutterMarks(L("a\nb"), L("a\nnew\nb"));
        QCOMPARE(add[1], int(GutterMark::Added));
        const auto tail = gutterMarks(L("a\nb\nc"), L("a\nb"));
        QCOMPARE(tail[1], int(GutterMark::DeletedBelow));
    }
    void diffCutoffOnHugeChange() {
        QStringList a, b;
        for (int i = 0; i < 50000; ++i) { a << QString("a%1").arg(i); b << QString("b%1").arg(i); }
        QElapsedTimer t; t.start();
        const auto m = gutterMarks(a, b);
#ifdef QT_NO_DEBUG
        const int limit = 1500;
#else
        const int limit = 6000;   // unoptimised builds are over ten times slower at this
#endif
        QVERIFY2(t.elapsed() < limit, qPrintable(QString::number(t.elapsed())));   // it runs off the GUI thread
        QCOMPARE(m.size(), 50000);
        QCOMPARE(m[123], int(GutterMark::Modified));
    }
    void smallChangeInBigFileIsExact() {
        QStringList a;
        for (int i = 0; i < 100000; ++i) a << QString("line %1").arg(i);
        QStringList b = a;
        b[50000] = "changed";
        b.insert(70000, "inserted");
        QElapsedTimer t; t.start();
        const auto m = gutterMarks(a, b);
        QVERIFY(t.elapsed() < 300);
        QCOMPARE(m[50000], int(GutterMark::Modified));
        QCOMPARE(m[70000], int(GutterMark::Added));
        QCOMPARE(m[69999], 0);
    }
    void gutterFollowsEdits() {
        Document d; d.setText("a\nb\nc");
        GitGutter g;
        g.setDocumentObject(&d);
        g.setBase("a\nb\nc", true);
        QTest::qWait(50);
        QVERIFY(g.marks().isEmpty() || g.marks().count(0) == 3);
        d.setCursor({1, 1});
        d.newline();
        d.type("x");
        g.recompute();
        QTRY_COMPARE(g.marks().value(2), int(GutterMark::Added));
        g.setBase(QString(), false);   // untracked / no repo: no markers
        QVERIFY(g.marks().isEmpty());
    }

    // ---- review fixes ----
    void discardTreatsPathsLiterally() {
        QTemporaryDir dir;
        sh(dir.path(), "git init -q -b main && git config user.name T && git config user.email t@t "
                       "&& echo a > 'f[1].txt' && echo a > f1.txt && git add . && git commit -q -m init "
                       "&& echo b > 'f[1].txt' && echo b > f1.txt");
        GitRepo g;
        g.setRoot(dir.path());
        QTRY_COMPARE(g.changes()->rowCount(), 2);
        g.discard({"f[1].txt"});
        QTRY_COMPARE(g.changes()->rowCount(), 1);
        QTRY_VERIFY(!g.isBusy());
        QFile f(dir.path() + "/f1.txt");
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("b\n"));   // the other file keeps its edit
    }
    void checkoutNeverRestoresAFileOfThatName() {
        QTemporaryDir dir;
        makeRepo(dir.path());
        sh(dir.path(), "printf 'x\\n' > notes && git add notes && git commit -q -m n && printf 'dirty\\n' > notes");
        GitRepo g;
        g.setRoot(dir.path());
        QTRY_COMPARE(g.changes()->rowCount(), 1);
        bool done = false, ok = true;
        connect(&g, &GitRepo::operationFinished, this, [&](bool o, const QString &) { done = true; ok = o; });
        g.checkout("notes");   // a branch that doesn't (or no longer) exist
        QTRY_VERIFY(done);
        QVERIFY(!ok);
        QFile f(dir.path() + "/notes");
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("dirty\n"));
    }
    void queuedJobsDontRunInTheNextFolder() {
        QTemporaryDir a, b;
        makeRepo(a.path());
        makeRepo(b.path());
        sh(a.path(), "printf 'A\\n' > a.txt");
        sh(b.path(), "printf 'B\\n' > a.txt");
        GitRepo g;
        g.setRoot(a.path());
        QTRY_COMPARE(g.changes()->rowCount(), 1);
        QTRY_VERIFY(!g.isBusy());
        g.refresh();               // occupies the runner
        g.discard({"a.txt"});      // queued behind it
        g.setRoot(b.path());       // switch folders before it runs
        QTRY_VERIFY(g.isRepo());
        QTRY_VERIFY(!g.isBusy());
        QTest::qWait(300);
        QFile f(b.path() + "/a.txt");
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("B\n"));
        QCOMPARE(g.changes()->rowCount(), 1);
        QVERIFY(g.changes()->data(g.changes()->index(0, 0), GitChanges::PathRole).toString().startsWith(QDir(b.path()).canonicalPath())
                || g.changes()->data(g.changes()->index(0, 0), GitChanges::PathRole).toString().startsWith(b.path()));
    }
    void symlinkedFolderKeepsGitFeatures() {
        QTemporaryDir dir, links;
        makeRepo(dir.path());
        sh(dir.path(), "printf 'one\\nTWO\\n' > a.txt");
        const QString link = links.path() + "/proj";
        QVERIFY(QFile::link(dir.path(), link));
        GitRepo g;
        g.setRoot(link);
        QTRY_COMPARE(g.changes()->rowCount(), 1);
        QCOMPARE(g.relativePath(link + "/a.txt"), QString("a.txt"));
        QCOMPARE(g.fileStatus("a.txt"), QString("M"));
        // rows point under the folder the user opened, so they match open tabs
        QCOMPARE(g.changes()->data(g.changes()->index(0, 0), GitChanges::PathRole).toString(), link + "/a.txt");
    }
    void hangingNetworkOpDoesNotBlockStatusAndTimesOut() {
        QTemporaryDir dir;
        makeRepo(dir.path());
        sh(dir.path(), "git remote add origin ssh://nowhere.invalid/x.git && git config core.sshCommand 'sleep 30;'");
        GitRepo g;
        g.setNetworkTimeout(1500);
        g.setRoot(dir.path());
        QTRY_VERIFY(g.isRepo());
        QTRY_VERIFY(!g.isBusy());
        bool pushDone = false, pushOk = true;
        connect(&g, &GitRepo::operationFinished, this, [&](bool o, const QString &) { pushDone = true; pushOk = o; });
        g.push();
        sh(dir.path(), "printf 'one\\nTWO\\n' > a.txt");
        g.refresh();
        QTRY_COMPARE_WITH_TIMEOUT(g.changes()->rowCount(), 1, 1200);   // status isn't stuck behind the push
        QTRY_VERIFY_WITH_TIMEOUT(pushDone, 5000);                       // and the push is given up on
        QVERIFY(!pushOk);
    }
    void unchangedRefreshKeepsIndexRevisionAndModel() {
        QTemporaryDir dir;
        makeRepo(dir.path());
        sh(dir.path(), "printf 'one\\nTWO\\n' > a.txt");
        GitRepo g;
        g.setRoot(dir.path());
        QTRY_COMPARE(g.changes()->rowCount(), 1);
        QTRY_VERIFY(!g.isBusy());
        const int rev = g.indexRevision();
        QSignalSpy resets(g.changes(), &QAbstractItemModel::modelReset);
        g.refresh();
        QTRY_VERIFY(!g.isBusy());
        QTest::qWait(100);
        QCOMPARE(resets.count(), 0);
        QCOMPARE(g.indexRevision(), rev);
        g.stage({"a.txt"});
        QTRY_VERIFY(g.indexRevision() != rev);
    }
    void sameDiffDoesNotResetTheDocument() {
        OpenFile f;
        f.makeDiff("/tmp/x.cpp", false);
        f.setDiff(buildInlineDiff(L("a\nb\nc"), L("a\nB\nc")));
        QSignalSpy resets(f.doc(), &Document::reset);
        f.setDiff(buildInlineDiff(L("a\nb\nc"), L("a\nB\nc")));
        QCOMPARE(resets.count(), 0);
    }
    void moderateChangeInMidSizedFileIsExact() {
        QStringList a, b;
        for (int i = 0; i < 6000; ++i) { a << QString::number(i); b << (i % 5 == 0 ? QString("x%1").arg(i) : QString::number(i)); }
        const auto m = gutterMarks(a, b);
        QCOMPARE(m[1], 0);              // untouched lines stay unmarked
        QCOMPARE(m[5], int(GutterMark::Modified));
    }
    void gutterDiffRunsOffTheGuiThread() {
        QStringList base, cur;
        for (int i = 0; i < 60000; ++i) { base << QString::number(i); cur << QString("y%1").arg(i); }
        Document d;
        d.setText(cur.join('\n'));
        GitGutter g;
        g.setDocumentObject(&d);
        const QString text = base.join('\n');
        QElapsedTimer t; t.start();
        g.setBase(text, true);           // every line differs: the diff runs to its cut-off
        QVERIFY2(t.elapsed() < 60, qPrintable(QString::number(t.elapsed())));
        QTRY_COMPARE_WITH_TIMEOUT(g.markAt(100), int(GutterMark::Modified), 20000);
    }
};
QTEST_GUILESS_MAIN(TstGit)
#include "tst_git.moc"
