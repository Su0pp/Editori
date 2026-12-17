#include <QtTest>
#include <QTemporaryDir>
#include "workspace.h"
#include "editorgroup.h"
#include "openfile.h"
#include "document.h"

static void writeFile(const QString &path, const QByteArray &data)
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

static void flushDeletes() { QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); }

class TstGroups : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    QString a, b, c;
private slots:
    void initTestCase() {
        a = dir.filePath("a.cpp"); b = dir.filePath("b.py"); c = dir.filePath("c.txt");
        writeFile(a, "int a;\n"); writeFile(b, "b = 1\n"); writeFile(c, "c\n");
    }
    void opensIntoActiveGroup() {
        Workspace w;
        QVERIFY(w.openFile(a));
        QCOMPARE(w.groupCount(), 1);
        QCOMPARE(w.group(0)->count(), 1);
        QCOMPARE(w.currentFile()->name(), QString("a.cpp"));
        QVERIFY(w.openFile(a));  // already open: no duplicate tab
        QCOMPARE(w.group(0)->count(), 1);
    }
    void previewReplacedBySingleClick() {
        Workspace w;
        w.openFile(a, true);
        w.openFile(b, true);
        QCOMPARE(w.group(0)->count(), 1);
        QCOMPARE(w.currentFile()->name(), QString("b.py"));
        QVERIFY(w.group(0)->isPreview(0));
    }
    void previewPinnedByEdit() {
        Workspace w;
        w.openFile(a, true);
        w.currentFile()->doc()->type("x");
        QVERIFY(!w.group(0)->isPreview(0));
        w.openFile(b, true);
        QCOMPARE(w.group(0)->count(), 2);
    }
    void reopenAsPermanentPins() {
        Workspace w;
        w.openFile(a, true);
        w.openFile(a, false);
        QVERIFY(!w.group(0)->isPreview(0));
    }
    void sameFileSharedAcrossGroups() {
        Workspace w;
        w.openFile(a);
        w.splitRight();
        QCOMPARE(w.groupCount(), 2);
        QCOMPARE(w.activeGroupIndex(), 1);
        QCOMPARE(w.group(1)->currentFile(), w.group(0)->currentFile());
    }
    void splitIsCappedAtThree() {
        Workspace w;
        w.openFile(a);
        w.splitRight(); w.splitRight(); w.splitRight();
        QCOMPARE(w.groupCount(), 3);
    }
    void closeSharedTabNeedsNoPrompt() {
        Workspace w;
        w.openFile(a);
        w.currentFile()->doc()->type("x");
        w.splitRight();
        QVERIFY(!w.tabNeedsPrompt(0, 0));
        w.closeTab(0, 0);
        QCOMPARE(w.groupCount(), 1);  // group 0 emptied; the remaining group becomes group 0
        QVERIFY(w.tabNeedsPrompt(0, 0));
        w.currentFile()->doc()->undo();
    }
    void closeLastRefDeletesFile() {
        Workspace w;
        w.openFile(c);
        QPointer<OpenFile> f = w.currentFile();
        w.closeTab(0, 0);
        flushDeletes();
        QVERIFY(f.isNull());
        QCOMPARE(w.group(0)->count(), 0);
        QVERIFY(!w.currentFile());
    }
    void emptyNonFirstGroupRemoved() {
        Workspace w;
        w.openFile(a);
        w.splitRight();
        w.closeTab(1, 0);
        QCOMPARE(w.groupCount(), 1);
        QCOMPARE(w.activeGroupIndex(), 0);
    }
    void moveTabToNextGroup() {
        Workspace w;
        w.openFile(a);
        w.openFile(b);
        w.moveTab(1);
        QCOMPARE(w.groupCount(), 2);
        QCOMPARE(w.group(0)->count(), 1);
        QCOMPARE(w.group(0)->currentFile()->name(), QString("a.cpp"));
        QCOMPARE(w.group(1)->currentFile()->name(), QString("b.py"));
        QCOMPARE(w.activeGroupIndex(), 1);
        w.moveTab(-1);  // back: group 1 empties and is removed
        QCOMPARE(w.groupCount(), 1);
        QCOMPARE(w.group(0)->count(), 2);
    }
    void untitledSaveAs() {
        Workspace w;
        w.newFile();
        QCOMPARE(w.currentFile()->name(), QString("Untitled-1"));
        QVERIFY(w.currentFile()->isUntitled());
        w.currentFile()->doc()->type("hi");
        const QString p = dir.filePath("new.txt");
        QVERIFY(w.saveFileAs(w.currentFile(), p));
        QVERIFY(!w.currentFile()->isUntitled());
        QCOMPARE(w.currentFile()->name(), QString("new.txt"));
        QFile f(p); QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("hi"));
        w.newFile();
        QCOMPARE(w.currentFile()->name(), QString("Untitled-1"));  // numbers are reused
    }
    void modifiedFilesAreUnique() {
        Workspace w;
        w.openFile(a);
        w.currentFile()->doc()->type("y");
        w.splitRight();
        QCOMPARE(w.modifiedFiles().size(), 1);
        w.currentFile()->doc()->undo();
        QCOMPARE(w.modifiedFiles().size(), 0);
    }
    void fuzzyFilterRanksLabels() {
        Workspace w;
        const QVariantList r = w.fuzzyFilter({"File: Save", "View: Split Editor Right", "File: Save All"}, "split");
        QCOMPARE(r.size(), 1);
        QCOMPARE(r.first().toMap().value("index").toInt(), 1);
        QVERIFY(r.first().toMap().value("html").toString().contains("<b>"));
        QCOMPARE(w.fuzzyFilter({"a", "b"}, "").size(), 2);
    }
    void previewNeverDropsModifiedFile() {
        // Reviewer's scenario: modified A in group 0, single-click A while group 1 is active,
        // close A in group 0 (no prompt: 2 refs), then single-click C in group 1.
        Workspace w;
        w.openFile(a);
        w.currentFile()->doc()->type("z");
        w.openFile(b);
        w.splitRight();                       // group 1 shows b
        w.openFile(a, true, 1);               // modified a must not open as a preview
        QVERIFY(!w.group(1)->isPreview(w.group(1)->indexOf(w.currentFile())));
        w.closeTab(0, w.group(0)->indexOf(w.currentFile()));
        w.openFile(c, true, 1);
        flushDeletes();
        QCOMPARE(w.modifiedFiles().size(), 1);
    }
    void previewReplaceKeepsModifiedPreview() {
        Workspace w;
        w.openFile(a, true);
        w.group(0)->setPreview(0, true);   // force: a modified file sitting in a preview tab
        w.currentFile()->doc()->setText("x");
        w.currentFile()->doc()->type("q");
        w.group(0)->setPreview(0, true);
        w.openFile(c, true);
        QCOMPARE(w.group(0)->count(), 2);   // a kept, c added
        QCOMPARE(w.modifiedFiles().size(), 1);
    }
    void splitWithoutFileDoesNothing() {
        Workspace w;
        w.splitRight();
        QCOMPARE(w.groupCount(), 1);
    }
    void groupsModelInsertsWithoutReset() {
        Workspace w;
        w.openFile(a);
        auto *m = qobject_cast<QAbstractItemModel *>(w.groupsModel());
        QVERIFY(m);
        QSignalSpy resets(m, &QAbstractItemModel::modelReset);
        QSignalSpy inserts(m, &QAbstractItemModel::rowsInserted);
        QSignalSpy removes(m, &QAbstractItemModel::rowsRemoved);
        w.splitRight();
        QCOMPARE(m->rowCount(), 2);
        w.closeTab(1, 0);
        QCOMPARE(m->rowCount(), 1);
        QCOMPARE(resets.size(), 0);
        QCOMPARE(inserts.size(), 1);
        QCOMPARE(removes.size(), 1);
    }
    void tabCycling() {
        Workspace w;
        w.openFile(a); w.openFile(b); w.openFile(c);
        QCOMPARE(w.group(0)->currentIndex(), 2);
        w.cycleTab(1);
        QCOMPARE(w.group(0)->currentIndex(), 0);
        w.cycleTab(-1);
        QCOMPARE(w.group(0)->currentIndex(), 2);
    }
};
QTEST_GUILESS_MAIN(TstGroups)
#include "tst_groups.moc"
