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
static void diagnose(const QString &uri, const QJsonValue &version)
{
    QJsonArray d;
    const QStringList lines = docs[uri].split('\n');
    for (int i = 0; i < lines.size(); ++i) {
        if (lines[i].contains("CRASH")) { fprintf(stderr, "fake crash\n"); exit(1); }
        const int e = lines[i].indexOf("BUG"), w = lines[i].indexOf("TODO");
        if (e >= 0) d.append(QJsonObject{{"range", rng(i, e, e + 3)}, {"severity", 1}, {"message", "found a bug"}, {"source", "fake"}});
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
