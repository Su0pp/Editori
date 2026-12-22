#include <QtTest>
#include "snippet.h"
#include "snippets.h"
#include "keymap.h"
#include "document.h"
#include "codeview.h"
#include "openfile.h"
#include "workspace.h"
#include "languageservice.h"
#include "completionmodel.h"
#include "prefs.h"
#include "editorgroup.h"
#include "snippetlists.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTemporaryDir>

static void put(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(text);
}
static QByteArray read(const QString &path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }

// Text with its stops marked: "for <1:i> <0:>"
static QString marked(const Snippet &s)
{
    QMap<int, QString> open, close;   // by place
    for (int i = 0; i < s.stops.size(); ++i) {
        open[s.stops.at(i).start] += QStringLiteral("<%1:").arg(s.stops.at(i).number);
        if (s.stops.at(i).start == s.stops.at(i).end) open[s.stops.at(i).start] += QLatin1Char('>');
        else close[s.stops.at(i).end].prepend(QLatin1Char('>'));
    }
    QString out;
    for (int i = 0; i <= s.text.size(); ++i) { out += close.value(i) + open.value(i); if (i < s.text.size()) out += s.text.at(i); }
    return out;
}

class TstSnippets : public QObject {
    Q_OBJECT
    QTemporaryDir m_state;
private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("EditoriTest");
        QCoreApplication::setApplicationName("tst_snippets");
        qputenv("XDG_STATE_HOME", m_state.path().toUtf8());
    }
    void init() {
        QSettings().clear();
        QDir(Snippets::userDir()).removeRecursively();
        QFile::remove(KeyMap::filePath());
    }

    void parses_data() {
        QTest::addColumn<QString>("body");
        QTest::addColumn<QString>("result");
        QTest::newRow("plain") << "a $ b $5x \\$1 \\} { }" << "a $ b <5:>x $1 } { }";
        QTest::newRow("stops") << "for ${1:i} in $2: $0" << "for <1:i> in <2:>: <0:>";
        QTest::newRow("mirrors") << "$1 ${1:x} $1" << "<1:x> <1:x> <1:x>";
        QTest::newRow("nested") << "f(${1:a, ${2:b}})" << "f(<1:a, <2:b>>)";
        QTest::newRow("choice") << "${1|int,a\\,b|} x" << "<1:int> x";
        QTest::newRow("variables") << "$NAME ${NAME} ${NONE:else $1} ${NAME:unused} $NONE." << "V V else <1:> V .";
        QTest::newRow("transform") << "${NAME/(.*)/${1:/upcase}/g}! ${1/x/y/}" << "V! <1:>";
        QTest::newRow("escape in default") << "${1:{\\}}" << "<1:{}>";
        QTest::newRow("unfinished") << "a ${1:b" << "a <1:b>";
        QTest::newRow("unfinished 2") << "a ${" << "a ${";
        QTest::newRow("unfinished 3") << "a $" << "a $";
        QTest::newRow("unfinished 4") << "${1|a" << "<1:a>";
        QTest::newRow("backslash") << "a\\nb\\\\" << "a\\nb\\";
    }
    void parses() {
        QFETCH(QString, body);
        QFETCH(QString, result);
        QCOMPARE(marked(Snippet::parse(body, {{"NAME", "V"}})), result);
    }
    void builtInOnesAreSound() {
        int n = 0;
        for (const QFileInfo &fi : QDir(SNIPPETS).entryInfoList({"*.json"})) {
            QJsonParseError e;
            const QJsonObject o = QJsonDocument::fromJson(read(fi.filePath()), &e).object();
            QVERIFY2(e.error == QJsonParseError::NoError && !o.isEmpty(), qPrintable(fi.fileName()));
            for (auto it = o.begin(); it != o.end(); ++it) {
                QStringList body;
                for (const QJsonValue v : it.value().toObject().value("body").toArray()) body << v.toString();
                const Snippet s = Snippet::parse(body.join('\n'));
                QVERIFY2(!s.text.isEmpty() && !s.stops.isEmpty(), qPrintable(fi.fileName() + it.key()));
                QVERIFY2(!s.text.contains("${1") && !s.text.contains("$0"), qPrintable(fi.fileName() + " " + it.key() + ": " + s.text));
                QVERIFY(!it.value().toObject().value("prefix").toString().isEmpty());
                ++n;
            }
        }
        QVERIFY(n > 50);
    }

    void tabGoesThroughThePlaces() {
        Document d;
        d.setText("  \nend");
        CodeView v;
        v.setDocumentObject(&d);
        d.setCursor({0, 2});
        d.setIndent(true, 2);
        d.snippetRun()->insert({0, 2}, {0, 2}, Snippet::parse("for ${1:i} in ${2:list}:\n\t${1:i}$0"));
        QCOMPARE(d.text(), QString("  for i in list:\n    i\nend"));
        QCOMPARE(d.cursors().size(), 2);        // both i's are selected
        d.type("n");
        d.type("o");
        QCOMPARE(d.text(), QString("  for no in list:\n    no\nend"));
        QVERIFY(d.snippetRun()->step(1));
        QCOMPARE(d.selectedText(), QString("list"));
        d.type("x");
        QVERIFY(d.snippetRun()->step(-1));
        QCOMPARE(d.cursors().size(), 2);
        QCOMPARE(d.selectedText(), QString("no\nno"));
        QVERIFY(d.snippetRun()->step(1));
        QCOMPARE(d.selectedText(), QString("x"));
        QVERIFY(d.snippetRun()->step(1));
        QCOMPARE(d.primary().pos, (TextPos{1, 6}));
        QVERIFY(!d.snippetRun()->active());
        QVERIFY(!d.snippetRun()->step(1));
        for (int i = 0; i < 9 && d.canUndo(); ++i) d.undo();
        QCOMPARE(d.text(), QString("  \nend"));
        QVERIFY(!d.snippetRun()->active());
    }
    void touchingPlacesStayApart() {
        Document d;
        d.snippetRun()->insert({0, 0}, {0, 0}, Snippet::parse("[$1$2$3]"));
        d.type("a"); d.type("b");
        QVERIFY(d.snippetRun()->step(1));
        d.type("c");
        QVERIFY(d.snippetRun()->step(1));
        d.type("d");
        QCOMPARE(d.text(), QString("[abcd]"));
        QVERIFY(d.snippetRun()->step(-1));
        QCOMPARE(d.selectedText(), QString("c"));
        QVERIFY(d.snippetRun()->step(-1));
        QCOMPARE(d.selectedText(), QString("ab"));
        d.type("x");
        QVERIFY(d.snippetRun()->step(1));
        QCOMPARE(d.selectedText(), QString("c"));
        QVERIFY(d.snippetRun()->step(1));
        QCOMPARE(d.selectedText(), QString("d"));
    }
    void nestedPlaceGrowsItsParent() {
        Document d;
        d.snippetRun()->insert({0, 0}, {0, 0}, Snippet::parse("f(${1:a, ${2:b}}) $0"));
        QCOMPARE(d.selectedText(), QString("a, b"));
        QVERIFY(d.snippetRun()->step(1));
        QCOMPARE(d.selectedText(), QString("b"));
        d.type("long");
        QVERIFY(d.snippetRun()->step(-1));
        QCOMPARE(d.selectedText(), QString("a, long"));
    }
    void newlinesInsideAPlace() {
        Document d;
        d.snippetRun()->insert({0, 0}, {0, 0}, Snippet::parse("a ${1:x} b ${2:y}\n${3:z}"));
        d.paste("1\n2");
        QVERIFY(d.snippetRun()->step(1));
        QCOMPARE(d.selectedText(), QString("y"));
        QVERIFY(d.snippetRun()->step(1));
        QCOMPARE(d.selectedText(), QString("z"));
    }
    void endsWhenTheCaretLeaves() {
        Document d;
        d.setText("one\ntwo");
        d.setCursor({0, 0});
        d.snippetRun()->insert({0, 0}, {0, 0}, Snippet::parse("a ${1:x} ${2:y} "));
        QVERIFY(d.snippetRun()->active());
        d.setCursor({1, 1});
        QVERIFY(!d.snippetRun()->active());
        d.snippetRun()->insert({1, 0}, {1, 0}, Snippet::parse("a ${1:x} ${2:y} "));
        d.undo();   // the snippet itself
        QVERIFY(!d.snippetRun()->active());
        QCOMPARE(d.text(), QString("a x y one\ntwo"));
    }
    void keysInTheEditor() {
        Document d;
        QQuickWindow w;
        CodeView v(w.contentItem());
        v.setSize(QSizeF(400, 200));
        v.setDocumentObject(&d);
        w.show();
        v.forceActiveFocus();
        d.snippetRun()->insert({0, 0}, {0, 0}, Snippet::parse("${1:a} ${2:b}"));
        QTest::keyClick(&w, Qt::Key_Tab);
        QCOMPARE(d.selectedText(), QString("b"));
        QTest::keyClick(&w, Qt::Key_Backtab, Qt::ShiftModifier);
        QCOMPARE(d.selectedText(), QString("a"));
        QTest::keyClick(&w, Qt::Key_Escape);
        QVERIFY(!d.snippetRun()->active());
        QTest::keyClick(&w, Qt::Key_Tab);
        QVERIFY(d.text().contains("  "));
        // In the app, the keys of commands are the window's
        d.setText("x\ny");
        v.setProperty("commandKeys", false);
        for (auto k : {Qt::Key_Down, Qt::Key_Up}) QTest::keyClick(&w, k, Qt::AltModifier);
        QTest::keyClick(&w, Qt::Key_Slash, Qt::ControlModifier);
        QTest::keyClick(&w, Qt::Key_BracketRight, Qt::ControlModifier);
        QTest::keyClick(&w, Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(d.text(), QString("x\ny"));
        QCOMPARE(d.primary().pos, (TextPos{0, 0}));
        QVERIFY(!d.primary().hasSelection());
        v.setProperty("commandKeys", true);
        QTest::keyClick(&w, Qt::Key_Down, Qt::AltModifier);
        QCOMPARE(d.text(), QString("y\nx"));
    }

    // ----- where they come from -----
    void findsTheRightOnes() {
        QTemporaryDir d;
        put(Snippets::userDir() + "/python.json", "{ // mine\n \"P\": {\"prefix\": [\"pp\", \"pq\"], \"body\": [\"a\", \"b\"], \"description\": \"D\"}, }");
        put(Snippets::userDir() + "/global.code-snippets", kList1);
        put(d.filePath(".vscode/team.code-snippets"), kList2);
        put(d.filePath(".vscode/settings.json"), kList3);
        put(d.filePath(".editori/snippets/rust.json"), kList4);
        put(d.filePath("a.py"), "");
        put(d.filePath("a.rs"), "");
        Snippets s;
        s.setRoot(d.path());
        const auto prefixes = [&](const QString &name) {
            OpenFile f;
            QString error;
            if (!f.load(d.filePath(name), &error)) return QStringList{error};
            QStringList l;
            for (const auto &e : s.forFile(&f)) l << e.prefix;
            return l;
        };
        QCOMPARE(prefixes("a.py"), QStringList({"team", "all", "pp", "pq"}));
        QCOMPARE(prefixes("a.rs"), QStringList({"rr", "team", "all", "gg"}));
        QSignalSpy failed(&s, &Snippets::failed);
        put(Snippets::userDir() + "/python.json", "{\n\"P\": }");
        s.setRoot(d.path());
        QCOMPARE(prefixes("a.py"), QStringList({"team", "all"}));
        QCOMPARE(prefixes("a.py").size(), 2);
        QCOMPARE(failed.size(), 1);
        QVERIFY2(failed.first().first().toString().contains("python.json") && failed.first().first().toString().contains("line 2"), qPrintable(failed.first().first().toString()));
    }
    void addsWithoutDisturbing_data() {
        QTest::addColumn<QByteArray>("before");
        QTest::newRow("none") << QByteArray();
        QTest::newRow("empty") << QByteArray("{}");
        QTest::newRow("one") << QByteArray("{\n\t\"A\": {\"prefix\": \"a\", \"body\": \"}\"}\n}\n");
        QTest::newRow("comma") << QByteArray("{\n\t\"A\": {\"prefix\": \"a\", \"body\": \"x\"},\n}\n");
        QTest::newRow("comments") << QByteArray("// top {\n{\n\t\"A\": {\"prefix\": \"a\", \"body\": \"x\"} // }\n\t/* } */\n}\n// end }\n");
        QTest::newRow("only a comment") << QByteArray("{\n// \"A\": {},\n}\n");
    }
    void addsWithoutDisturbing() {
        QFETCH(QByteArray, before);
        QTemporaryDir d;
        const QString path = d.filePath("sub/x.json");
        if (!before.isEmpty()) put(path, before);
        QCOMPARE(Snippets::add(path, "New", "n", "a \"b\"\n\tc"), QString());
        QCOMPARE(Snippets::add(path, "New", "m", "z"), QString());
        const QByteArray after = read(path);
        const QJsonObject o = QJsonDocument::fromJson(Tasks::plainJson(after)).object();
        QCOMPARE(o.value("New")["body"].toArray().at(1).toString(), QString("\tc"));
        QCOMPARE(o.value("New 2")["prefix"].toString(), QString("m"));
        QCOMPARE(o.contains("A"), before.contains("\"prefix\""));
        for (const QByteArray &c : {"// top {", "// }", "/* } */", "// end }", "// \"A\": {},"}) QCOMPARE(after.contains(c), before.contains(c));
    }
    void doesntTouchABrokenFile() {
        QTemporaryDir d;
        put(d.filePath("x.json"), "{ \"A\": ");
        QVERIFY(!Snippets::add(d.filePath("x.json"), "New", "n", "a").isEmpty());
        QCOMPARE(read(d.filePath("x.json")), QByteArray("{ \"A\": "));
    }

    void offeredWhileTyping() {
        QTemporaryDir d;
        put(d.filePath("a.txt"), "\n");
        put(Snippets::userDir() + "/global.code-snippets", kList5);
        Workspace w;
        w.openFolder(d.path());
        w.openFile(d.filePath("a.txt"));
        OpenFile *f = w.currentFile();
        auto *lang = qobject_cast<LanguageService *>(w.property("lang").value<QObject *>());
        QVERIFY(lang);
        const auto type = [&](const QString &t) { for (QChar c : t) { f->doc()->type(c); lang->typed(f, c); } };
        type("he");
        QVERIFY(lang->completion()->isActive());
        QCOMPARE(lang->completion()->count(), 1);
        QCOMPARE(lang->completion()->item(0)->kind, QString("snippet"));
        type("l");
        QVERIFY(lang->completion()->isActive());
        lang->acceptCompletion(0);
        QCOMPARE(f->doc()->text(), QString("Hello you in a.txt\n    \n"));
        QCOMPARE(f->doc()->selectedText(), QString("you"));
        QVERIFY(!lang->completion()->isActive());
        type("x hello");           // a word on its own again
        QVERIFY(lang->completion()->isActive());
        type(" ");
        QVERIFY(!lang->completion()->isActive());
        type("foo.he");            // but not a member
        QVERIFY(!lang->completion()->isActive());
        w.prefs()->setSnippets(false);
        type(" he");
        QVERIFY(!lang->completion()->isActive());
        w.prefs()->setSnippets(true);
        w.newFile();               // no name, no language
        f = w.currentFile();
        type("he");
        QVERIFY(lang->completion()->isActive());
        w.closeTab(0, w.group(0)->currentIndex());
        QVERIFY(!lang->completion()->isActive());
    }
    void staysOutOfCommentsAndStrings() {
        QTemporaryDir d;
        put(d.filePath("a.sh"), "\n");
        put(Snippets::userDir() + "/shellscript.json", kList1);
        Workspace w;
        w.openFolder(d.path());
        w.openFile(d.filePath("a.sh"));
        OpenFile *f = w.currentFile();
        auto *lang = qobject_cast<LanguageService *>(w.property("lang").value<QObject *>());
        const auto type = [&](const QString &t) { f->doc()->selectAll(); for (QChar c : t) { f->doc()->type(c); lang->typed(f, c); } return lang->completion()->isActive(); };
        QVERIFY(type("al"));
        QVERIFY(!type("# al"));
        QVERIFY(!type("echo \"al"));
        QVERIFY(type("echo al"));   // the user's own may start anywhere
    }
    void savesTheSelection() {
        QTemporaryDir d;
        put(d.filePath("a.py"), "def f():\n    if x:\n        cost = \"$5\"\n    y()\n");
        Workspace w;
        w.openFolder(d.path());
        w.openFile(d.filePath("a.py"));
        OpenFile *f = w.currentFile();
        QVERIFY(!w.saveSnippet("cost"));
        f->doc()->setCursors({Cursor{{3, 0}, {1, 4}, -1}});
        QVERIFY(!w.saveSnippet("my-cost"));   // typing would never offer it
        QVERIFY(w.saveSnippet("cost"));
        const auto list = w.snippetList();
        QCOMPARE(list.size(), 1);
        f->doc()->setCursor({4, 0});
        f->doc()->setIndent(true, 2);
        QVERIFY(w.insertSnippet(0));
        QVERIFY2(f->doc()->text().endsWith("    y()\nif x:\n  cost = \"$5\""), qPrintable(f->doc()->text()));
        QVERIFY(w.editSnippets(false));
        QCOMPARE(w.currentFile()->path(), Snippets::userDir() + "/python.json");
        QVERIFY(w.editSnippets(true));   // the example can be used as it is
        QVERIFY(w.openFile(d.filePath("a.py")));
        QTest::qWait(1600);
        QCOMPARE(w.snippetList().size(), 2);
        QCOMPARE(w.notice(), QString());
    }

    // ----- shortcuts -----
    QVariantList commands() {
        const auto c = [](const char *id, const QStringList &keys, const char *where) {
            return QVariantMap{{"id", id}, {"title", QString(id).toUpper()}, {"keys", keys}, {"where", where}};
        };
        return {c("save", {"Ctrl+S"}, "app"), c("comment", {"Ctrl+/", "Ctrl+#"}, "editor"), c("back", {"Alt+Left"}, "app"),
                c("pane", {"Alt+Left"}, "terminal"), c("palette", {"Ctrl+Shift+P", "F1"}, "all"), c("none", {}, "all")};
    }
    void shortcutsMoveBetweenCommands() {
        {
            KeyMap k;
            k.setCommands(commands());
            QCOMPARE(k.labels().value("back").toString(), QString("Alt+←"));
            QCOMPARE(k.hints().value("palette").toString(), QString(" (Ctrl+Shift+P)"));
            QCOMPARE(k.hints().value("none").toString(), QString());
            QCOMPARE(k.assign("none", {"Ctrl+S"}), QStringList({"SAVE"}));
            QCOMPARE(k.keys().value("save").toStringList(), QStringList());
            QCOMPARE(k.keys().value("none").toStringList(), QStringList({"Ctrl+S"}));
            QCOMPARE(k.assign("comment", {"Alt+Left"}), QStringList({"BACK"}));   // the terminal's own keeps it
            QCOMPARE(k.keys().value("pane").toStringList(), QStringList({"Alt+Left"}));
            QCOMPARE(k.altered(), QStringList({"save", "comment", "back", "none"}));
        }
        KeyMap k;   // remembered
        k.setCommands(commands());
        QCOMPARE(k.keys().value("none").toStringList(), QStringList({"Ctrl+S"}));
        k.reset("save");
        QCOMPARE(k.keys().value("save").toStringList(), QStringList({"Ctrl+S"}));
        QCOMPARE(k.keys().value("none").toStringList(), QStringList());
        k.resetAll();
        QCOMPARE(k.altered(), QStringList());
        QCOMPARE(QJsonDocument::fromJson(read(KeyMap::filePath())).object().size(), 0);
    }
    void shortcutsThatCantBe() {
        for (const char *bad : {"A", "Shift+A", "Return", "Escape", "Up", "Shift+Tab", "Ctrl+C", "Ctrl+V", "Ctrl+X", "Ctrl+Shift+V", "Ctrl+K, Ctrl+C", ""})
            QVERIFY2(!KeyMap::objection(bad).isEmpty(), bad);
        for (const char *good : {"Ctrl+A", "F5", "Shift+F5", "Alt+Return", "Ctrl+Shift+Ö", "Ctrl++", "Meta+A"}) QVERIFY2(KeyMap::objection(QString::fromUtf8(good)).isEmpty(), good);
        QCOMPARE(KeyMap::describe(Qt::Key_Control, Qt::ControlModifier), QString());
        QCOMPARE(KeyMap::describe(Qt::Key_Backtab, Qt::ControlModifier | Qt::ShiftModifier), QString("Ctrl+Shift+Tab"));
        QCOMPARE(KeyMap::describe(Qt::Key_5, Qt::AltModifier | Qt::KeypadModifier), QString("Alt+5"));
        // Shift that makes a symbol is part of the symbol
        QCOMPARE(KeyMap::describe(Qt::Key_Slash, Qt::ControlModifier | Qt::ShiftModifier), QString("Ctrl+/"));
        QCOMPARE(KeyMap::describe(Qt::Key_Percent, Qt::ControlModifier | Qt::ShiftModifier), QString("Ctrl+%"));
        QCOMPARE(KeyMap::describe(Qt::Key_Odiaeresis, Qt::ControlModifier | Qt::ShiftModifier), QString::fromUtf8("Ctrl+Shift+Ö"));
        QCOMPARE(KeyMap::describe(Qt::Key_F5, Qt::ShiftModifier), QString("Shift+F5"));
        {
            KeyMap k;
            QVariantList l = commands();
            l << QVariantMap{{"id", "split"}, {"title", "SPLIT"}, {"keys", QStringList{"Ctrl+Shift+5", "Ctrl+%", "Ctrl+Shift+F5"}}, {"where", "all"}};
            k.setCommands(l);
            QCOMPARE(k.assign("none", {"Ctrl+%"}), QStringList({"SPLIT"}));
            QCOMPARE(k.keys().value("split").toStringList(), QStringList({"Ctrl+Shift+F5"}));
        }
        put(KeyMap::filePath(), "{ \"save\": \"Ctrl+S\", \"none\": [\"F7\"] }");
        {
            KeyMap k;
            k.setCommands(commands());
            QCOMPARE(k.keys().value("save").toStringList(), QStringList({"Ctrl+S"}));
            QCOMPARE(k.keys().value("none").toStringList(), QStringList({"F7"}));
        }
        put(KeyMap::filePath(), "{ broken");
        KeyMap k;
        k.setCommands(commands());
        QCOMPARE(k.altered(), QStringList());
        k.assign("none", {"F9", "A", "F9"});
        QCOMPARE(k.keys().value("none").toStringList(), QStringList({"F9"}));
        QCOMPARE(read(KeyMap::filePath() + ".broken"), QByteArray("{ broken"));
        QFile::remove(KeyMap::filePath() + ".broken");
    }
};
QTEST_MAIN(TstSnippets)
#include "tst_snippets.moc"
