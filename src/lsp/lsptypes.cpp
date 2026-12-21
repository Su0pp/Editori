#include "lsptypes.h"
#include "document.h"
#include "linediff.h"
#include "textsearch.h"
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QUrl>
#include <algorithm>

namespace Lsp {

static QLatin1String L(const char *s) { return QLatin1String(s); }

QString uriFromPath(const QString &path) { return QString::fromLatin1(QUrl::fromLocalFile(path).toEncoded(QUrl::FullyEncoded)); }

QString pathFromUri(const QString &uri)
{
    const QUrl u(uri);
    return u.isLocalFile() ? QDir::cleanPath(u.toLocalFile()) : QString();
}

QJsonObject position(TextPos p) { return {{L("line"), p.line}, {L("character"), p.col}}; }
QJsonObject range(TextPos a, TextPos b) { return {{L("start"), position(a)}, {L("end"), position(b)}}; }

TextPos parsePosition(const QJsonValue &v)
{
    // Servers may send "end of line/file" as huge numbers; toInt() turns non-int doubles into the default.
    auto num = [](const QJsonValue &x) { return int(qBound(0.0, x.toDouble(), 1e9)); };
    return {num(v[L("line")]), num(v[L("character")])};
}

QVector<Edit> parseEdits(const QJsonValue &v)
{
    QVector<Edit> out;
    for (const QJsonValue &e : v.toArray()) {
        QString t = e[L("newText")].toString();
        t.replace(L("\r\n"), L("\n"));
        out.append({parsePosition(e[L("range")][L("start")]), parsePosition(e[L("range")][L("end")]), t});
    }
    return out;
}

QVector<Location> parseLocations(const QJsonValue &v)
{
    QVector<Location> out;
    auto add = [&out](const QJsonValue &l) {
        const bool link = l[L("targetUri")].isString();
        const QJsonValue r = link ? l[L("targetSelectionRange")] : l[L("range")];
        const QString path = pathFromUri(l[link ? L("targetUri") : L("uri")].toString());
        if (!path.isEmpty()) out.append({path, parsePosition(r[L("start")]), parsePosition(r[L("end")])});
    };
    if (v.isArray()) for (const QJsonValue &l : v.toArray()) add(l);
    else if (v.isObject()) add(v);
    return out;
}

QVector<FileEdits> parseWorkspaceEdit(const QJsonValue &v, bool *ok)
{
    *ok = true;
    QVector<FileEdits> out;
    auto add = [&](const QString &uri, int version, const QJsonValue &edits) {
        const QString path = pathFromUri(uri);
        if (path.isEmpty()) { *ok = false; return; }
        const auto parsed = parseEdits(edits);
        if (parsed.isEmpty()) return;
        for (FileEdits &f : out) if (f.path == path) { f.edits += parsed; return; }
        out.append({path, version, parsed});
    };
    const QJsonValue docs = v[L("documentChanges")];
    if (docs.isArray()) {
        for (const QJsonValue &d : docs.toArray()) {
            if (d[L("kind")].isString()) { *ok = false; continue; }   // create/rename/delete file
            add(d[L("textDocument")][L("uri")].toString(), d[L("textDocument")][L("version")].toInt(-1), d[L("edits")]);
        }
    } else {
        const QJsonObject changes = v[L("changes")].toObject();
        for (auto it = changes.begin(); it != changes.end(); ++it) add(it.key(), -1, it.value());
    }
    return out;
}

QVector<Diagnostic> parseDiagnostics(const QJsonArray &a)
{
    QVector<Diagnostic> out;
    for (const QJsonValue &d : a) {
        Diagnostic x;
        x.a = parsePosition(d[L("range")][L("start")]);
        x.b = parsePosition(d[L("range")][L("end")]);
        if (x.b < x.a) x.b = x.a;
        x.severity = qBound(1, d[L("severity")].toInt(1), 4);
        x.message = d[L("message")].toString();
        x.source = d[L("source")].toString();
        const QJsonValue c = d[L("code")];
        x.code = c.isString() ? c.toString() : c.isDouble() ? QString::number(c.toInt()) : QString();
        out << x;
    }
    return out;
}

QString hoverMarkdown(const QJsonValue &c)
{
    auto one = [](const QJsonValue &v) -> QString {
        if (v.isString()) return v.toString();
        if (v[L("language")].isString())
            return L("```") + v[L("language")].toString() + L("\n") + v[L("value")].toString() + L("\n```");
        if (v[L("kind")].toString() == L("plaintext"))   // keep its line breaks and symbols as they are
            return L("```\n") + v[L("value")].toString() + L("\n```");
        return v[L("value")].toString();
    };
    QStringList parts;
    if (c.isArray()) { for (const QJsonValue &v : c.toArray()) parts << one(v); }
    else parts << one(c);
    parts.removeAll(QString());
    return parts.join(L("\n\n---\n\n")).trimmed();
}

QString plainFromSnippet(const QString &s)
{
    // $1, $0 -> "", ${1:text} -> text, ${1|a,b|} -> a, \$ -> $
    QString out;
    int depth = 0;
    for (int i = 0; i < s.size(); ++i) {
        const QChar c = s.at(i);
        if (c == L("\\") && i + 1 < s.size()) { out += s.at(++i); continue; }
        if (c == L("$") && i + 1 < s.size()) {
            int j = i + 1;
            const bool brace = s.at(j) == L("{");
            if (brace) ++j;
            const int from = j;
            while (j < s.size() && (s.at(j).isLetterOrNumber() || s.at(j) == L("_"))) ++j;
            if (j > from) {
                if (!brace) { i = j - 1; continue; }
                if (j < s.size() && s.at(j) == L("|")) {
                    const int bar = s.indexOf(L("|}"), j);
                    if (bar > 0) { out += s.mid(j + 1, bar - j - 1).section(QLatin1Char(','), 0, 0); i = bar + 1; continue; }
                }
                if (j < s.size() && s.at(j) == L(":")) { ++depth; i = j; continue; }
                if (j < s.size() && s.at(j) == L("}")) { i = j; continue; }
            }
        }
        if (c == L("}") && depth > 0) { --depth; continue; }
        out += c;
    }
    return out;
}

bool normalizeEdits(const TextBuffer &buf, QVector<Edit> &edits)
{
    auto clamp = [&buf](TextPos p) {
        if (p.line >= buf.lineCount()) return buf.endPos();
        return TextPos{p.line, qMin(p.col, int(buf.line(p.line).size()))};
    };
    for (Edit &e : edits) {
        e.a = clamp(e.a);
        e.b = clamp(e.b);
        if (e.b < e.a) return false;
    }
    std::stable_sort(edits.begin(), edits.end(), [](const Edit &x, const Edit &y) { return x.a < y.a || (x.a == y.a && x.b < y.b); });
    QVector<Edit> out;
    for (const Edit &e : edits) {
        if (!out.isEmpty()) {
            Edit &p = out.last();
            if (e.a < p.b) return false;
            if (e.a == p.a) { p.text += e.text; p.b = e.b; continue; }   // several inserts at one place keep their order
        }
        out << e;
    }
    edits = out;
    return true;
}

bool replacesOnly(const TextBuffer &buf, const QVector<Edit> &edits, const QString &word)
{
    if (word.isEmpty()) return false;
    for (const Edit &e : edits) {
        if (e.a.line != e.b.line || e.a.line >= buf.lineCount()) return false;
        const QString &l = buf.line(e.a.line);
        if (e.b < e.a || e.b.col > l.size()) return false;
        if (e.a == e.b) {
            const bool before = l.mid(e.a.col, word.size()) == word;
            const bool after = e.a.col >= word.size() && l.mid(e.a.col - word.size(), word.size()) == word;
            if (!before && !after) return false;
        } else if (l.mid(e.a.col, e.b.col - e.a.col) != word) {
            return false;
        }
    }
    return true;
}

// Drops what's the same at both ends of a replacement within one line.
static Edit trimmed(int line, int col, const QString &old, const QString &now)
{
    int p = 0, s = 0;
    const int n = qMin(old.size(), now.size());
    while (p < n && old.at(p) == now.at(p)) ++p;
    while (s < n - p && old.at(old.size() - 1 - s) == now.at(now.size() - 1 - s)) ++s;
    return {{line, col + p}, {line, col + int(old.size()) - s}, now.mid(p, now.size() - p - s)};
}

QVector<Edit> refined(const TextBuffer &buf, const QVector<Edit> &edits)
{
    QVector<Edit> out;
    for (const Edit &e : edits) {
        const QStringList a = buf.text(e.a, e.b).split(QLatin1Char('\n')), b = e.text.split(QLatin1Char('\n'));
        if (a.size() == 1 && b.size() == 1) { out << trimmed(e.a.line, e.a.col, a.first(), b.first()); continue; }
        auto start = [&](int i) { return TextPos{e.a.line + i, i == 0 ? e.a.col : 0}; };
        auto end = [&](int i) { return TextPos{e.a.line + i, start(i).col + int(a.at(i).size())}; };
        for (const DiffHunk &h : diffLines(a, b, 1000)) {
            const int an = h.aStart + h.aCount;
            if (h.aCount == h.bCount) {
                for (int i = 0; i < h.aCount; ++i) out << trimmed(e.a.line + h.aStart + i, start(h.aStart + i).col, a.at(h.aStart + i), b.at(h.bStart + i));
                continue;
            }
            const QString text = b.mid(h.bStart, h.bCount).join(QLatin1Char('\n'));
            if (an < a.size())   // whole lines, up to the start of the next one
                out << Edit{start(h.aStart), start(an), h.bCount ? text + QLatin1Char('\n') : QString()};
            else if (h.aStart > 0)   // reaches the end: take the line break before instead
                out << Edit{end(h.aStart - 1), end(a.size() - 1), h.bCount ? QLatin1Char('\n') + text : QString()};
            else
                out << Edit{e.a, e.b, text};
        }
    }
    return out;
}

QPair<int, bool> detectIndent(const QStringList &lines)
{
    int tabs = 0, spaces = 0, previous = 0;
    int steps[9] = {};
    for (int i = 0; i < lines.size() && i < 5000; ++i) {
        const QString &l = lines.at(i);
        int ws = 0;
        while (ws < l.size() && l.at(ws) == QLatin1Char(' ')) ++ws;
        if (ws == l.size()) continue;
        if (l.at(0) == QLatin1Char('\t')) { ++tabs; continue; }
        if (ws > 0) ++spaces;
        const int step = qAbs(ws - previous);
        if (step >= 2 && step <= 8) ++steps[step];
        previous = ws;
    }
    if (tabs > spaces) return {4, false};
    int best = 4;
    for (int i : {2, 3, 4, 8}) if (steps[i] > steps[best]) best = i;
    return {best, true};
}

bool applyEdits(Document *doc, QVector<Edit> edits)
{
    if (!doc || doc->isReadOnly() || !normalizeEdits(doc->buffer(), edits)) return false;
    QVector<TextRange> ranges;
    QStringList texts;
    for (const Edit &e : edits) {
        if (doc->buffer().text(e.a, e.b) == e.text) continue;   // no-op edits would only add undo noise
        ranges << TextRange{e.a, e.b};
        texts << e.text;
    }
    if (!ranges.isEmpty()) doc->replaceRanges(ranges, texts);
    return true;
}

QJsonArray contentChanges(const QStringList &old, const QStringList &now, bool incremental)
{
    const int n = old.size(), m = now.size();
    int pre = 0;
    while (pre < n && pre < m && old.at(pre) == now.at(pre)) ++pre;
    if (pre == n && pre == m) return {};
    if (!incremental || n == 0) return {QJsonObject{{L("text"), now.join(QLatin1Char('\n'))}}};
    pre = qMin(pre, qMin(n, m) - 1);   // the range has to start on a line both versions have
    int suf = 0;
    while (suf < n - pre - 1 && suf < m - pre - 1 && old.at(n - 1 - suf) == now.at(m - 1 - suf)) ++suf;
    // [pre, n - suf) lines became [pre, m - suf); the last of them keeps its line break outside the range.
    const TextPos a{pre, 0}, b{n - suf - 1, int(old.at(n - suf - 1).size())};
    return {QJsonObject{{L("range"), range(a, b)}, {L("text"), QStringList(now.mid(pre, m - suf - pre)).join(QLatin1Char('\n'))}}};
}

QString languageIdForPath(const QString &path)
{
    static const QHash<QString, QString> bySuffix = {
        {"c", "c"}, {"h", "cpp"}, {"cc", "cpp"}, {"cpp", "cpp"}, {"cxx", "cpp"}, {"hh", "cpp"}, {"hpp", "cpp"}, {"hxx", "cpp"},
        {"rs", "rust"}, {"py", "python"}, {"pyi", "python"}, {"go", "go"}, {"lua", "lua"}, {"qml", "qml"},
        {"js", "javascript"}, {"mjs", "javascript"}, {"cjs", "javascript"}, {"jsx", "javascriptreact"},
        {"ts", "typescript"}, {"mts", "typescript"}, {"cts", "typescript"}, {"tsx", "typescriptreact"},
        {"sh", "shellscript"}, {"bash", "shellscript"}, {"json", "json"}, {"jsonc", "jsonc"}, {"html", "html"}, {"htm", "html"},
        {"css", "css"}, {"scss", "scss"}, {"less", "less"}, {"yaml", "yaml"}, {"yml", "yaml"}, {"toml", "toml"},
        {"cmake", "cmake"}, {"zig", "zig"}, {"java", "java"}, {"kt", "kotlin"}, {"nix", "nix"}, {"rb", "ruby"}, {"php", "php"},
        {"cs", "csharp"}, {"dart", "dart"}, {"hs", "haskell"}, {"swift", "swift"}, {"svelte", "svelte"}, {"md", "markdown"},
    };
    const QFileInfo fi(path);
    if (fi.fileName() == L("CMakeLists.txt")) return QStringLiteral("cmake");
    return bySuffix.value(fi.suffix().toLower());
}

QVector<ServerSpec> serversFor(const QString &id)
{
    static const QVector<ServerSpec> clangd = {{"clangd", {"clangd"}}};
    static const QVector<ServerSpec> ts = {{"typescript-language-server", {"typescript-language-server", "--stdio"}}, {"vtsls", {"vtsls", "--stdio"}}};
    static const QVector<ServerSpec> css = {{"vscode-css-language-server", {"vscode-css-language-server", "--stdio"}}, {"vscode-css-languageserver", {"vscode-css-languageserver", "--stdio"}}};
    static const QVector<ServerSpec> json = {{"vscode-json-language-server", {"vscode-json-language-server", "--stdio"}}, {"vscode-json-languageserver", {"vscode-json-languageserver", "--stdio"}}};
    static const QHash<QString, QVector<ServerSpec>> table = {
        {"c", clangd}, {"cpp", clangd},
        {"rust", {{"rust-analyzer", {"rust-analyzer"}}}},
        {"python", {{"basedpyright", {"basedpyright-langserver", "--stdio"}}, {"pyright", {"pyright-langserver", "--stdio"}}, {"pylsp", {"pylsp"}}}},
        {"go", {{"gopls", {"gopls"}}}},
        {"lua", {{"lua-language-server", {"lua-language-server"}}}},
        {"qml", {{"qmlls", {"qmlls6"}}, {"qmlls", {"qmlls"}}}},
        {"javascript", ts}, {"javascriptreact", ts}, {"typescript", ts}, {"typescriptreact", ts},
        {"shellscript", {{"bash-language-server", {"bash-language-server", "start"}}}},
        {"json", json}, {"jsonc", json}, {"css", css}, {"scss", css}, {"less", css},
        {"html", {{"vscode-html-language-server", {"vscode-html-language-server", "--stdio"}}, {"vscode-html-languageserver", {"vscode-html-languageserver", "--stdio"}}}},
        {"yaml", {{"yaml-language-server", {"yaml-language-server", "--stdio"}}}},
        {"toml", {{"taplo", {"taplo", "lsp", "stdio"}}}},
        {"cmake", {{"cmake-language-server", {"cmake-language-server"}}}},
        {"zig", {{"zls", {"zls"}}}},
        {"java", {{"jdtls", {"jdtls"}}}},
        {"kotlin", {{"kotlin-language-server", {"kotlin-language-server"}}}},
        {"nix", {{"nixd", {"nixd"}}, {"nil", {"nil"}}}},
        {"ruby", {{"ruby-lsp", {"ruby-lsp"}}, {"solargraph", {"solargraph", "stdio"}}}},
        {"php", {{"intelephense", {"intelephense", "--stdio"}}}},
        {"csharp", {{"csharp-ls", {"csharp-ls"}}}},
        {"dart", {{"dart", {"dart", "language-server"}}}},
        {"haskell", {{"haskell-language-server", {"haskell-language-server-wrapper", "--lsp"}}}},
        {"swift", {{"sourcekit-lsp", {"sourcekit-lsp"}}}},
        {"svelte", {{"svelteserver", {"svelteserver", "--stdio"}}}},
        {"markdown", {{"marksman", {"marksman", "server"}}}},
    };
    return table.value(id);
}
}
