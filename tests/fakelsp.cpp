// A small scripted language server. It mirrors the documents it's sent, so the tests can
// check that Editori's incremental updates add up to the real text.
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QStringList>
#include <QUrl>
#include <cstdio>

static QMap<QString, QString> docs;
static QMap<QString, QString> disk;   // files read from disk, cached like real servers do
static QFile out;

static void send(QJsonObject m)
{
    m["jsonrpc"] = "2.0";
    const QByteArray b = QJsonDocument(m).toJson(QJsonDocument::Compact);
    out.write("Content-Length: " + QByteArray::number(b.size()) + "\r\n\r\n" + b);
    out.flush();
}
static int offset(const QString &t, const QJsonValue &p)
{
    const QStringList lines = t.split('\n');
    int o = 0;
    const int line = p["line"].toInt();
    if (line >= lines.size()) { fprintf(stderr, "position past the end\n"); exit(3); }
    for (int i = 0; i < line; ++i) o += lines[i].size() + 1;
    if (p["character"].toInt() > lines[line].size()) { fprintf(stderr, "column past the end\n"); exit(3); }
    return o + p["character"].toInt();
}
static QJsonObject pos(int l, int c) { return {{"line", l}, {"character", c}}; }
static QJsonObject rng(int l, int a, int b) { return {{"start", pos(l, a)}, {"end", pos(l, b)}}; }
static QString wordAt(const QString &line, int c, int *start = nullptr)
{
    int a = c, b = c;
    while (a > 0 && line[a - 1].isLetterOrNumber()) --a;
    while (b < line.size() && line[b].isLetterOrNumber()) ++b;
    if (start) *start = a;
    return line.mid(a, b - a);
}
static QJsonArray occurrences(const QString &uri, const QString &w, const QString &newText = {})
{
    QJsonArray r;
    if (w.isEmpty()) return r;
    const QStringList lines = docs[uri].split('\n');
    const QRegularExpression re("\\b" + QRegularExpression::escape(w) + "\\b");
    for (int i = 0; i < lines.size(); ++i)
        for (auto it = re.globalMatch(lines[i]); it.hasNext();) {
            const auto m = it.next();
            QJsonObject o{{"range", rng(i, m.capturedStart(), m.capturedEnd())}};
            if (newText.isEmpty()) o["uri"] = uri; else o["newText"] = newText;
            r.append(o);
        }
    return r;
}
static QJsonObject edit(const QString &uri, const QJsonObject &range, const QString &text)
{
    return {{"changes", QJsonObject{{uri, QJsonArray{QJsonObject{{"range", range}, {"newText", text}}}}}}};
}
static void sendEdit(const QString &uri, const QJsonObject &range, const QString &text)
{
    send({{"id", "edit"}, {"method", "workspace/applyEdit"}, {"params", QJsonObject{{"edit", edit(uri, range, text)}}}});
}
static void diagnose(const QString &uri, const QJsonValue &version)
{
    QJsonArray d;
    const QStringList lines = docs[uri].split('\n');
    for (int i = 0; i < lines.size(); ++i) {
        if (lines[i].contains("CRASH")) { fprintf(stderr, "fake crash\n"); exit(1); }
        const int e = lines[i].indexOf("BUG"), w = lines[i].indexOf("TODO");
        if (e >= 0) d.append(QJsonObject{{"range", rng(i, e, e + 3)}, {"severity", 1}, {"message", "found a bug"}, {"source", "fake"}, {"code", "B1"}, {"data", QJsonObject{{"fixable", !lines[i].contains("HOPELESS")}}}});
        if (w >= 0) d.append(QJsonObject{{"range", rng(i, w, w + 4)}, {"severity", 2}, {"message", "unfinished"}, {"source", "fake"}});
    }
    send({{"method", "textDocument/publishDiagnostics"}, {"params", QJsonObject{{"uri", uri}, {"version", version}, {"diagnostics", d}}}});
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QFile in;
    (void)in.open(stdin, QIODevice::ReadOnly);
    (void)out.open(stdout, QIODevice::WriteOnly);
    if (app.arguments().contains("--fail")) { fprintf(stderr, "no config found\n"); return 2; }
    const bool full = app.arguments().contains("--full");
    while (true) {
        int len = -1;
        while (true) {
            const QByteArray h = in.readLine();
            if (h.isEmpty()) return 0;
            if (h.trimmed().isEmpty()) break;
            if (h.startsWith("Content-Length:")) len = h.mid(15).trimmed().toInt();
        }
        const QJsonObject m = QJsonDocument::fromJson(in.read(len)).object();
        const QString method = m["method"].toString();
        const QJsonValue p = m["params"], id = m["id"];
        const QString uri = p["textDocument"]["uri"].toString();
        const int line = p["position"]["line"].toInt(), col = p["position"]["character"].toInt();
        const QString text = docs.value(uri).split('\n').value(line);
        auto reply = [&](const QJsonValue &r) { send({{"id", id}, {"result", r}}); };
        if (method == "initialize") {
            reply(QJsonObject{{"capabilities", QJsonObject{
                {"textDocumentSync", full ? 1 : 2}, {"hoverProvider", true}, {"definitionProvider", true}, {"referencesProvider", true},
                {"renameProvider", true}, {"documentFormattingProvider", true},
                {"codeActionProvider", QJsonObject{{"resolveProvider", true}}}, {"executeCommandProvider", QJsonObject{{"commands", QJsonArray{"fake.shout", "fake.fail"}}}},
                {"completionProvider", QJsonObject{{"triggerCharacters", QJsonArray{"."}}, {"resolveProvider", true}}},
                {"signatureHelpProvider", QJsonObject{{"triggerCharacters", QJsonArray{"(", ","}}}}}}});
            send({{"id", "cfg"}, {"method", "workspace/configuration"}, {"params", QJsonObject{{"items", QJsonArray{QJsonObject()}}}}});
        } else if (method == "exit") {
            return 0;
        } else if (method == "shutdown") {
            reply(QJsonValue::Null);
        } else if (method == "textDocument/didOpen") {
            docs[uri] = p["textDocument"]["text"].toString();
            diagnose(uri, p["textDocument"]["version"]);
        } else if (method == "textDocument/didChange") {
            for (const QJsonValue &c : p["contentChanges"].toArray()) {
                if (!c["range"].isObject()) { docs[uri] = c["text"].toString(); continue; }
                const int a = offset(docs[uri], c["range"]["start"]), b = offset(docs[uri], c["range"]["end"]);
                docs[uri].replace(a, b - a, c["text"].toString());
            }
            diagnose(uri, p["textDocument"]["version"]);
        } else if (method == "textDocument/didSave") {
            send({{"method", "window/showMessage"}, {"params", QJsonObject{{"type", 1}, {"message", "saved"}}}});
            if (docs[uri].contains("ROGUE")) sendEdit(uri, rng(0, 0, 0), "surprise ");
        } else if (method == "workspace/didChangeWatchedFiles") {
            for (const QJsonValue &c : p["changes"].toArray()) disk.remove(c["uri"].toString());
        } else if (method == "textDocument/didClose") {
            docs.remove(uri);
        } else if (method == "textDocument/hover") {
            reply(QJsonObject{{"contents", QJsonObject{{"kind", "markdown"}, {"value", text.contains("DUMP") ? docs[uri] : "**" + wordAt(text, col) + "**"}}}});
        } else if (method == "textDocument/completion") {
            int s = 0;
            wordAt(text, col, &s);
            QJsonArray items{
                QJsonObject{{"label", "alphabet"}, {"kind", 3}, {"detail", "int alphabet()"}},
                QJsonObject{{"label", "alpha"}, {"kind", 6}, {"sortText", "0"}},
                QJsonObject{{"label", "Beta"}, {"kind", 7}, {"textEdit", QJsonObject{{"range", rng(line, s, col)}, {"newText", "Beta"}}},
                            {"additionalTextEdits", QJsonArray{QJsonObject{{"range", rng(0, 0, 0)}, {"newText", "import Beta\n"}}}}},
                QJsonObject{{"label", "Lazy"}, {"kind", 7}},
                QJsonObject{{"label", "snip"}, {"insertText", "snip(${1:arg}, $2)$0"}, {"insertTextFormat", 2}}};
            if (col > 0 && text[col - 1] == '.') items.append(QJsonObject{{"label", "arrow"}, {"textEdit", QJsonObject{{"range", rng(line, col, col)}, {"newText", "arrow"}}},
                {"additionalTextEdits", QJsonArray{QJsonObject{{"range", rng(line, col - 1, col)}, {"newText", "->"}}}}});
            reply(QJsonObject{{"isIncomplete", false}, {"items", items}});
        } else if (method == "completionItem/resolve") {
            QJsonObject it = p.toObject();
            if (it["label"] == "Lazy") it["additionalTextEdits"] = QJsonArray{QJsonObject{{"range", rng(0, 0, 0)}, {"newText", "import Lazy\n"}}};
            reply(it);
        } else if (method == "textDocument/definition") {
            const QJsonArray o = occurrences(uri, wordAt(text, col));
            reply(o.isEmpty() ? QJsonValue() : text.contains("many") ? QJsonValue(o) : o.first());
        } else if (method == "textDocument/references") {
            reply(occurrences(uri, wordAt(text, col)));
        } else if (method == "textDocument/rename") {
            const QString w = wordAt(text, col), n = p["newName"].toString();
            QJsonObject changes{{uri, occurrences(uri, w, n)}};
            // A second file next to it, which the editor may not have open.
            const QString other = QUrl(uri).toLocalFile().section('/', 0, -2) + (w == "escape" ? "/../outside.fake" : "/other.fake");
            QFile f(other);
            if (f.open(QIODevice::ReadOnly)) {
                const QString ou = QString::fromLatin1(QUrl::fromLocalFile(other).toEncoded());
                if (!docs.contains(ou)) { if (!disk.contains(ou)) disk[ou] = QString::fromUtf8(f.readAll()).remove('\r'); docs[ou] = disk[ou]; changes[ou] = occurrences(ou, w, n); docs.remove(ou); }
                else changes[ou] = occurrences(ou, w, n);
            }
            reply(QJsonObject{{"changes", changes}});
        } else if (method == "textDocument/formatting") {
            QJsonArray e;
            const QStringList lines = docs[uri].split('\n');
            if (lines[0].contains("HANG")) continue;
            if (lines[0].contains("WHOLE")) {   // like prettier: one edit replacing everything
                QStringList o;
                for (QString l : lines) { while (l.endsWith(' ')) l.chop(1); o << l; if (l == "split") o << "inserted"; }
                reply(QJsonArray{QJsonObject{{"range", QJsonObject{{"start", pos(0, 0)}, {"end", pos(lines.size(), 0)}}}, {"newText", o.join('\n')}}});
                continue;
            }
            if (lines[0].contains("OPTIONS")) {
                reply(QJsonArray{QJsonObject{{"range", rng(0, 0, 0)}, {"newText", QString("%1/%2 ").arg(p["options"]["tabSize"].toInt()).arg(p["options"]["insertSpaces"].toBool())}}});
                continue;
            }
            for (int i = 0; i < lines.size(); ++i) {
                int n = lines[i].size();
                while (n > 0 && lines[i][n - 1] == ' ') --n;
                if (n < lines[i].size()) e.append(QJsonObject{{"range", rng(i, n, lines[i].size())}, {"newText", ""}});
            }
            reply(e);
        } else if (method == "textDocument/codeAction") {
            QJsonArray r;
            const QJsonValue only = p["context"]["only"][0];
            if (only.isString()) {
                if (docs[uri].contains("import")) r.append(QJsonObject{{"title", "Sort"}, {"kind", only}, {"edit", edit(uri, rng(0, 0, 0), "sorted\n")}});
                reply(r);
                continue;
            }
            const QJsonValue at = p["range"]["start"];
            r.append(QJsonObject{{"title", "Shout"}, {"kind", "refactor.rewrite"}, {"command", QJsonObject{{"title", "Shout"}, {"command", "fake.shout"}, {"arguments", QJsonArray{uri, at["line"]}}}}});
            r.append(QJsonObject{{"title", "Old style"}, {"command", "fake.fail"}});
            r.append(QJsonObject{{"title", "Client only"}, {"command", "vscode.doThings"}});
            r.append(QJsonObject{{"title", "Not now"}, {"kind", "quickfix"}, {"disabled", QJsonObject{{"reason", "no"}}}});
            for (const QJsonValue &d : p["context"]["diagnostics"].toArray()) {
                if (d["message"] == "found a bug" && d["data"]["fixable"].toBool()) {
                    r.append(QJsonObject{{"title", "Remove it"}, {"kind", "quickfix"}, {"edit", edit(uri, d["range"].toObject(), "")}});
                    QJsonObject changes = edit(uri, d["range"].toObject(), "fine").value("changes").toObject();
                    const QString other = QUrl(uri).toLocalFile().section('/', 0, -2) + "/other.fake";
                    if (docs[uri].contains("BOTH")) changes[QString::fromLatin1(QUrl::fromLocalFile(other).toEncoded())] = QJsonArray{QJsonObject{{"range", rng(0, 0, 0)}, {"newText", "seen "}}};
                    r.append(QJsonObject{{"title", "Make it fine"}, {"kind", "quickfix"}, {"isPreferred", true}, {"edit", QJsonObject{{"changes", changes}}}});
                } else if (d["message"] == "unfinished") {
                    r.append(QJsonObject{{"title", "Finish it"}, {"kind", "quickfix"}, {"data", QJsonObject{{"uri", uri}, {"range", d["range"]}}}});
                }
            }
            reply(r);
        } else if (method == "codeAction/resolve") {
            QJsonObject a = p.toObject();
            const QJsonValue data = a.value("data");
            if (data.isObject()) a["edit"] = edit(data["uri"].toString(), data["range"].toObject(), "DONE");
            reply(a);
        } else if (method == "workspace/executeCommand") {
            if (p["command"] == "fake.fail") { send({{"id", id}, {"error", QJsonObject{{"code", -1}, {"message", "it broke"}}}}); continue; }
            const QString u = p["arguments"][0].toString();
            const int l = p["arguments"][1].toInt();
            const QString t = docs[u].split('\n').value(l);
            sendEdit(u, rng(l, 0, t.size()), t.toUpper());
            reply(QJsonValue::Null);
        } else if (method.isEmpty() && id.toString() == "edit") {
            send({{"method", "window/showMessage"}, {"params", QJsonObject{{"type", 1}, {"message", m["result"]["applied"].toBool() ? "edit applied" : "edit refused"}}}});
        } else if (method == "textDocument/signatureHelp") {
            const int open = text.lastIndexOf('(', col - 1);
            if (open < 0 || text.mid(open, col - open).contains(')')) { reply(QJsonValue::Null); continue; }
            reply(QJsonObject{{"signatures", QJsonArray{QJsonObject{{"label", "f(int a, int b)"}, {"parameters",
                QJsonArray{QJsonObject{{"label", QJsonArray{2, 7}}}, QJsonObject{{"label", "int b"}}}}}}},
                {"activeSignature", 0}, {"activeParameter", text.mid(open, col - open).count(',')}});
        } else if (!id.isUndefined() && !method.isEmpty()) {
            send({{"id", id}, {"error", QJsonObject{{"code", -32601}, {"message", "nope"}}}});
        }
    }
}
