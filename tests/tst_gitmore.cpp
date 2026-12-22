#include <QtTest>
#include <QProcess>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include "conflicts.h"
#include "diffinfo.h"
#include "document.h"
#include "editorgroup.h"
#include "gitblame.h"
#include "gitgutter.h"
#include "gitlog.h"
#include "gitparts.h"
#include "gitrepo.h"
#include "gitrepos.h"
#include "openfile.h"
#include "workspace.h"

static QString out(const QString &dir, const QString &cmd)
{
    QProcess p;
    p.setWorkingDirectory(dir);
    p.start("/bin/sh", {"-c", cmd});
    p.waitForFinished(10000);
    return QString::fromUtf8(p.readAllStandardOutput());
}
static void sh(const QString &dir, const QString &cmd)
{
    QProcess p;
    p.setWorkingDirectory(dir);
    p.start("/bin/sh", {"-c", cmd});
    QVERIFY(p.waitForFinished(10000));
    QVERIFY2(p.exitCode() == 0, qPrintable(cmd + "\n" + p.readAllStandardError() + p.readAllStandardOutput()));
}
static void put(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}
static QByteArray get(const QString &path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("(none)"); }

// A workspace on a repository whose only commit holds the given file.
struct Rig {
    QTemporaryDir dir;
    Workspace w;
    explicit Rig(const QByteArray &a = "1\n2\n3\n4\n5\n6\n7\n8\n9\n", const QString &setup = {})
    {
        sh(dir.path(), "git init -q -b main && git config user.name Tester && git config user.email t@t");
        put(path("a.txt"), a);
        sh(dir.path(), "git add . && git commit -q -m first");
        if (!setup.isEmpty()) sh(dir.path(), setup);
        w.openFolder(dir.path());
        settle();
    }
    QString path(const QString &n) const { return dir.path() + "/" + n; }
    GitRepo *git() const { return static_cast<GitRepo *>(w.git()); }
    GitRepos *repos() const { return static_cast<GitRepos *>(w.repos()); }
    void settle() { QTRY_VERIFY(git()->isRepo()); QTest::qWait(30); QTRY_VERIFY(!git()->isBusy()); QTest::qWait(30); QTRY_VERIFY(!git()->isBusy()); }
    void refresh() { git()->refresh(); settle(); }
    QString index(const QString &n = "a.txt") const { return out(dir.path(), "git show :" + n); }
    OpenFile *f() const { return w.currentFile(); }
    void part(const char *action, int from, int to, bool whole)
    {
        if (!f()->isDiff() && git()->fileStatus(git()->relativePath(f()->path())) != "U") QTRY_VERIFY(f()->gutter()->hasBase());
        w.changePart(action, w.pickPart(f(), from, to, whole));
    }
    // Rows of the current diff tab showing these texts (given with their +/-).
    int row(const QString &text) const
    {
        auto *d = static_cast<DiffInfo *>(f()->diffInfoObject());
        for (int i = 0; i < f()->doc()->lineCount(); ++i)
            if (f()->doc()->line(i) == text.mid(1) && d->kindAt(i) == (text.at(0) == '+' ? DiffLineKind::Added : DiffLineKind::Removed)) return i;
        return -1;
    }
};

class TstGitMore : public QObject {
    Q_OBJECT
    static QByteArray part(const QByteArray &a, const QByteArray &b, QSet<int> removed, QSet<int> added, bool reverse = false)
    {
        return GitParts::composeBytes(a, b, {removed, added}, reverse);
    }
private slots:
    void initTestCase() { QCoreApplication::setOrganizationName("EditoriTest"); QStandardPaths::setTestModeEnabled(true); }

    // ---- choosing lines ----
    void partsOfAChange() {
        const QByteArray a = "x\nold1\nold2\ny\n", b = "x\nnew1\nnew2\ny\nz\n";
        QCOMPARE(part(a, b, {1}, {1}), QByteArray("x\nnew1\nold2\ny\n"));
        QCOMPARE(part(a, b, {2}, {2}), QByteArray("x\nold1\nnew2\ny\n"));
        QCOMPARE(part(a, b, {}, {1, 2}), QByteArray("x\nold1\nold2\nnew1\nnew2\ny\n"));
        QCOMPARE(part(a, b, {1, 2}, {}), QByteArray("x\ny\n"));
        QCOMPARE(part(a, b, {}, {4}), QByteArray("x\nold1\nold2\ny\nz\n"));
        QCOMPARE(part(a, b, {1}, {1}, true), QByteArray("x\nold1\nnew2\ny\nz\n"));
        QCOMPARE(part(a, b, {}, {4}, true), QByteArray("x\nnew1\nnew2\ny\n"));
        QCOMPARE(part("a\nb", "a\nb\nc", {}, {2}), QByteArray("a\nb\nc"));
        QCOMPARE(part("a\nb", "A\nb\nc", {}, {2}), QByteArray("a\nb\nc"));   // the old last line gets its line break
        QCOMPARE(part("a\r\nb\r\n", "a\nB\n", {1}, {1}), QByteArray("a\nB\n"));
        QCOMPARE(part("a\r\nb\r\nc\r\n", "a\nB\nc\nd\n", {1}, {1}), QByteArray("a\r\nB\nc\r\n"));
    }
    void partsAddUpToTheWhole() {
        // Making some of the changes and then the rest always gives the new text, and undoing the old one.
        QRandomGenerator rnd(11);
        for (int round = 0; round < 1500; ++round) {
            auto text = [&] { QByteArray t; for (int i = rnd.bounded(9); i > 0; --i) t += QByteArray(1, 'a' + rnd.bounded(4)) + '\n'; return t; };
            const QByteArray a = text(), b = text();
            const auto hunks = diffLines(GitParts::textLines(a), GitParts::textLines(b));
            GitParts::Selection none, all, some;
            for (const DiffHunk &h : hunks) {
                for (int i = 0; i < h.aCount; ++i) { all.removed << h.aStart + i; if (rnd.bounded(2)) some.removed << h.aStart + i; }
                for (int i = 0; i < h.bCount; ++i) { all.added << h.bStart + i; if (rnd.bounded(2)) some.added << h.bStart + i; }
            }
            QCOMPARE(GitParts::composeBytes(a, b, none, false), a);
            QCOMPARE(GitParts::composeBytes(a, b, none, true), b);
            QCOMPARE(GitParts::composeBytes(a, b, all, false), b);
            QCOMPARE(GitParts::composeBytes(a, b, all, true), a);
            GitParts::Selection rest;
            for (int x : all.removed) if (!some.removed.contains(x)) rest.removed << x;
            for (int x : all.added) if (!some.added.contains(x)) rest.added << x;
            auto count = [](const QByteArray &t) { return t.count('\n'); };
            QCOMPARE(count(GitParts::composeBytes(a, b, some, false)), count(a) - some.removed.size() + some.added.size());
            // Staging some is the same as taking everything and undoing the rest, up to the order inside one change.
            QByteArray x = GitParts::composeBytes(a, b, some, false), y = GitParts::composeBytes(a, b, rest, true);
            std::sort(x.begin(), x.end()); std::sort(y.begin(), y.end());
            QCOMPARE(x, y);
        }
    }

    // ---- staging part of a file ----
    void stagesOneChangeFromTheDiff() {
        Rig r;
        put(r.path("a.txt"), "1\nTWO\n3\n4\n5\n6\n7\nEIGHT\n9\n");
        r.refresh();
        QVERIFY(r.w.openDiff(r.path("a.txt"), false));
        QTRY_VERIFY(r.row("+TWO") >= 0);
        r.part("stage", r.row("+TWO"), r.row("+TWO"), true);
        QTRY_COMPARE(r.index(), QString("1\nTWO\n3\n4\n5\n6\n7\n8\n9\n"));
        QTRY_COMPARE(r.row("+TWO"), -1);   // the tab now shows what's left
        QVERIFY(r.row("+EIGHT") >= 0);
        QCOMPARE(get(r.path("a.txt")), QByteArray("1\nTWO\n3\n4\n5\n6\n7\nEIGHT\n9\n"));
        QTRY_COMPARE(r.git()->stagedCount(), 1);
        // and back
        QVERIFY(r.w.openDiff(r.path("a.txt"), true));
        QTRY_VERIFY(r.row("+TWO") >= 0);
        r.part("unstage", r.row("-2"), r.row("+TWO"), false);
        QTRY_COMPARE(r.git()->stagedCount(), 0);
        QCOMPARE(r.index(), QString("1\n2\n3\n4\n5\n6\n7\n8\n9\n"));
    }
    void stagesSingleLines() {
        Rig r("a\nb\n");
        put(r.path("a.txt"), "a\nn1\nn2\nn3\nb\n");
        r.refresh();
        QVERIFY(r.w.openDiff(r.path("a.txt"), false));
        QTRY_VERIFY(r.row("+n2") >= 0);
        r.part("stage", r.row("+n2"), r.row("+n2"), false);
        QTRY_COMPARE(r.index(), QString("a\nn2\nb\n"));
    }
    void stagesUnsavedTextAsShown() {
        Rig r("a\nb\n");
        r.w.openFile(r.path("a.txt"));
        r.f()->doc()->type("unsaved\n");
        r.part("stage", 0, 0, true);
        QTRY_COMPARE(r.index(), QString("unsaved\na\nb\n"));
        QCOMPARE(get(r.path("a.txt")), QByteArray("a\nb\n"));
    }
    void partOfANewFileAndItsMode() {
        Rig r;
        put(r.path("run.sh"), "one\ntwo\n");
        sh(r.dir.path(), "chmod +x run.sh");
        r.refresh();
        QVERIFY(r.w.openDiff(r.path("run.sh"), false));
        QTRY_VERIFY(r.row("+two") >= 0);
        r.part("stage", r.row("+two"), r.row("+two"), false);
        QTRY_COMPARE(r.index("run.sh"), QString("two\n"));
        QVERIFY(out(r.dir.path(), "git ls-files -s run.sh").startsWith("100755"));
    }
    void lineEndingsAreConvertedLikeGitDoes() {
        Rig r("1\n2\n3\n", "git config core.autocrlf true");
        put(r.path("a.txt"), "one\r\n2\r\n3\r\n4\r\n");
        r.refresh();
        QVERIFY(r.w.openDiff(r.path("a.txt"), false));
        QTRY_VERIFY(r.row("+one") >= 0);
        r.part("stage", r.row("+one"), r.row("+one"), true);
        QTRY_COMPARE(r.index(), QString("one\n2\n3\n"));
    }
    void changedMeanwhileIsRefused() {
        Rig r;
        put(r.path("a.txt"), "1\nTWO\n3\n4\n5\n6\n7\n8\n9\n");
        r.refresh();
        QVERIFY(r.w.openDiff(r.path("a.txt"), false));
        QTRY_VERIFY(r.row("+TWO") >= 0);
        put(r.path("a.txt"), "new first\n1\nTWO\n3\n4\n5\n6\n7\n8\n9\n");
        QSignalSpy done(r.repos(), &GitRepos::operationFinished);
        r.part("stage", r.row("+TWO"), r.row("+TWO"), true);
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.at(0).at(1).toBool(), false);
        QCOMPARE(r.index(), QString("1\n2\n3\n4\n5\n6\n7\n8\n9\n"));
    }
    void discardsOneChange() {
        Rig r("1\n2\n3\n4\n5\n6\n7\n8\nlast");
        const QByteArray changed = "1\nTWO\n3\n4\n5\n6\n7\nEIGHT\nLAST\nmore\n";
        put(r.path("a.txt"), changed);
        r.refresh();
        // Not open: written to disk.
        QVERIFY(r.w.openDiff(r.path("a.txt"), false));
        QTRY_VERIFY(r.row("+TWO") >= 0);
        r.part("discard", r.row("+TWO"), r.row("+TWO"), true);
        QTRY_COMPARE(get(r.path("a.txt")), QByteArray("1\n2\n3\n4\n5\n6\n7\nEIGHT\nLAST\nmore\n"));
        // Open: an edit that can be undone.
        r.w.openFile(r.path("a.txt"));
        r.part("discard", 8, 8, true);
        QTRY_COMPARE(r.f()->doc()->text(), QString("1\n2\n3\n4\n5\n6\n7\n8\nlast\n"));
        r.f()->doc()->undo();
        QCOMPARE(r.f()->doc()->text(), QString("1\n2\n3\n4\n5\n6\n7\nEIGHT\nLAST\nmore\n"));
        // Unsaved edits elsewhere stay unsaved.
        r.f()->doc()->setCursor({0, 0});
        r.f()->doc()->type("0");
        r.part("discard", 8, 8, true);
        QTRY_COMPARE(r.f()->doc()->text(), QString("01\n2\n3\n4\n5\n6\n7\n8\nlast\n"));
        QVERIFY(r.f()->isModified());
    }
    void discardingADeletionAndEverything() {
        Rig r("1\n2\n3\n");
        r.w.openFile(r.path("a.txt"));
        r.f()->doc()->setText("");
        r.part("discard", 0, 0, true);
        QTRY_COMPARE(r.f()->doc()->text().trimmed(), QString("1\n2\n3"));
        r.f()->doc()->setText("1\n3\n");
        r.part("discard", 1, 1, true);
        QTRY_COMPARE(r.f()->doc()->text(), QString("1\n2\n3\n"));
    }

    void linksAreNeverWrittenThrough() {
        Rig r("a\n", "echo b > b.txt && ln -s a.txt link && git add . && git commit -qm link");
        r.w.openFile(r.path("link"));   // unchanged: nothing to show or act on
        QTest::qWait(200);
        QVERIFY(!r.f()->gutter()->hasBase());
        QVERIFY(!r.w.pickPart(r.f(), 0, 0, true).isValid());
        r.w.closeTab(0, 0);
        sh(r.dir.path(), "ln -sfn b.txt link");
        r.refresh();
        QVERIFY(r.w.openDiff(r.path("link"), false));
        QTRY_VERIFY(r.row("+b.txt") >= 0);
        QVERIFY(r.row("-a.txt") >= 0);
        QVERIFY(!r.w.pickPart(r.f(), r.row("+b.txt"), r.row("+b.txt"), true).isValid());
        QCOMPARE(get(r.path("b.txt")), QByteArray("b\n"));
    }
    void aPickedPartIsOnlyGoodForWhatWasShown() {
        Rig r;
        put(r.path("a.txt"), "1\n2\nTHREE\n4\n5\n6\n7\n8\n9\n");
        r.refresh();
        QVERIFY(r.w.openDiff(r.path("a.txt"), false));
        QTRY_VERIFY(r.row("+THREE") >= 0);
        const QVariant picked = r.w.pickPart(r.f(), r.row("+THREE"), r.row("+THREE"), true);   // a dialog opens...
        const QByteArray now = "new\nlines\n1\n2\nTHREE\n4\n5\n6\n7\n8\n9\n";
        put(r.path("a.txt"), now);
        r.refresh();
        QTRY_VERIFY(r.row("+new") >= 0);
        r.w.changePart("discard", picked);   // ...and is answered after the diff has moved on
        QTRY_VERIFY(r.w.notice().contains("changed in the meantime"));
        QCOMPARE(get(r.path("a.txt")), now);
    }
    void typingWhileGitIsBusyIsntMistakenForTheChange() {
        Rig r("1\n2\n3\n4\n5\n6\n", "printf '#!/bin/sh\nsleep 0.7\n' > .git/hooks/pre-commit && chmod +x .git/hooks/pre-commit && echo x > x && git add x");
        r.w.openFile(r.path("a.txt"));
        QTRY_VERIFY(r.f()->gutter()->hasBase());
        r.f()->doc()->setText("1\nTWO\n3\n4\n5\nSIX\n");
        r.git()->commit("slow", false);
        r.part("discard", 5, 5, true);
        r.f()->doc()->setCursor({0, 0});
        r.f()->doc()->type("a\nb\nc\nd\n");
        QTRY_VERIFY(r.w.notice().contains("changed in the meantime"));
        QCOMPARE(r.f()->doc()->text(), QString("a\nb\nc\nd\n1\nTWO\n3\n4\n5\nSIX\n"));
    }
    void stagingADeletionAndUnstagingPartOfIt() {
        Rig r("1\n2\n", "chmod +x a.txt && git commit -qam x && rm a.txt");
        QVERIFY(r.w.openDiff(r.path("a.txt"), false));
        QTRY_VERIFY(r.row("-1") >= 0);
        r.part("stage", r.row("-1"), r.row("-1"), true);
        QTRY_COMPARE(out(r.dir.path(), "git status --porcelain"), QString("D  a.txt\n"));
        QVERIFY(r.w.openDiff(r.path("a.txt"), true));
        QTRY_VERIFY(r.row("-2") >= 0);
        r.settle();
        r.part("unstage", r.row("-2"), r.row("-2"), false);
        QTRY_COMPARE(r.index(), QString("2\n"));
        QVERIFY(out(r.dir.path(), "git ls-files -s a.txt").startsWith("100755"));
    }
    void filteredFilesOnlyAsAWhole() {
        Rig r("secret\n", "git config filter.rot.clean 'tr a-z b-za' && git config filter.rot.smudge 'tr b-za a-z' && echo '*.txt filter=rot' > .gitattributes "
                           "&& git add . && git commit -qm f && echo more >> a.txt");
        const QByteArray before = get(r.path("a.txt"));
        QVERIFY(r.w.openDiff(r.path("a.txt"), false));
        QTRY_VERIFY(r.row("+more") >= 0);
        QSignalSpy done(r.repos(), &GitRepos::operationFinished);
        r.part("discard", r.row("+more"), r.row("+more"), true);
        r.part("stage", r.row("+more"), r.row("+more"), true);
        QTRY_COMPARE(done.size(), 2);
        QCOMPARE(done.at(0).at(1).toBool(), false);
        QCOMPARE(get(r.path("a.txt")), before);
    }
    void mixedLineEndingsAreLeftAlone() {
        Rig r("1\r\n2\n3\r\n4\n5\r\n");
        put(r.path("a.txt"), "1\r\nTWO\n3\r\n4\n5\r\nsix\r\n");
        r.refresh();
        QVERIFY(r.w.openDiff(r.path("a.txt"), false));
        QTRY_VERIFY(r.row("+TWO") >= 0);
        r.part("discard", r.row("+TWO"), r.row("+TWO"), true);
        QTRY_COMPARE(get(r.path("a.txt")), QByteArray("1\r\n2\n3\r\n4\n5\r\nsix\r\n"));
        r.w.openFile(r.path("a.txt"));
        r.part("stage", 5, 5, true);
        QTRY_COMPARE(out(r.dir.path(), "git show :a.txt | od -c | grep -c r"), QString("2\n"));
        QCOMPARE(out(r.dir.path(), "git diff --cached --numstat").left(3), QString("1\t0"));
    }
    void namesThatLookLikeRevisions() {
        Rig r("x\n", "echo one > 1:foo.txt && git add . && git commit -qm n && echo two >> 1:foo.txt");
        QVERIFY(r.w.openDiff(r.path("1:foo.txt"), false));
        QTRY_VERIFY(r.row("+two") >= 0);
        QCOMPARE(r.row("+one"), -1);
        r.part("stage", r.row("+two"), r.row("+two"), true);
        QTRY_COMPARE(out(r.dir.path(), "git show :0:1:foo.txt"), QString("one\ntwo\n"));
    }

    // ---- commits ----
    void amendingOnlyEverTouchesTheCommitShown() {
        Rig r("1\n", "git branch other && echo 2 > b && git add b && git commit -qm second && echo 3 > c && git add c && git commit -qm third");
        r.git()->setDraft("my long draft");
        r.git()->beginAmend();
        QTRY_COMPARE(r.git()->draft(), QString("third"));
        r.git()->cancelAmend();
        QCOMPARE(r.git()->draft(), QString("my long draft"));
        r.git()->setDraft("");
        r.git()->beginAmend();
        QTRY_VERIFY(r.git()->isAmending());
        r.git()->undoCommit();
        QVERIFY(!r.git()->isAmending());
        QTRY_COMPARE(r.git()->draft(), QString("third"));
        r.settle();
        r.git()->commit("third again", false);
        QTRY_COMPARE(out(r.dir.path(), "git log --format=%s"), QString("third again\nsecond\nfirst\n"));
        r.settle();
        // Something moves the branch behind its back.
        r.git()->beginAmend();
        QTRY_VERIFY(r.git()->isAmending());
        sh(r.dir.path(), "git checkout -q other");
        QSignalSpy done(r.repos(), &GitRepos::operationFinished);
        r.git()->commit("oops", false);
        QTRY_VERIFY(!r.git()->isAmending());
        r.settle();
        QCOMPARE(out(r.dir.path(), "git log --format=%s"), QString("first\n"));
    }
    void fetchPullPushAndMergeFromARemote() {
        QTemporaryDir remote, other;
        sh(remote.path(), "git init -q --bare -b main");
        Rig r("1\n", "git remote add origin " + remote.path());
        QSignalSpy done(r.repos(), &GitRepos::operationFinished);
        auto next = [&](int n) { QTRY_COMPARE(done.size(), n); QVERIFY2(done.last().at(1).toBool(), qPrintable(done.last().at(2).toString())); r.settle(); };
        r.git()->push();
        next(1);
        QVERIFY(r.git()->hasUpstream() && r.git()->headIsPushed());
        sh(other.path(), "git clone -q " + remote.path() + " c && cd c && git config user.name O && git config user.email o@o && echo 2 > b && git add b && git commit -qm theirs "
                         "&& git push -q && git checkout -q -b topic && echo 3 > c && git add c && git commit -qm topic && git push -q -u origin topic");
        r.git()->fetch();
        next(2);
        QCOMPARE(r.git()->behind(), 1);
        r.git()->pull();
        next(3);
        QCOMPARE(get(r.path("b")), QByteArray("2\n"));
        r.git()->mergeBranch("origin/topic");
        next(4);
        QCOMPARE(get(r.path("c")), QByteArray("3\n"));
        QCOMPARE(r.git()->ahead(), 1);
        r.git()->push();
        next(5);
        QCOMPARE(out(remote.path(), "git log -1 --format=%s main"), QString("topic\n"));
    }
    void aMergeEndsAmending() {
        Rig r("1\n", "git checkout -q -b t && echo t > a.txt && git commit -qam t && git checkout -q main && echo m > a.txt && git commit -qam m");
        r.git()->beginAmend();
        QTRY_VERIFY(r.git()->isAmending());
        r.git()->mergeBranch("t");
        QTRY_COMPARE(r.git()->operation(), QString("merge"));
        QVERIFY(!r.git()->isAmending());
        QCOMPARE(r.git()->draft(), QString("Merge branch 't'"));
    }
    void undoingAMergeIsRefused() {
        Rig r("1\n", "git checkout -q -b t && echo t > t && git add t && git commit -qm t && git checkout -q main && echo m > m && git add m && git commit -qm m && git merge -q --no-edit t");
        const QString head = out(r.dir.path(), "git rev-parse HEAD");
        QSignalSpy done(r.repos(), &GitRepos::operationFinished);
        r.git()->undoCommit();
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.at(0).at(1).toBool(), false);
        QCOMPARE(out(r.dir.path(), "git rev-parse HEAD"), head);
    }
    void stashShowsItsNewFilesToo() {
        Rig r("1\n", "echo n > new.txt && echo 2 > a.txt && git stash push -qu");
        QTRY_COMPARE(r.git()->stashes().size(), 1);
        QSignalSpy files(r.git(), &GitRepo::commitFilesReady);
        r.git()->listStashFiles(r.git()->stashes().first().toMap().value("oid").toString());
        QTRY_COMPARE(files.size(), 1);
        const QVariantList l = files.at(0).at(1).toList();
        QCOMPARE(l.size(), 2);
        const QVariantMap n = l.at(1).toMap();
        QCOMPARE(n.value("rel").toString(), QString("new.txt"));
        QVERIFY(r.w.openCommitDiff(r.git(), n.value("oid").toString(), "new.txt", {}));
        QTRY_VERIFY(r.row("+n") >= 0);
    }
    void branchNotTheTagOfThatName() {
        Rig r("1\n", "git tag topic && git checkout -q -b topic && echo t > t && git add t && git commit -qm t && git checkout -q main && echo m > m && git add m && git commit -qm m");
        r.git()->mergeBranch("topic");
        QTRY_COMPARE(out(r.dir.path(), "git log -1 --format=%s"), QString("Merge branch 'topic'\n"));
        QVERIFY(QFileInfo::exists(r.path("t")));
    }
    void severalCherryPicks() {
        Rig r("1\n", "git checkout -q -b t && echo a > a.txt && git commit -qam ta && echo z > z && git add z && git commit -qm tz && git checkout -q main && echo b > a.txt && git commit -qam m "
                      "&& (git cherry-pick t~1 t >/dev/null 2>&1 || true)");
        QTRY_COMPARE(r.git()->operation(), QString("cherry-pick"));
        r.git()->takeSide("a.txt", false);
        QTRY_COMPARE(r.git()->conflictCount(), 0);
        r.settle();
        QVERIFY(!r.git()->canContinue());
        r.git()->commit("ta", false);
        QTRY_VERIFY(r.git()->canContinue());   // one more to go
        r.settle();
        r.git()->continueOperation();
        QTRY_COMPARE(r.git()->operation(), QString());
        QCOMPARE(out(r.dir.path(), "git log --format=%s"), QString("tz\nta\nm\nfirst\n"));
    }
    void amendAndUndo() {
        Rig r;
        r.git()->setDraft("");
        r.git()->beginAmend();
        QTRY_VERIFY(r.git()->isAmending());
        QCOMPARE(r.git()->draft(), QString("first"));
        put(r.path("b.txt"), "b\n");
        r.refresh();
        r.git()->stage({"b.txt"});
        r.git()->setDraft("first, better");
        r.git()->commit(r.git()->draft(), false);
        QTRY_VERIFY(!r.git()->isAmending());
        QCOMPARE(out(r.dir.path(), "git log --format=%s"), QString("first, better\n"));
        QCOMPARE(r.git()->draft(), QString());
        QSignalSpy done(r.repos(), &GitRepos::operationFinished);
        r.git()->undoCommit();
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.at(0).at(1).toBool(), false);   // it's the first one
        put(r.path("c.txt"), "c\n");
        r.refresh();
        r.git()->stageAll();
        r.git()->commit("second", false);
        QTRY_COMPARE(out(r.dir.path(), "git log --format=%s"), QString("second\nfirst, better\n"));
        r.settle();
        r.git()->undoCommit();
        QTRY_COMPARE(r.git()->draft(), QString("second"));
        QTRY_COMPARE(r.git()->stagedCount(), 1);
    }
    void stashAndBack() {
        Rig r;
        put(r.path("a.txt"), "changed\n");
        put(r.path("new.txt"), "n\n");
        r.refresh();
        r.git()->stash("try it");
        QTRY_COMPARE(r.git()->stashes().size(), 1);
        QVERIFY(!QFileInfo::exists(r.path("new.txt")));
        const QVariantMap s = r.git()->stashes().first().toMap();
        QVERIFY(s.value("text").toString().contains("try it"));
        // The list has moved since it was shown.
        sh(r.dir.path(), "echo x > a.txt && git stash push -q -m other");
        QSignalSpy done(r.repos(), &GitRepos::operationFinished);
        r.git()->useStash(s.value("ref").toString(), s.value("oid").toString(), "drop");
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.at(0).at(1).toBool(), false);
        QTRY_COMPARE(r.git()->stashes().size(), 2);
        const QVariantMap mine = r.git()->stashes().at(1).toMap();
        r.git()->useStash(mine.value("ref").toString(), mine.value("oid").toString(), "pop");
        QTRY_COMPARE(get(r.path("a.txt")), QByteArray("changed\n"));
        QTRY_COMPARE(r.git()->stashes().size(), 1);
        QCOMPARE(get(r.path("new.txt")), QByteArray("n\n"));
    }

    // ---- conflicts ----
    void findsAndResolvesConflicts() {
        Document d;
        d.setText("a\n<<<<<<< HEAD\nours\n||||||| base\nwas\n=======\ntheirs\nmore\n>>>>>>> topic\nb\n<<<<<<< HEAD\n=======\nx\n>>>>>>> topic");
        Conflicts c(&d);
        c.refresh();
        QCOMPARE(c.count(), 2);
        QCOMPARE(c.at(0).value("theirs").toString(), QString("topic"));
        QCOMPARE(int(c.partAt(2)), int(Conflicts::Ours));
        QCOMPARE(int(c.partAt(4)), int(Conflicts::Base));
        QCOMPARE(int(c.partAt(7)), int(Conflicts::Theirs));
        QCOMPARE(c.next(1, 1), 10);
        QCOMPARE(c.next(10, 1), 1);
        c.resolve(1, "theirs");
        QVERIFY(d.text().endsWith("b\nx"));
        c.resolve(0, "both");
        QCOMPARE(d.text(), QString("a\nours\ntheirs\nmore\nb\nx"));
        QCOMPARE(c.count(), 0);
        d.undo();
        QTRY_COMPARE(c.count(), 1);
        c.resolve(0, "ours");
        QCOMPARE(d.text(), QString("a\nours\nb\nx"));
        d.setText("=======\nTitle\n=======\n<<<<<<< not\nclosed\n");
        c.refresh();
        QCOMPARE(c.count(), 0);
    }
    void conflictsThatCantBeToldApart() {
        Document d;
        d.setText("<<<<<<< HEAD\nInstall\n=======\nours\n=======\nSetup\n>>>>>>> t");
        Conflicts c(&d);
        c.refresh();
        QCOMPARE(c.count(), 1);
        QVERIFY(c.at(0).value("unclear").toBool());
        const QString before = d.text();
        c.resolve(0, "ours");
        QCOMPARE(d.text(), before);
        QVERIFY(Conflicts::hasLeftovers({"=======", "x", ">>>>>>> t"}));
        QVERIFY(Conflicts::hasLeftovers({"<<<<<<<<<<<< HEAD"}));
        QVERIFY(!Conflicts::hasLeftovers({"Title", "=======", "<<<<", "a <<<<<<< b"}));
    }
    void takingASideWithUnsavedEdits() {
        Rig r("1\n", "git checkout -q -b t && echo t > a.txt && git commit -qam t && git checkout -q main && echo m > a.txt && git commit -qam m && (git merge t >/dev/null || true)");
        r.w.openFile(r.path("a.txt"));
        r.f()->doc()->type("edit ");
        r.w.takeSide(r.git(), "a.txt", false);
        QTRY_COMPARE(r.f()->doc()->text(), QString("t\n"));
        QVERIFY(!r.f()->isModified());
        QTRY_COMPARE(r.git()->conflictCount(), 0);
    }
    void mergeWithConflicts() {
        Rig r("1\n2\n3\n", "git checkout -q -b topic && echo topic > a.txt && git commit -qam topic && git checkout -q main && echo main > a.txt && git commit -qam main");
        QSignalSpy done(r.repos(), &GitRepos::operationFinished);
        r.git()->mergeBranch("topic");
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.at(0).at(1).toBool(), false);
        QTRY_COMPARE(r.git()->operation(), QString("merge"));
        QCOMPARE(r.git()->conflictCount(), 1);
        QCOMPARE(r.git()->draft(), QString("Merge branch 'topic'"));
        put(r.path("other.txt"), "o\n");
        r.refresh();
        r.git()->stageAll();   // doesn't mark the conflict as settled
        r.settle();
        QCOMPARE(r.git()->conflictCount(), 1);
        r.git()->commit("x", false);
        QTRY_COMPARE(done.size(), 2);
        QCOMPARE(done.at(1).at(1).toBool(), false);
        r.w.openFile(r.path("a.txt"));
        QCOMPARE(r.f()->conflicts()->count(), 1);
        r.git()->abortOperation();
        QTRY_COMPARE(r.git()->operation(), QString());
        QCOMPARE(r.git()->draft(), QString());
        QCOMPARE(get(r.path("a.txt")), QByteArray("main\n"));
        r.git()->mergeBranch("topic");
        QTRY_COMPARE(r.git()->conflictCount(), 1);
        r.git()->takeSide("a.txt", false);
        QTRY_COMPARE(r.git()->conflictCount(), 0);
        QCOMPARE(get(r.path("a.txt")), QByteArray("topic\n"));
        r.git()->commit(r.git()->draft(), false);
        QTRY_COMPARE(r.git()->operation(), QString());
        QCOMPARE(out(r.dir.path(), "git log -1 --format=%s"), QString("Merge branch 'topic'\n"));
    }
    void rebaseContinues() {
        qputenv("GIT_EDITOR", "false");   // the user's own mustn't get in the way
        Rig r("1\n", "git checkout -q -b topic && echo topic > a.txt && git commit -qam topic && git checkout -q main && echo main > a.txt && git commit -qam main "
                     "&& git checkout -q topic && (git rebase main >/dev/null 2>&1 || true)");
        QTRY_COMPARE(r.git()->operation(), QString("rebase"));
        r.git()->takeSide("a.txt", false);
        QTRY_COMPARE(r.git()->conflictCount(), 0);
        r.settle();
        r.git()->continueOperation();
        QTRY_COMPARE(r.git()->operation(), QString());
        QCOMPARE(out(r.dir.path(), "git log --format=%s"), QString("topic\nmain\nfirst\n"));
    }

    // ---- history and blame ----
    void historyOfAFileAcrossRenames() {
        Rig r("1\n2\n3\n", "git mv a.txt b.txt && git commit -qm moved && echo 4 >> b.txt && git commit -qam 'more\n\nbody' && echo x > c && git add c && git commit -qm unrelated");
        auto *log = static_cast<GitLog *>(r.w.gitLog());
        log->setPageSize(2);
        // A list asks for more the moment the model is reset; that mustn't load a page twice.
        connect(log, &QAbstractItemModel::modelReset, log, [log] { if (log->canFetchMore({})) log->fetchMore({}); });
        log->setActive(true);
        QTRY_COMPARE(log->rowCount(), 2);
        auto get_ = [&](int i, int role) { return log->data(log->index(i), role).toString(); };
        QCOMPARE(get_(0, GitLog::SubjectRole), QString("unrelated"));
        log->fetchMore({});
        QTRY_COMPARE(log->rowCount(), 4);
        log->toggle(0);
        QTRY_COMPARE(log->rowCount(), 5);
        QCOMPARE(get_(1, GitLog::RelRole), QString("c"));
        log->toggle(0);
        QCOMPARE(log->rowCount(), 4);
        log->setFile("b.txt");
        QTRY_COMPARE(log->rowCount(), 2);
        log->fetchMore({});
        QTRY_COMPARE(log->rowCount(), 3);
        QCOMPARE(get_(0, GitLog::SubjectRole), QString("more"));
        QCOMPARE(get_(1, GitLog::OrigRole), QString("a.txt"));
        QCOMPARE(get_(2, GitLog::RelRole), QString("a.txt"));
        QVERIFY(r.w.openCommitDiff(r.git(), get_(0, GitLog::OidRole), "b.txt", {}));
        QTRY_VERIFY(r.row("+4") >= 0);
        QCOMPARE(r.f()->diffKind(), QString("commit"));
        QVERIFY(r.w.openCommitDiff(r.git(), get_(2, GitLog::OidRole), "a.txt", {}));   // the first commit
        QTRY_VERIFY(r.row("+1") >= 0);
        QCOMPARE(r.w.activeGroup()->count(), 1);   // takes the previous one's place
        // A new commit shows up at the top.
        sh(r.dir.path(), "echo 5 >> b.txt && git commit -qam latest");
        r.refresh();
        QTRY_COMPARE(get_(0, GitLog::SubjectRole), QString("latest"));
    }
    void signaturesInTheLogDontConfuseIt() {
        Rig r("1\n", "git config log.showSignature true && echo 2 >> a.txt && git commit -qam 'second\n\nbody'");
        auto *log = static_cast<GitLog *>(r.w.gitLog());
        log->setActive(true);
        QTRY_COMPARE(log->rowCount(), 2);
        r.git()->beginAmend();
        QTRY_VERIFY(r.git()->draft().startsWith("second"));
    }
    void newerSlowReadReplacesTheOlder() {
        Rig r;
        int first = 0, second = 0;
        r.git()->read({"-c", "alias.slow=!sleep 5", "slow"}, {}, [&](bool ok, const QByteArray &) { first = ok ? 1 : -1; }, "x");
        QTest::qWait(50);
        QElapsedTimer t;
        t.start();
        r.git()->read({"--version"}, {}, [&](bool ok, const QByteArray &) { second = ok ? 1 : -1; }, "x");
        QTRY_COMPARE(second, 1);
        QCOMPARE(first, -1);
        QVERIFY(t.elapsed() < 2000);
    }
    void blameFollowsEdits() {
        Rig r("1\n2\n3\n", "git config user.name Other && printf '1\n2\nthree\n' > a.txt && git commit -qam third");
        auto *b = static_cast<GitBlame *>(r.w.blame());
        r.w.openFile(r.path("a.txt"));
        QTRY_VERIFY(b->at(0).value("text").toString().contains("first"));
        QVERIFY(b->at(2).value("text").toString().startsWith("Other"));
        QCOMPARE(b->at(2).value("oid").toString(), out(r.dir.path(), "git rev-parse HEAD").trimmed());
        r.f()->doc()->setCursor({0, 1});
        r.f()->doc()->newline();
        r.f()->doc()->type("new");
        QCOMPARE(b->at(1).value("oid").toString(), QString());
        QVERIFY(b->at(3).value("text").toString().startsWith("Other"));
        QTRY_VERIFY(b->at(0).value("text").toString().contains("first"));   // asked again: line 1 itself wasn't changed
        QCOMPARE(b->at(1).value("text").toString(), QString("Not committed yet"));
    }

    // ---- several repositories ----
    void repositoriesInSubfolders() {
        QTemporaryDir dir;
        for (const char *n : {"one", "deep/two", "node_modules/pkg", "build/dep"})
            sh(dir.path(), QString("mkdir -p %1 && cd %1 && git init -q -b main && git config user.name T && git config user.email t@t && echo a > f.txt && git add . && git commit -qm c").arg(n));
        put(dir.path() + "/deep/two/f.txt", "changed\n");
        Workspace w;
        w.openFolder(dir.path());
        auto *repos = static_cast<GitRepos *>(w.repos());
        QTRY_COMPARE(repos->count(), 2);
        QCOMPARE(repos->all().at(0)->label(), QString("deep/two"));
        QVERIFY(static_cast<GitRepo *>(w.git())->isRepo());   // one of them, though the folder itself isn't one
        QTRY_COMPARE(repos->totalChanges(), 1);
        QCOMPARE(repos->statusOf(dir.path() + "/deep/two/f.txt", false), QString("M"));
        QCOMPARE(repos->statusOf(dir.path() + "/deep", true), QString("M"));
        QCOMPARE(repos->statusOf(dir.path() + "/one", true), QString());
        w.openFile(dir.path() + "/one/f.txt");
        QCOMPARE(static_cast<GitRepo *>(w.git())->label(), QString("one"));   // follows the file
        QVERIFY(w.openDiff(dir.path() + "/deep/two/f.txt", false));
        QCOMPARE(static_cast<GitRepo *>(w.git())->label(), QString("deep/two"));
        QTRY_VERIFY(w.currentFile()->doc()->text().contains("changed"));
        // One is added and one goes away.
        sh(dir.path(), "rm -rf one && git clone -q deep/two three");
        w.refreshFromDisk();
        QTRY_VERIFY(repos->count() == 2 && repos->all().at(1)->label() == "three");
    }
    void repositoryInsideARepository() {
        Rig r("1\n", "mkdir sub && cd sub && git init -q -b main && git config user.name T && git config user.email t@t && echo s > s.txt && git add . && git commit -qm s && echo t > s.txt");
        QTRY_COMPARE(r.repos()->count(), 2);
        put(r.path("mine.txt"), "m\n");
        r.repos()->select(r.repos()->all().at(0));
        r.refresh();
        QCOMPARE(r.git()->changeCount(), 1);   // the inner repository isn't a change of the outer one
        r.git()->stageAll();
        QTRY_COMPARE(r.git()->stagedCount(), 1);
        QCOMPARE(out(r.dir.path(), "git ls-files"), QString("a.txt\nmine.txt\n"));
        QCOMPARE(r.repos()->repoFor(r.path("sub/s.txt"))->label(), QString("sub"));
        QCOMPARE(r.repos()->statusOf(r.path("sub/s.txt"), false), QString("M"));
        r.w.openFile(r.path("sub/s.txt"));
        QCOMPARE(r.git()->label(), QString("sub"));
        r.part("stage", 0, 0, true);
        QTRY_COMPARE(out(r.path("sub"), "git show :s.txt"), QString("t\n"));
    }
    void aBrokenRepositoryIsntOneOfItsOwn() {
        Rig r("1\n", "mkdir -p sub/.git && echo 'ref: refs/heads/x' > sub/.git/HEAD && mkdir ok && cd ok && git init -q");
        QTRY_COMPARE(r.repos()->count(), 2);
        QTest::qWait(200);
        QCOMPARE(r.repos()->count(), 2);
        QCOMPARE(r.repos()->all().at(1)->label(), QString("ok"));
    }
    void leavingTheFolderLetsGitFinish() {
        QTemporaryDir other;
        Rig r("1\n", "mkdir sub && cd sub && git init -q -b main && git config user.name T && git config user.email t@t "
                      "&& printf '#!/bin/sh\nsleep 0.6\n' > .git/hooks/pre-commit && chmod +x .git/hooks/pre-commit && echo s > s && git add s");
        QTRY_COMPARE(r.repos()->count(), 2);
        r.repos()->select(r.repos()->all().at(1));
        r.settle();
        r.git()->commit("nested", false);
        QTest::qWait(150);
        r.w.openFolder(other.path());
        QTRY_COMPARE(out(r.path("sub"), "git log --format=%s 2>/dev/null"), QString("nested\n"));
    }
    void eachRepositoryKeepsItsDraft() {
        Rig r("1\n", "mkdir sub && cd sub && git init -q -b main");
        QTRY_COMPARE(r.repos()->count(), 2);
        r.repos()->select(r.repos()->all().at(0));
        r.git()->setDraft("outer");
        r.repos()->select(r.repos()->all().at(1));
        QCOMPARE(r.git()->draft(), QString());
        r.repos()->select(r.repos()->all().at(0));
        QCOMPARE(r.git()->draft(), QString("outer"));
    }
};
QTEST_MAIN(TstGitMore)
#include "tst_gitmore.moc"
