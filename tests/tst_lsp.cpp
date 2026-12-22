#include <QtTest>
#include <QAbstractItemModelTester>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QSettings>
#include "completionmodel.h"
#include "diagnostics.h"
#include "document.h"
#include "languageservice.h"
#include "lsptypes.h"
#include "openfile.h"
#include "prefs.h"
#include "problemmodel.h"
#include "workspace.h"

using namespace Lsp;

static void put(const QString &path, const QByteArray &data)
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}
static QByteArray get(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// A workspace on a temporary folder whose *.fake files are served by the fake server.
struct Rig {
    QTemporaryDir dir{QDir::tempPath() + "/edi tori ä-XXXXXX"};
    Workspace ws;
    LanguageService *lang = ws.languageService();
    explicit Rig(const QByteArray &text = {}, const QStringList &args = {})
    {
        lang->setServerForSuffix("fake", {"fakelsp", QStringList{FAKELSP} + args});
        ws.openFolder(dir.path());
        if (!text.isNull()) open("a.fake", text);
    }
    // Titles in the fixes menu at a place.
    QStringList fixes(int l, int c)
    {
        QSignalSpy spy(lang, &LanguageService::fixesChanged);
        lang->fixesAt(f(), l, c);
        if (!spy.wait(3000)) return {};
        QStringList out;
        for (const QVariant &v : lang->fixes()) out << v.toMap().value("title").toString();
        return out;
    }
    QString path(const QString &n) const { return dir.path() + "/" + n; }
    OpenFile *open(const QString &n, const QByteArray &text) { put(path(n), text); ws.openFile(path(n)); return ws.currentFile(); }
    OpenFile *f() const { return ws.currentFile(); }
    Document *doc() const { return f()->doc(); }
    QString state() const { return lang->status(f()).value("state").toString(); }
    void caret(int l, int c) { doc()->setCursor({l, c}); }
    void type(const QString &s) { for (QChar c : s) { doc()->type(c); lang->typed(f(), c); } }
    // What the server thinks the file contains (line 0 must hold "DUMP").
    QString serverText()
    {
        QSignalSpy spy(lang, &LanguageService::hoverReady);
        lang->hover(f(), 0, 0);
        return spy.wait(3000) ? spy.last().at(3).toString() : QString("<no answer>");
    }
};

class TstLsp : public QObject {
    Q_OBJECT
    QTemporaryDir m_conf;
private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("EditoriTest");
        QCoreApplication::setApplicationName("tst_lsp");
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, m_conf.path());
    }


    // ---- pure helpers ----
    void changesRebuildTheText_data() {
        QTest::addColumn<QString>("a");
        QTest::addColumn<QString>("b");
        const QStringList t{"", "x", "x\n", "\n", "one\ntwo\nthree", "one\nTWO\nthree", "one\nthree", "one\ntwo\nthree\nfour",
                            "zero\none\ntwo\nthree", "three", "one\none\none", "one\none", "one\ntwo\nthree\n"};
        for (const QString &x : t) for (const QString &y : t) QTest::addRow("%lld-%lld", (long long)t.indexOf(x), (long long)t.indexOf(y)) << x << y;
    }
    void changesRebuildTheText() {
        QFETCH(QString, a); QFETCH(QString, b);
        const QJsonArray c = contentChanges(a.split('\n'), b.split('\n'), true);
        QCOMPARE(c.isEmpty(), a == b);
        if (a == b) return;
        TextBuffer buf;
        buf.setText(a);
        const TextPos s = parsePosition(c[0]["range"]["start"]), e = parsePosition(c[0]["range"]["end"]);
        QVERIFY(s.line < buf.lineCount() && e.line < buf.lineCount());
        buf.remove(s, e);
        buf.insert(s, c[0]["text"].toString());
        QCOMPARE(buf.lines().join('\n'), b);
    }
    void editsAreValidatedAndMerged() {
        TextBuffer buf;
        buf.setText("abcdef\nghi");
        QVector<Edit> ins{{{0, 1}, {0, 1}, "X"}, {{0, 1}, {0, 1}, "Y"}, {{5, 0}, {9, 9}, "Z"}};
        QVERIFY(normalizeEdits(buf, ins));
        QCOMPARE(ins.size(), 2);
        QCOMPARE(ins[0].text, QString("XY"));
        QVERIFY(ins[1].a == (TextPos{1, 3}));   // past the end is clamped
        QVector<Edit> bad{{{0, 0}, {0, 3}, "a"}, {{0, 2}, {0, 4}, "b"}};
        QVERIFY(!normalizeEdits(buf, bad));
        Document d;
        d.setText("abcdef");
        QVERIFY(!applyEdits(&d, bad));
        QCOMPARE(d.text(), QString("abcdef"));
    }
    void urisRoundTrip() {
        const QString p = "/tmp/a b/ä#%?+.cpp";
        QCOMPARE(pathFromUri(uriFromPath(p)), p);
        QCOMPARE(pathFromUri("https://example.com/x"), QString());
        QCOMPARE(pathFromUri("file:///tmp/a%2Bb.c"), QString("/tmp/a+b.c"));
    }
    void snippetsBecomePlainText() {
        QCOMPARE(plainFromSnippet("f(${1:int a}, $2)$0"), QString("f(int a, )"));
        QCOMPARE(plainFromSnippet("${1|yes,no|} \\$5 ${2} {x}"), QString("yes $5  {x}"));
    }
    void createFileEditsAreRefused() {
        bool ok = true;
        parseWorkspaceEdit(QJsonObject{{"documentChanges", QJsonArray{QJsonObject{{"kind", "create"}, {"uri", "file:///x"}}}}}, &ok);
        QVERIFY(!ok);
    }
    void knowsLanguages() {
        QCOMPARE(languageIdForPath("/x/CMakeLists.txt"), QString("cmake"));
        QCOMPARE(serversFor(languageIdForPath("/x/a.cpp")).first().command.first(), QString("clangd"));
        QVERIFY(serversFor(languageIdForPath("/x/a.unknown")).isEmpty());
    }

    // ---- against the fake server ----
    void serverSeesEveryEdit_data() {
        QTest::addColumn<QStringList>("args");
        QTest::newRow("incremental") << QStringList();
        QTest::newRow("full") << QStringList{"--full"};
    }
    void serverSeesEveryEdit() {
        QFETCH(QStringList, args);
        Rig r("DUMP\r\none\r\ntwo\r\n", args);
        QTRY_COMPARE(r.state(), QString("ready"));
        QCOMPARE(r.serverText(), QString("DUMP\none\ntwo\n").trimmed());
        r.caret(1, 3);
        r.type("é\"(");
        r.doc()->newline();
        r.doc()->moveLines(1);
        r.doc()->setCursors({Cursor{{0, 4}, {0, 4}}, Cursor{{2, 0}, {2, 0}}});
        r.doc()->type("zz");
        r.doc()->undo();
        r.doc()->deleteLines();
        r.doc()->undo();
        QCOMPARE(r.serverText(), r.doc()->buffer().lines().join('\n').trimmed());
        r.doc()->selectAll();
        r.doc()->type("DUMP");
        QCOMPARE(r.serverText(), QString("DUMP"));
    }
    void diagnosticsArriveAndFollowEdits() {
        Rig r("ok\nhere BUG\nTODO\n");
        QTRY_COMPARE(r.f()->diagnostics()->items().size(), 2);
        QTRY_COMPARE(r.lang->errorCount(), 1);
        QCOMPARE(r.lang->warningCount(), 1);
        QCOMPARE(r.f()->diagnostics()->severityOnLine(1), 1);
        QCOMPARE(r.f()->diagnostics()->at({1, 6}).size(), 1);
        r.caret(0, 0);
        r.doc()->newline();
        QCOMPARE(r.f()->diagnostics()->severityOnLine(2), 1);   // moved with the text, before the server answers
        r.lang->problemModel()->setActive(true);
        QCOMPARE(r.lang->problemModel()->at(1).value("line").toInt(), 2);
        QCOMPARE(r.lang->nextProblem(r.f(), 1).value("line").toInt(), 2);
        r.caret(2, 5);
        QCOMPARE(r.lang->nextProblem(r.f(), 1).value("line").toInt(), 3);
        r.caret(3, 0);
        QCOMPARE(r.lang->nextProblem(r.f(), 1).value("line").toInt(), 2);   // wraps
        r.doc()->selectAll();
        r.doc()->type("fine");
        QTRY_COMPARE(r.lang->errorCount(), 0);
        QVERIFY(r.f()->diagnostics()->items().isEmpty());
    }
    void completionFiltersAndInserts() {
        Rig r("\n\n");
        QTRY_COMPARE(r.state(), QString("ready"));
        auto *m = r.lang->completion();
        r.caret(1, 0);
        r.type("al");
        QTRY_VERIFY(m->isActive());
        QCOMPARE(m->item(0)->label, QString("alpha"));
        QCOMPARE(m->item(1)->label, QString("alphabet"));
        r.type("phab");
        QCOMPARE(m->count(), 1);
        r.doc()->backspace();
        QCOMPARE(m->count(), 2);
        r.lang->acceptCompletion(1);
        QCOMPARE(r.doc()->line(1), QString("alphabet"));
        QVERIFY(r.doc()->primary().pos == (TextPos{1, 8}));
        QVERIFY(!m->isActive());
        r.doc()->undo();
        QCOMPARE(r.doc()->line(1), QString("alpha"));
    }
    void completionClosesWhenTheCaretLeaves() {
        Rig r("\n\n");
        QTRY_COMPARE(r.state(), QString("ready"));
        r.caret(1, 0);
        r.type("al");
        QTRY_VERIFY(r.lang->completion()->isActive());
        r.type(" ");
        QVERIFY(!r.lang->completion()->isActive());
        r.type("al");
        QTRY_VERIFY(r.lang->completion()->isActive());
        r.caret(0, 0);
        QVERIFY(!r.lang->completion()->isActive());
    }
    void completionAddsImportsAbove() {
        Rig r("\nx = \n");
        QTRY_COMPARE(r.state(), QString("ready"));
        r.caret(1, 4);
        r.type("Be");
        QTRY_VERIFY(r.lang->completion()->isActive());
        r.lang->acceptCompletion(0);
        QCOMPARE(r.doc()->text(), QString("import Beta\n\nx = Beta\n"));
        QVERIFY(r.doc()->primary().pos == (TextPos{2, 8}));
        r.type("La");
        r.doc()->backspace(); r.doc()->backspace();
        r.doc()->type(" ");
        r.type("La");
        QTRY_VERIFY(r.lang->completion()->isActive());
        r.lang->acceptCompletion(0);
        r.type("!");   // typing on before the import arrives
        QTRY_COMPARE(r.doc()->line(0), QString("import Lazy"));
        QCOMPARE(r.doc()->line(3), QString("x = Beta Lazy!"));
        QVERIFY(r.doc()->primary().pos == (TextPos{3, 14}));
    }
    void completionCanFixTheDot() {
        Rig r("\np\n");
        QTRY_COMPARE(r.state(), QString("ready"));
        r.caret(1, 1);
        r.type(".");
        QTRY_VERIFY(r.lang->completion()->isActive());
        r.type("arr");
        QTRY_COMPARE(r.lang->completion()->count(), 1);
        r.lang->acceptCompletion(0);
        QCOMPARE(r.doc()->line(1), QString("p->arrow"));
        QVERIFY(r.doc()->primary().pos == (TextPos{1, 8}));
    }
    void snippetItemsInsertPlainText() {
        Rig r("\n");
        QTRY_COMPARE(r.state(), QString("ready"));
        r.type("sni");
        QTRY_VERIFY(r.lang->completion()->isActive());
        r.lang->acceptCompletion(0);
        QCOMPARE(r.doc()->line(0), QString("snip(arg, )"));
    }
    void signatureFollowsTheParameter() {
        Rig r("\n");
        QTRY_COMPARE(r.state(), QString("ready"));
        r.type("f(");
        QTRY_VERIFY(r.lang->signatureHtml().contains("<b>int a</b>"));
        r.type("1,");
        QTRY_VERIFY(r.lang->signatureHtml().contains("<b>int b</b>"));
        r.doc()->moveCursors(Document::LineEnd, false);
        QTRY_VERIFY(r.lang->signatureHtml().isEmpty());
    }
    void definitionAndReferences() {
        Rig r("foo = 1\nbar foo\nmany foo\n");
        QTRY_COMPARE(r.state(), QString("ready"));
        QSignalSpy jump(r.lang, &LanguageService::jumpRequested), list(r.lang, &LanguageService::locationsReady), note(r.lang, &LanguageService::notice);
        r.caret(1, 5);
        r.lang->goToDefinition(r.f());
        QTRY_COMPARE(jump.size(), 1);
        QCOMPARE(jump[0][0].toString(), r.path("a.fake"));
        QCOMPARE(jump[0][1].toInt(), 0);
        r.caret(2, 6);
        r.lang->goToDefinition(r.f());
        QTRY_COMPARE(list.size(), 1);
        QCOMPARE(jump.size(), 1);
        r.lang->findReferences(r.f());
        QTRY_COMPARE(list.size(), 2);
        QCOMPARE(list[1][1].toList().size(), 3);
        QCOMPARE(list[1][1].toList()[1].toMap().value("text").toString(), QString("bar foo"));
        r.caret(0, 4);   // on "="
        r.lang->goToDefinition(r.f());
        QTRY_COMPARE(note.size(), 1);
    }
    void renameEditsOpenAndClosedFiles() {
        Rig r;
        put(r.path("other.fake"), "\xEF\xBB\xBF" "use foo\r\nfoo\r\n");
        r.open("a.fake", "foo = 1\nfoo foo\n");
        QTRY_COMPARE(r.state(), QString("ready"));
        r.caret(0, 1);
        QCOMPARE(r.lang->wordAtCaret(r.f()), QString("foo"));
        r.lang->rename(r.f(), "quux");
        QTRY_COMPARE(r.doc()->text(), QString("quux = 1\nquux quux\n"));
        QCOMPARE(get(r.path("other.fake")), QByteArray("\xEF\xBB\xBF" "use quux\r\nquux\r\n"));   // BOM and CRLF survive
        QCOMPARE(get(r.path("a.fake")), QByteArray("foo = 1\nfoo foo\n"));   // open file: unsaved, can be undone
        r.doc()->undo();
        QCOMPARE(r.doc()->text(), QString("foo = 1\nfoo foo\n"));
    }
    void renameNeverLeavesTheFolder() {
        Rig r;
        QDir(r.dir.path()).mkdir("sub");
        put(r.path("outside.fake"), "escape\n");
        put(r.path("sub/a.fake"), "escape\n");
        r.ws.openFolder(r.path("sub"));
        r.ws.openFile(r.path("sub/a.fake"));
        QTRY_COMPARE(r.state(), QString("ready"));
        QSignalSpy note(r.lang, &LanguageService::notice);
        r.lang->rename(r.f(), "gone");
        QTRY_COMPARE(note.size(), 1);
        QCOMPARE(get(r.path("outside.fake")), QByteArray("escape\n"));
        QCOMPARE(r.doc()->text(), QString("escape\n"));   // nothing half done
    }
    void lateAnswersDontTouchChangedText() {
        Rig r("foo  \nfoo\n");
        QTRY_COMPARE(r.state(), QString("ready"));
        QSignalSpy note(r.lang, &LanguageService::notice);
        r.lang->format(r.f());
        r.caret(0, 0);
        r.doc()->type("x");
        QTRY_COMPARE(note.size(), 1);
        QCOMPARE(r.doc()->text(), QString("xfoo  \nfoo\n"));
        r.lang->rename(r.f(), "bar");
        r.doc()->type("y");
        QTRY_COMPARE(note.size(), 2);
        QCOMPARE(r.doc()->line(0), QString("xyfoo  "));
    }
    void formats() {
        Rig r("a  \nb\nc \n");
        QTRY_COMPARE(r.state(), QString("ready"));
        r.caret(1, 1);
        r.lang->format(r.f());
        QTRY_COMPARE(r.doc()->text(), QString("a\nb\nc\n"));
        QVERIFY(r.doc()->primary().pos == (TextPos{1, 1}));
    }
    void crashIsRestartedThenGivenUpOn() {
        Rig r("fine\n");
        QTRY_COMPARE(r.state(), QString("ready"));
        QSignalSpy note(r.lang, &LanguageService::notice);
        r.doc()->type("CRASH ");
        QTRY_COMPARE(r.state(), QString("starting"));
        r.doc()->undo();
        QTRY_COMPARE_WITH_TIMEOUT(r.state(), QString("ready"), 5000);   // back on its own
        r.doc()->type("CRASH ");
        QTRY_COMPARE_WITH_TIMEOUT(r.state(), QString("failed"), 15000);
        QCOMPARE(note.size(), 1);
        QVERIFY(note[0][0].toString().contains("fake crash"));
        r.doc()->undo();
        r.lang->restart(r.f());
        QTRY_COMPARE(r.state(), QString("ready"));
    }
    void failedStartSaysWhy() {
        Rig r("x\n", {"--fail"});
        QTRY_COMPARE(r.state(), QString("failed"));
        QCOMPARE(r.lang->status(r.f()).value("detail").toString(), QString("no config found"));
    }
    void missingServerIsReported() {
        Rig r;
        r.lang->setServerForSuffix("nope", {"nope-server", {"editori-no-such-program"}});
        r.open("x.nope", "a\n");
        QCOMPARE(r.state(), QString("missing"));
        QSignalSpy note(r.lang, &LanguageService::notice);
        r.lang->goToDefinition(r.f());
        QCOMPARE(note.size(), 1);
        QVERIFY(note[0][0].toString().contains("nope-server"));
    }
    void closingAndSwitchingMidRequestIsSafe() {
        Rig r("foo BUG\nfoo\n");
        QTRY_COMPARE(r.state(), QString("ready"));
        r.lang->goToDefinition(r.f());
        r.lang->hover(r.f(), 0, 1);
        r.type("al");
        r.ws.closeTab(0, 0);
        QTest::qWait(150);
        QVERIFY(!r.lang->completion()->isActive());
        QTemporaryDir other;
        put(other.path() + "/b.fake", "TODO\n");
        r.ws.openFile(r.path("a.fake"));
        QTRY_COMPARE(r.lang->errorCount(), 1);
        r.lang->findReferences(r.f());
        r.ws.openFolder(other.path());
        r.ws.openFile(other.path() + "/b.fake");
        QTRY_COMPARE(r.lang->warningCount(), 1);
    }
    void symlinkedFolderKeepsOnePath() {
        Rig r;
        QTemporaryDir links;
        const QString link = links.path() + "/proj";
        put(r.path("a.fake"), "foo\nfoo\n");
        QVERIFY(QFile::link(r.dir.path(), link));
        r.ws.openFolder(link);
        r.ws.openFile(link + "/a.fake");
        QTRY_COMPARE(r.state(), QString("ready"));
        r.caret(1, 0);
        QSignalSpy jump(r.lang, &LanguageService::jumpRequested);
        r.lang->goToDefinition(r.f());
        QTRY_COMPARE(jump.size(), 1);
        QCOMPARE(jump[0][0].toString(), link + "/a.fake");
    }

    // ---- review fixes ----
    void renameSeesOutsideChangesToClosedFiles() {
        Rig r;
        put(r.path("other.fake"), "use foo\n");
        r.open("a.fake", "foo\n");
        QTRY_COMPARE(r.state(), QString("ready"));
        r.lang->rename(r.f(), "bar");   // the server has now read other.fake
        QTRY_COMPARE(get(r.path("other.fake")), QByteArray("use bar\n"));
        QTRY_COMPARE(r.doc()->text(), QString("bar\n"));
        r.lang->rename(r.f(), "longer");   // it has to know about our own write
        QTRY_COMPARE(get(r.path("other.fake")), QByteArray("use longer\n"));
        QTRY_COMPARE(r.doc()->text(), QString("longer\n"));
        put(r.path("other.fake"), "a new line on top\nuse longer\n");   // e.g. a git pull
        r.lang->rename(r.f(), "x");
        QTRY_COMPARE(get(r.path("other.fake")), QByteArray("a new line on top\nuse x\n"));
    }
    void staleRenameOfAClosedFileIsRefused() {
        TextBuffer b;
        b.setText("# hello world\nuse foo");
        QVERIFY(replacesOnly(b, {{{1, 4}, {1, 7}, "x"}}, "foo"));
        QVERIFY(replacesOnly(b, {{{1, 4}, {1, 4}, "foo: "}}, "foo"));       // Rust shorthand: insert beside the name
        QVERIFY(!replacesOnly(b, {{{0, 4}, {0, 7}, "x"}}, "foo"));
        QVERIFY(!replacesOnly(b, {{{5, 4}, {5, 7}, "x"}}, "foo"));          // out of range is never clamped
        QVERIFY(!replacesOnly(b, {{{0, 2}, {0, 2}, "x"}}, "foo"));
    }
    void completionBelongsToTheFileInFront() {
        Rig r("\n");
        r.open("b.fake", "\n");
        r.ws.openFile(r.path("a.fake"));
        QTRY_COMPARE(r.state(), QString("ready"));
        r.type("al");
        QTRY_VERIFY(r.lang->completion()->isActive());
        r.ws.openFile(r.path("b.fake"));
        QVERIFY(!r.lang->completion()->isActive());
        r.ws.openFile(r.path("a.fake"));
        r.type("p");
        r.ws.openFile(r.path("b.fake"));   // the answer comes after the switch
        QTest::qWait(150);
        QVERIFY(!r.lang->completion()->isActive());
    }
    void importAtTheWordKeepsTheCaretOnTheWord() {
        Rig r("");
        QTRY_COMPARE(r.state(), QString("ready"));
        r.type("Be");
        QTRY_VERIFY(r.lang->completion()->isActive());
        r.lang->acceptCompletion(0);
        QCOMPARE(r.doc()->text(), QString("import Beta\nBeta"));
        QVERIFY(r.doc()->primary().pos == (TextPos{1, 4}));
    }
    void wholeFileFormatKeepsTheCaret() {
        Rig r("WHOLE\nsplit  \nb\nccc dd  \ne\n");
        QTRY_COMPARE(r.state(), QString("ready"));
        r.caret(3, 5);
        r.lang->format(r.f());
        QTRY_COMPARE(r.doc()->text(), QString("WHOLE\nsplit\ninserted\nb\nccc dd\ne\n"));
        QVERIFY(r.doc()->primary().pos == (TextPos{4, 5}));
    }
    void refinedEditsGiveTheSameText_data() { changesRebuildTheText_data(); }
    void refinedEditsGiveTheSameText() {
        QFETCH(QString, a); QFETCH(QString, b);
        Document d;
        d.setText(a);
        QVector<Edit> e{{{0, 0}, {999, 0}, b}};
        QVERIFY(normalizeEdits(d.buffer(), e));
        QVERIFY(applyEdits(&d, refined(d.buffer(), e)));
        QCOMPARE(d.buffer().lines().join('\n'), b);
    }
    void formatUsesTheFilesIndentation() {
        Rig r("OPTIONS\n  a\n    b\n  c\n");
        QTRY_COMPARE(r.state(), QString("ready"));
        r.lang->format(r.f());
        QTRY_COMPARE(r.doc()->line(0), QString("2/1 OPTIONS"));
    }
    void manyEditsWithManyProblemsStayQuick() {
        Document d;
        QStringList l;
        for (int i = 0; i < 4000; ++i) l << "aa bb";
        d.setText(l.join('\n'));
        Diagnostics g;
        g.setDocument(&d);
        QVector<Diagnostic> items;
        for (int i = 0; i < 4000; ++i) items << Diagnostic{{i, 3}, {i, 5}, 1, "x", {}, {}};
        g.set(items);
        QVector<Edit> e;
        for (int i = 0; i < 4000; ++i) e << Edit{{i, 0}, {i, 2}, "c"};
        QElapsedTimer t; t.start();
        QVERIFY(applyEdits(&d, e));
        QVERIFY2(t.elapsed() < 1500, qPrintable(QString::number(t.elapsed())));
        QVERIFY(g.items().at(3999).a == (TextPos{3999, 2}));
        QCOMPARE(g.severityOnLine(3999), 1);
    }
    void switchingFoldersDoesntPileUp() {
        Rig r("x\n");
        QTemporaryDir other;
        for (int i = 0; i < 3; ++i) { r.ws.openFolder(other.path()); r.ws.openFolder(r.dir.path()); }
        QTRY_COMPARE(r.state(), QString("ready"));
        QSignalSpy note(r.lang, &LanguageService::notice);
        r.doc()->type("y");
        r.ws.saveFile(r.f());
        QTRY_VERIFY(note.size() > 0);
        QTest::qWait(150);
        QCOMPARE(note.size(), 1);   // the fake server announces every didSave
    }
    void exactMatchComesFirst() {
        Rig r("\n");
        QTRY_COMPARE(r.state(), QString("ready"));
        r.type("alphabet");
        CompletionModel m;
        m.show(r.f(), QJsonArray{QJsonObject{{"label", "alphabetical"}, {"sortText", "0"}}, QJsonObject{{"label", "alphabet"}, {"sortText", "9"}}}, {0, 8}, {0, 8});
        QCOMPARE(m.item(0)->label, QString("alphabet"));
    }

    // ---- format on save ----
    void formatOnSaveSavesFormattedText() {
        Rig r("a  \nb\n");
        r.ws.prefs()->setFormatOnSave(true);
        QTRY_COMPARE(r.state(), QString("ready"));
        r.caret(1, 1);
        r.doc()->type("c  ");
        r.ws.saveFormatted(r.f());
        QTRY_COMPARE(get(r.path("a.fake")), QByteArray("a\nbc\n"));
        QVERIFY(!r.f()->isModified());
        r.ws.prefs()->setFormatOnSave(false);
    }
    void formatOnSaveNeverHoldsUpASave() {
        Rig r("HANG  \n");   // the server never answers
        r.ws.prefs()->setFormatOnSave(true);
        QTRY_COMPARE(r.state(), QString("ready"));
        r.caret(0, 0);
        r.doc()->type("x");
        r.ws.saveFormatted(r.f());
        QTRY_COMPARE_WITH_TIMEOUT(get(r.path("a.fake")), QByteArray("xHANG  \n"), 4000);
        Rig dead("y\n", {"--fail"});
        dead.ws.prefs()->setFormatOnSave(true);
        QTRY_COMPARE(dead.state(), QString("failed"));
        dead.doc()->type("z");
        dead.ws.saveFormatted(dead.f());
        QCOMPARE(get(dead.path("a.fake")), QByteArray("zy\n"));   // at once
        dead.ws.prefs()->setFormatOnSave(false);
    }
    // ---- quick fixes ----
    void fixesAreOfferedAndApplied() {
        Rig r("ok\nhere BUG\nTODO x\n");
        QTRY_COMPARE(r.f()->diagnostics()->items().size(), 2);
        // Best first; what's disabled or only an editor extension could do isn't offered.
        QCOMPARE(r.fixes(1, 6), (QStringList{"Make it fine", "Remove it", "Old style", "Shout"}));
        QCOMPARE(r.lang->fixes().last().toMap().value("kind").toString(), QString("refactor"));
        QCOMPARE(r.lang->fixLine(), 1);
        r.lang->applyFix(0);
        QCOMPARE(r.doc()->text(), QString("ok\nhere fine\nTODO x\n"));
        QVERIFY(r.lang->fixes().isEmpty());
        r.doc()->undo();
        QCOMPARE(r.doc()->text(), QString("ok\nhere BUG\nTODO x\n"));
        QCOMPARE(r.fixes(0, 0), (QStringList{"Old style", "Shout"}));   // nothing wrong here
    }
    void fixesFindTheProblemOnTheLineEvenAfterItMoved() {
        Rig r("here BUG\n");
        QTRY_COMPARE(r.f()->diagnostics()->items().size(), 1);
        r.caret(0, 0);
        r.doc()->type("so ");
        QCOMPARE(r.fixes(0, 0).first(), QString("Make it fine"));   // the caret isn't on it, but it's the one meant
        r.lang->applyFix(0);
        QCOMPARE(r.doc()->text(), QString("so here fine\n"));
    }
    void fixesCanBeWorkedOutLate() {
        Rig r("TODO x\n");
        QTRY_COMPARE(r.f()->diagnostics()->items().size(), 1);
        QCOMPARE(r.fixes(0, 1).first(), QString("Finish it"));
        r.lang->applyFix(0);
        QTRY_COMPARE(r.doc()->text(), QString("DONE x\n"));
    }
    void lateFixDoesntTouchChangedText() {
        Rig r("TODO x\n");
        QTRY_COMPARE(r.f()->diagnostics()->items().size(), 1);
        QCOMPARE(r.fixes(0, 1).first(), QString("Finish it"));
        QSignalSpy note(r.lang, &LanguageService::notice);
        r.lang->applyFix(0);
        r.caret(0, 0);
        r.doc()->type("my ");   // while the server works it out
        QTRY_COMPARE(note.size(), 1);
        QCOMPARE(r.doc()->text(), QString("my TODO x\n"));
    }
    void movingOrTypingClosesTheMenu() {
        Rig r("here BUG\nmore\n");
        QTRY_COMPARE(r.f()->diagnostics()->items().size(), 1);
        QVERIFY(!r.fixes(0, 6).isEmpty());
        r.caret(1, 0);
        QVERIFY(r.lang->fixes().isEmpty());
        QVERIFY(!r.fixes(0, 6).isEmpty());
        r.doc()->type("x");
        QVERIFY(r.lang->fixes().isEmpty());
        QSignalSpy spy(r.lang, &LanguageService::fixesChanged);
        r.lang->requestFixes(r.f());
        r.caret(1, 1);   // the answer comes too late
        QTest::qWait(150);
        QCOMPARE(spy.size(), 0);
        QVERIFY(!r.fixes(0, 6).isEmpty());
        r.open("b.fake", "b\n");
        QVERIFY(r.lang->fixes().isEmpty());
    }
    void commandsMayEditButOnlyWhenAsked() {
        Rig r("shout this\nROGUE\n");
        QTRY_COMPARE(r.state(), QString("ready"));
        QSignalSpy note(r.lang, &LanguageService::notice);
        auto said = [&](const QString &s) { for (const auto &n : note) if (n.at(0).toString().contains(s)) return true; return false; };
        QVERIFY(r.ws.saveFile(r.f()));
        QTRY_VERIFY(said("edit refused"));
        QCOMPARE(r.doc()->text(), QString("shout this\nROGUE\n"));
        QCOMPARE(r.fixes(0, 0), (QStringList{"Old style", "Shout"}));
        r.lang->applyFix(1);
        QTRY_COMPARE(r.doc()->text(), QString("SHOUT THIS\nROGUE\n"));
        QTRY_VERIFY(said("edit applied"));
        QCOMPARE(r.fixes(0, 0).first(), QString("Old style"));
        r.lang->applyFix(0);
        QTRY_VERIFY(said("it broke"));
    }
    void fixesReachClosedFilesOnlyIfTheServerKnowsThem() {
        Rig r;
        put(r.path("other.fake"), "one\n");
        r.ws.openFolder(r.dir.path());
        r.open("a.fake", "BOTH BUG\n");
        QTRY_COMPARE(r.f()->diagnostics()->items().size(), 1);
        QTest::qWait(100);   // the first look at the folder
        QCOMPARE(r.fixes(0, 6).first(), QString("Make it fine"));
        put(r.path("other.fake"), "changed elsewhere\n");
        QSignalSpy note(r.lang, &LanguageService::notice);
        r.lang->applyFix(0);
        QCOMPARE(note.size(), 1);
        QCOMPARE(r.doc()->text(), QString("BOTH BUG\n"));   // nothing half done
        QCOMPARE(get(r.path("other.fake")), QByteArray("changed elsewhere\n"));
        bool looked = false;
        r.lang->checkFiles([&] { looked = true; });
        QTRY_VERIFY(looked);
        QCOMPARE(r.fixes(0, 6).first(), QString("Make it fine"));
        r.lang->applyFix(0);
        QCOMPARE(r.doc()->text(), QString("BOTH fine\n"));
        QCOMPARE(get(r.path("other.fake")), QByteArray("seen changed elsewhere\n"));
    }
    void fixForAClosedTabNeverTouchesTheFile() {
        Rig r;
        put(r.path("a.fake"), "first\nTODO x\nkeep this line\n");
        r.ws.openFolder(r.dir.path());
        r.ws.openFile(r.path("a.fake"));
        QTRY_COMPARE(r.f()->diagnostics()->items().size(), 1);
        bool looked = false;
        r.lang->checkFiles([&] { looked = true; });
        QTRY_VERIFY(looked);
        r.caret(0, 0); r.doc()->type("n");
        r.doc()->newline();
        QTest::qWait(400);
        QCOMPARE(r.fixes(2, 1).first(), QString("Finish it"));
        r.lang->applyFix(0);
        r.ws.closeTab(0, 0);
        QTest::qWait(500);
        QCOMPARE(get(r.path("a.fake")), QByteArray("first\nTODO x\nkeep this line\n"));
    }
    void fixReachingIntoAnotherClosedTabIsRefused() {
        Rig r;
        put(r.path("other.fake"), "one\n");
        r.ws.openFolder(r.dir.path());
        bool looked = false;
        r.lang->checkFiles([&] { looked = true; });
        QTRY_VERIFY(looked);
        r.open("a.fake", "BOTH BUG\n");
        QTRY_COMPARE(r.f()->diagnostics()->items().size(), 1);
        r.ws.openFile(r.path("other.fake"));
        r.doc()->type("unsaved ");
        r.ws.openFile(r.path("a.fake"));
        QCOMPARE(r.fixes(0, 6).first(), QString("Make it fine"));
        r.ws.closeTab(0, 1);   // without saving: the fix was worked out for text that's gone
        QCOMPARE(r.ws.currentFile()->name(), QString("a.fake"));
        r.lang->applyFix(0);
        QCOMPARE(get(r.path("other.fake")), QByteArray("one\n"));
        QCOMPARE(r.doc()->text(), QString("BOTH BUG\n"));
    }
    void fixForAReopenedFileIsRefused() {
        Rig r;
        put(r.path("a.fake"), "first\nTODO x\nkeep this line\n");
        r.ws.openFolder(r.dir.path());
        r.ws.openFile(r.path("a.fake"));
        QTRY_COMPARE(r.f()->diagnostics()->items().size(), 1);
        QCOMPARE(r.fixes(1, 1).first(), QString("Finish it"));
        r.lang->applyFix(0);
        r.ws.closeTab(0, 0);
        put(r.path("a.fake"), "zero\nfirst\nTODO x\nkeep this line\n");
        r.ws.openFile(r.path("a.fake"));
        QTest::qWait(500);
        QCOMPARE(r.doc()->text(), QString("zero\nfirst\nTODO x\nkeep this line\n"));
    }
    void fixReachesAFileSavedHere() {
        Rig r;
        put(r.path("other.fake"), "one\n");
        r.ws.openFolder(r.dir.path());
        bool looked = false;
        r.lang->checkFiles([&] { looked = true; });
        QTRY_VERIFY(looked);
        r.ws.openFile(r.path("other.fake"));
        QTRY_COMPARE(r.state(), QString("ready"));
        r.caret(0, 0); r.doc()->type("mine ");
        QVERIFY(r.ws.saveFile(r.f()));
        r.ws.closeTab(0, 0);
        QTest::qWait(1500);
        r.open("a.fake", "BOTH BUG\n");
        QTRY_COMPARE(r.f()->diagnostics()->items().size(), 1);
        QCOMPARE(r.fixes(0, 6).first(), QString("Make it fine"));
        r.lang->applyFix(0);
        QCOMPARE(get(r.path("other.fake")), QByteArray("seen mine one\n"));
    }
    void fixesInARowReachTheSameClosedFile() {
        Rig r;
        put(r.path("other.fake"), "one\n");
        r.ws.openFolder(r.dir.path());
        bool looked = false;
        r.lang->checkFiles([&] { looked = true; });
        QTRY_VERIFY(looked);
        r.open("a.fake", "BOTH BUG\nBOTH BUG\n");
        QTRY_COMPARE(r.f()->diagnostics()->items().size(), 2);
        r.fixes(0, 6);
        r.lang->applyFix(0);
        r.fixes(1, 6);
        r.lang->applyFix(0);
        QCOMPARE(get(r.path("other.fake")), QByteArray("seen seen one\n"));
    }
    void bulbShowsWhereAProblemCanBeFixed() {
        Rig r("ok\nhere BUG\nHOPELESS BUG\n");
        QTRY_COMPARE(r.f()->diagnostics()->items().size(), 2);
        r.caret(1, 0);
        QTRY_COMPARE(r.lang->bulbLine(), 1);
        QCOMPARE(r.lang->bulbFile(), r.f());
        r.caret(2, 0);
        QCOMPARE(r.lang->bulbLine(), -1);
        QTest::qWait(500);
        QCOMPARE(r.lang->bulbLine(), -1);   // only refactorings there
        r.caret(1, 0);
        QTRY_COMPARE(r.lang->bulbLine(), 1);
        r.lang->fixesAt(r.f(), 1, 6);
        QTRY_VERIFY(!r.lang->fixes().isEmpty());
        r.lang->applyFix(0);
        QTRY_COMPARE(r.lang->bulbLine(), -1);
    }
    void wholeFileActions() {
        Rig r("import x\n");
        QTRY_COMPARE(r.state(), QString("ready"));
        r.lang->sourceAction(r.f(), "source.organizeImports");
        QTRY_COMPARE(r.doc()->text(), QString("sorted\nimport x\n"));
        r.open("b.fake", "x\n");
        QSignalSpy note(r.lang, &LanguageService::notice);
        r.lang->sourceAction(r.f(), "source.organizeImports");
        QTRY_COMPARE(note.size(), 1);
    }
    void reopenedFileKnowsItsProblemsAtOnce() {
        Rig r("here BUG\n");
        QTRY_COMPARE(r.f()->diagnostics()->items().size(), 1);
        r.ws.closeTab(0, 0);
        r.ws.openFile(r.path("a.fake"));
        QCOMPARE(r.f()->diagnostics()->items().size(), 1);
    }

    // ---- the problems list ----
    static Diagnostic diag(int line, int severity, const QString &m) { Diagnostic d; d.a = d.b = {line, 0}; d.severity = severity; d.message = m; d.source = "cc"; return d; }
    static QStringList shown(const ProblemModel &m)
    {
        QStringList out;
        for (int i = 0; i < m.rowCount(); ++i) { const auto r = m.at(i); out << (r["file"].toBool() ? r["path"].toString() : r["message"].toString()); }
        return out;
    }
    void problemListGroupsAndFilters() {
        ProblemModel m;
        m.setRoot("/p");
        m.setProblems({{"/p/a", diag(3, 2, "warn")}, {"/p/b", diag(1, 3, "note")}, {"/p/b", diag(9, 1, "bad")}, {"/p/a", diag(1, 4, "hint")}});
        QCOMPARE(shown(m), (QStringList{"/p/b", "bad", "note", "/p/a", "warn"}));   // errors first, hints left out
        QCOMPARE(m.shown(), 3);
        m.setShowInfo(false);
        QCOMPARE(shown(m), (QStringList{"/p/b", "bad", "/p/a", "warn"}));
        m.setFilter("WAR cc");
        QCOMPARE(shown(m), (QStringList{"/p/a", "warn"}));
        m.setFilter("");
        m.toggle(1);   // from a problem: folds its file
        QCOMPARE(shown(m), (QStringList{"/p/b", "/p/a", "warn"}));
        QCOMPARE(m.shown(), 2);
        m.setOnlyPath("/p/a");
        QCOMPARE(shown(m), (QStringList{"/p/a", "warn"}));
        m.setOnlyPath("");
        m.setAllExpanded(true);
        QCOMPARE(m.rowCount(), 4);
    }
    void problemListChangesInPlace() {
        ProblemModel m;
        QAbstractItemModelTester check(&m, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QSignalSpy resets(&m, &QAbstractItemModel::modelReset);
        QRandomGenerator rnd(7);
        for (int round = 0; round < 300; ++round) {
            QVector<ProblemModel::Problem> all;
            for (int i = rnd.bounded(12); i > 0; --i)
                all.append({QString(QChar('a' + rnd.bounded(4))), diag(rnd.bounded(5), 1 + rnd.bounded(4), QString::number(rnd.bounded(3)))});
            m.setProblems(all);
            if (rnd.bounded(4) == 0) m.toggle(rnd.bounded(6));
            ProblemModel fresh;   // the same thing built from nothing
            fresh.setProblems(all);
            if (rnd.bounded(3) == 0) { m.setAllExpanded(true); QCOMPARE(shown(m), shown(fresh)); }
        }
        QCOMPARE(resets.size(), 0);
    }
    void serversCanBeTurnedOff() {
        Rig r("BUG\n");
        QTRY_COMPARE(r.lang->errorCount(), 1);
        r.ws.prefs()->setLanguageServers(false);
        QCOMPARE(r.state(), QString("none"));
        QTRY_COMPARE(r.lang->errorCount(), 0);
        r.ws.prefs()->setLanguageServers(true);
        QTRY_COMPARE(r.lang->errorCount(), 1);
    }
};
QTEST_GUILESS_MAIN(TstLsp)
#include "tst_lsp.moc"
