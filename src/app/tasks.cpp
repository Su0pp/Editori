#include "tasks.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QThread>

namespace Tasks {
namespace {
QByteArray readSmall(const QString &path)
{
    if (!QFileInfo(path).isFile()) return {};   // not a pipe, which would wait for ever
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 2 * 1024 * 1024) return {};
    return f.readAll();
}

Task make(const QString &dir, const QString &source, const QString &name, const QString &command)
{
    Task t;
    t.name = source + QStringLiteral(": ") + name;
    t.id = t.slot = t.name + QLatin1Char('\n') + dir;
    t.command = t.shown = command;
    t.dir = dir;
    return t;
}

int lineAt(const QByteArray &text, int offset) { return text.left(offset).count('\n') + 1; }

QString absolute(const QString &dir, const QString &sub)
{
    return sub.isEmpty() ? dir : QDir::cleanPath(QDir(dir).absoluteFilePath(sub));
}

void readOwn(QVector<Task> &out, const QString &dir, const Context &ctx, const QJsonObject &o)
{
    Task t;
    t.name = o.value(QLatin1String("name")).toString().trimmed();
    const QString command = o.value(QLatin1String("command")).toString();
    if (t.name.isEmpty()) t.name = command.simplified().left(60);
    if (command.trimmed().isEmpty()) return;
    QStringList unknown;
    t.command = fillIn(command, ctx, dir, &t.env, &unknown);
    t.shown = fillIn(command, ctx, dir, nullptr, nullptr);
    t.dir = absolute(dir, fillIn(o.value(QLatin1String("dir")).toString(), ctx, dir, nullptr, &unknown));
    const QJsonObject env = o.value(QLatin1String("env")).toObject();
    for (auto it = env.begin(); it != env.end(); ++it) t.env.insert(it.key(), fillIn(it.value().toString(), ctx, dir, nullptr, &unknown));
    if (!unknown.isEmpty()) t.problem = QStringLiteral("it uses %1, which can't be filled in now").arg(unknown.first());
    t.id = t.slot = QStringLiteral("own\n") + t.name + QLatin1Char('\n') + t.dir;
    out << t;
}

// "text" or {"value": "text"}
QString textOf(const QJsonValue &v) { return v.isObject() ? v.toObject().value(QLatin1String("value")).toVariant().toString() : v.toVariant().toString(); }

void readVsCode(QVector<Task> &out, const QString &dir, const Context &ctx, QJsonObject o)
{
    const QJsonObject onLinux = o.value(QLatin1String("linux")).toObject();
    for (auto it = onLinux.begin(); it != onLinux.end(); ++it) o.insert(it.key(), it.value());
    if (o.value(QLatin1String("hide")).toBool()) return;
    Task t;
    QStringList unknown;
    const QString type = o.value(QLatin1String("type")).toString();
    const QJsonObject options = o.value(QLatin1String("options")).toObject();
    t.name = o.value(QLatin1String("label")).toString(o.value(QLatin1String("taskName")).toString()).trimmed();
    t.dir = absolute(dir, fillIn(options.value(QLatin1String("cwd")).toString(), ctx, dir, nullptr, &unknown));
    if (type == QLatin1String("npm")) {
        const QString script = o.value(QLatin1String("script")).toString();
        if (t.name.isEmpty()) t.name = QStringLiteral("npm: ") + script;
        t.command = QStringLiteral("npm run ") + shellQuote(script);
        t.shown = t.command;
        t.dir = absolute(t.dir, o.value(QLatin1String("path")).toString());
    } else {
        // For a process nothing is the shell's; for a shell command only arguments with spaces are kept whole.
        const bool process = type == QLatin1String("process") || type == QLatin1String("cppbuild");
        const auto word = [&](const QJsonValue &v, bool arg, bool show) {
            const QString s = textOf(v);
            static const QRegularExpression space(QStringLiteral("\\s"));
            if (process || v.isObject() || (arg && s.contains(space))) return shellQuote(fillIn(s, ctx, dir, nullptr, &unknown));
            return fillIn(s, ctx, dir, show ? nullptr : &t.env, &unknown);
        };
        QVector<QPair<QJsonValue, bool>> parts;
        if (!textOf(o.value(QLatin1String("command"))).trimmed().isEmpty()) {
            parts << qMakePair(o.value(QLatin1String("command")), false);
            for (const QJsonValue a : o.value(QLatin1String("args")).toArray()) parts << qMakePair(a, true);
        }
        QStringList words, shown;
        for (const auto &p : std::as_const(parts)) { words << word(p.first, p.second, false); shown << word(p.first, p.second, true); }
        t.command = words.join(QLatin1Char(' '));
        t.shown = shown.join(QLatin1Char(' '));
    }
    if (t.name.isEmpty()) t.name = t.shown.simplified().left(60);
    if (t.name.isEmpty()) return;
    const QJsonObject env = options.value(QLatin1String("env")).toObject();
    for (auto it = env.begin(); it != env.end(); ++it) t.env.insert(it.key(), fillIn(textOf(it.value()), ctx, dir, nullptr, &unknown));
    if (!o.value(QLatin1String("dependsOn")).isUndefined()) t.problem = QStringLiteral("it depends on other tasks, which Editori doesn't support");
    else if (t.command.isEmpty()) t.problem = QStringLiteral("it needs a VS Code extension");
    else if (!unknown.isEmpty()) t.problem = QStringLiteral("it uses %1, which can't be filled in now").arg(unknown.first());
    t.id = t.slot = QStringLiteral("vscode\n") + t.name + QLatin1Char('\n') + t.dir;
    out << t;
}

template<typename Read>
void readList(QVector<Task> &out, const QString &path, const QString &dir, const Context &ctx, QString *error, Read read)
{
    const QByteArray raw = readSmall(path);
    if (raw.trimmed().isEmpty()) return;
    const QByteArray plain = plainJson(raw);
    QJsonParseError e;
    const QJsonDocument doc = QJsonDocument::fromJson(plain, &e);
    if (e.error != QJsonParseError::NoError) {
        if (error && error->isEmpty())
            *error = QStringLiteral("%1, line %2: %3").arg(QDir(ctx.root).relativeFilePath(path)).arg(lineAt(plain, e.offset)).arg(e.errorString());
        return;
    }
    const QJsonArray list = doc.isArray() ? doc.array() : doc.object().value(QLatin1String("tasks")).toArray();
    for (const QJsonValue v : list) if (v.isObject()) read(out, dir, ctx, v.toObject());
}

void npm(QVector<Task> &out, const QDir &d)
{
    const QJsonObject o = QJsonDocument::fromJson(readSmall(d.filePath(QStringLiteral("package.json")))).object();
    const QJsonObject scripts = o.value(QLatin1String("scripts")).toObject();
    if (scripts.isEmpty()) return;
    const QString wanted = o.value(QLatin1String("packageManager")).toString().section(QLatin1Char('@'), 0, 0);
    QString pm = QStringLiteral("npm");
    if (QStringList{QStringLiteral("pnpm"), QStringLiteral("yarn"), QStringLiteral("bun")}.contains(wanted)) pm = wanted;
    else if (d.exists(QStringLiteral("pnpm-lock.yaml"))) pm = QStringLiteral("pnpm");
    else if (d.exists(QStringLiteral("yarn.lock"))) pm = QStringLiteral("yarn");
    else if (d.exists(QStringLiteral("bun.lock")) || d.exists(QStringLiteral("bun.lockb"))) pm = QStringLiteral("bun");
    for (auto it = scripts.begin(); it != scripts.end(); ++it) {
        const QString n = it.key();
        // "prebuild" runs by itself around "build"
        if ((n.startsWith(QLatin1String("pre")) && scripts.contains(n.mid(3))) || (n.startsWith(QLatin1String("post")) && scripts.contains(n.mid(4)))) continue;
        out << make(d.path(), pm, n, pm + QStringLiteral(" run ") + shellQuote(n));
    }
}

void makefile(QVector<Task> &out, const QDir &d)
{
    QByteArray text;
    for (const char *n : {"GNUmakefile", "makefile", "Makefile"}) {
        text = readSmall(d.filePath(QString::fromLatin1(n)));
        if (!text.isEmpty()) break;
    }
    if (text.isEmpty()) return;
    out << make(d.path(), QStringLiteral("make"), QStringLiteral("default"), QStringLiteral("make"));
    if (text.startsWith("# CMAKE generated file")) return;
    static const QRegularExpression rule(QStringLiteral("^([A-Za-z0-9_][^:=#\\t\\n$%]*):(?![=:]*=)"), QRegularExpression::MultilineOption);
    static const QRegularExpression simple(QStringLiteral("^[A-Za-z0-9_][A-Za-z0-9_-]*$"));
    QStringList seen;
    for (auto it = rule.globalMatch(QString::fromUtf8(text)); it.hasNext() && seen.size() < 40;)
        for (const QString &n : it.next().captured(1).split(QLatin1Char(' '), Qt::SkipEmptyParts))
            if (simple.match(n).hasMatch() && !seen.contains(n)) {
                seen << n;
                out << make(d.path(), QStringLiteral("make"), n, QStringLiteral("make ") + n);
            }
}

void just(QVector<Task> &out, const QDir &d)
{
    QByteArray text;
    for (const char *n : {"justfile", "Justfile", ".justfile"}) {
        text = readSmall(d.filePath(QString::fromLatin1(n)));
        if (!text.isEmpty()) break;
    }
    static const QRegularExpression recipe(QStringLiteral("^@?([A-Za-z][A-Za-z0-9_-]*)\\s*:(?!=)"), QRegularExpression::MultilineOption);
    int n = 0;
    for (auto it = recipe.globalMatch(QString::fromUtf8(text)); it.hasNext() && n < 40; ++n) {
        const QString name = it.next().captured(1);
        out << make(d.path(), QStringLiteral("just"), name, QStringLiteral("just ") + name);
    }
}

void cmake(QVector<Task> &out, const QDir &d)
{
    const QString text = QString::fromUtf8(readSmall(d.filePath(QStringLiteral("CMakeLists.txt"))));
    if (text.isEmpty()) return;
    QString build = QStringLiteral("build");
    bool ready = false;
    for (const char *n : {"build", "build-debug", "build-release", "cmake-build-debug", "cmake-build-release", "out/build", "_build"})
        if (d.exists(QString::fromLatin1(n) + QStringLiteral("/CMakeCache.txt"))) { build = QString::fromLatin1(n); ready = true; break; }
    const QString source = QStringLiteral("CMake");
    const QString configure = QStringLiteral("cmake -S . -B ") + build;
    const QString jobs = QString::number(qMax(1, QThread::idealThreadCount()));   // without a number, make starts everything at once
    const QString compile = (ready ? QString() : configure + QStringLiteral(" && "))
        + QStringLiteral("cmake --build %1 --parallel %2").arg(build, jobs);
    out << make(d.path(), source, QStringLiteral("build"), compile);
    if (text.contains(QLatin1String("enable_testing"), Qt::CaseInsensitive) || text.contains(QRegularExpression(QStringLiteral("include\\s*\\(\\s*CTest"))))
        out << make(d.path(), source, QStringLiteral("test"), compile + QStringLiteral(" && ctest --test-dir %1 --output-on-failure").arg(build));
    static const QRegularExpression comment(QStringLiteral("^\\s*#.*$"), QRegularExpression::MultilineOption);
    static const QRegularExpression exe(QStringLiteral("\\b(?:qt6?_)?add_executable\\s*\\(\\s*([A-Za-z0-9_.+-]+)([^)]*)\\)"),
                                        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression outDir(QStringLiteral("CMAKE_RUNTIME_OUTPUT_DIRECTORY\\s+\"?\\$\\{(?:CMAKE|PROJECT)_BINARY_DIR\\}(/[A-Za-z0-9_./-]+)?\"?\\s*\\)"));
    QString code = text;
    code.remove(comment);
    const QString sub = outDir.match(code).captured(1);
    int n = 0;
    for (auto it = exe.globalMatch(code); it.hasNext() && n < 8;) {
        const auto m = it.next();
        if (m.captured(2).contains(QLatin1String("IMPORTED")) || m.captured(2).contains(QLatin1String("ALIAS"))) continue;
        out << make(d.path(), source, QStringLiteral("run ") + m.captured(1), compile + QStringLiteral(" && ./%1%2/%3").arg(build, sub, m.captured(1)));
        ++n;
    }
    out << make(d.path(), source, QStringLiteral("configure"), configure);
}

void others(QVector<Task> &out, const QDir &d)
{
    const auto add = [&](const char *source, const char *name, const char *command) {
        out << make(d.path(), QString::fromLatin1(source), QString::fromLatin1(name), QString::fromLatin1(command));
    };
    if (d.exists(QStringLiteral("Cargo.toml"))) {
        const QByteArray toml = readSmall(d.filePath(QStringLiteral("Cargo.toml")));
        add("cargo", "build", "cargo build");
        if (d.exists(QStringLiteral("src/main.rs")) || toml.contains("[[bin]]")) add("cargo", "run", "cargo run");
        add("cargo", "test", "cargo test");
    }
    if (d.exists(QStringLiteral("go.mod"))) {
        add("go", "build", "go build ./...");
        if (d.exists(QStringLiteral("main.go"))) add("go", "run", "go run .");
        add("go", "test", "go test ./...");
    }
    if (d.exists(QStringLiteral("meson.build"))) {
        const bool ready = d.exists(QStringLiteral("build/build.ninja"));
        add("meson", "build", ready ? "meson compile -C build" : "meson setup build && meson compile -C build");
        add("meson", "test", ready ? "meson test -C build" : "meson setup build && meson test -C build");
    }
    if (d.exists(QStringLiteral("pytest.ini")) || readSmall(d.filePath(QStringLiteral("pyproject.toml"))).contains("[tool.pytest"))
        add("python", "tests", "python3 -m pytest");
}
}

QString shellQuote(const QString &s)
{
    static const QRegularExpression safe(QStringLiteral("^[A-Za-z0-9_@%+=:,./-]+\\z"));
    if (safe.match(s).hasMatch()) return s;
    QString q = s;
    q.replace(QLatin1Char('\''), QLatin1String("'\\''"));
    return QLatin1Char('\'') + q + QLatin1Char('\'');
}

QByteArray plainJson(const QByteArray &text)
{
    QByteArray out;
    out.reserve(text.size());
    int i = text.startsWith("\xef\xbb\xbf") ? 3 : 0;
    int comma = -1;   // a comma that may turn out to be the last one
    while (i < text.size()) {
        const char c = text.at(i);
        const char next = i + 1 < text.size() ? text.at(i + 1) : '\0';
        if (c == '/' && next == '/') { while (i < text.size() && text.at(i) != '\n') ++i; continue; }
        if (c == '/' && next == '*') {
            for (i += 2; i < text.size() && !(text.at(i) == '*' && i + 1 < text.size() && text.at(i + 1) == '/'); ++i)
                if (text.at(i) == '\n') out += '\n';
            i += 2;
            continue;
        }
        if (c == '"') {
            comma = -1;
            out += c;
            for (++i; i < text.size(); ++i) {
                out += text.at(i);
                if (text.at(i) == '\\' && i + 1 < text.size()) { out += text.at(++i); continue; }
                if (text.at(i) == '"') break;
            }
            ++i;
            continue;
        }
        if ((c == '}' || c == ']') && comma >= 0) out[comma] = ' ';
        if (c == ',') comma = out.size();
        else if (!isspace(static_cast<unsigned char>(c))) comma = -1;
        out += c;
        ++i;
    }
    return out;
}

QString fillIn(const QString &text, const Context &ctx, const QString &dir, QMap<QString, QString> *env, QStringList *unknown)
{
    const QFileInfo file(ctx.file);
    const auto value = [&](const QString &name, bool &known) -> QString {
        known = true;
        if (name == QLatin1String("workspaceFolder") || name == QLatin1String("workspaceRoot") || name == QLatin1String("cwd")) return dir;
        if (name == QLatin1String("workspaceFolderBasename")) return QFileInfo(dir).fileName();
        if (name == QLatin1String("pathSeparator") || name == QLatin1String("/")) return QStringLiteral("/");
        if (name == QLatin1String("userHome")) return QDir::homePath();
        if (name.startsWith(QLatin1String("env:"))) return qEnvironmentVariable(name.mid(4).toLocal8Bit().constData());
        if (!ctx.file.isEmpty()) {
            if (name == QLatin1String("file")) return ctx.file;
            if (name == QLatin1String("relativeFile")) return QDir(dir).relativeFilePath(ctx.file);
            if (name == QLatin1String("relativeFileDirname")) return QDir(dir).relativeFilePath(file.path());
            if (name == QLatin1String("fileBasename")) return file.fileName();
            if (name == QLatin1String("fileBasenameNoExtension")) return file.completeBaseName();
            if (name == QLatin1String("fileDirname")) return file.path();
            if (name == QLatin1String("fileExtname")) return file.suffix().isEmpty() ? QString() : QLatin1Char('.') + file.suffix();
            if (name == QLatin1String("lineNumber")) return QString::number(ctx.line);
        }
        known = false;
        return {};
    };
    static const QRegularExpression ours(QStringLiteral("^(file|relativeFile|relativeFileDirname|fileBasename|fileBasenameNoExtension|fileDirname|fileExtname|"
                                                       "lineNumber|columnNumber|selectedText|execPath|defaultBuildTask|(input|config|command|extension|workspaceFolder):.*)$"));
    QString out;
    // What we're inside of, innermost last: a quote, or a $(…), (…) or `…` where quoting starts afresh.
    QVector<QChar> in;
    const auto inside = [&](char c) { return !in.isEmpty() && in.last() == QLatin1Char(c); };
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (c == QLatin1Char('$') && i + 1 < text.size() && text.at(i + 1) == QLatin1Char('{')) {
            const int end = text.indexOf(QLatin1Char('}'), i);
            const QString name = end > 0 ? text.mid(i + 2, end - i - 2) : QString();
            bool known = false;
            const QString v = value(name, known);
            if (known) {
                i = end;
                if (!env) { out += v; continue; }
                QString var = QStringLiteral("EDITORI_") + name;
                var.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_]")), QStringLiteral("_"));
                env->insert(var, v);
                var = QStringLiteral("${") + var + QLatin1Char('}');
                if (inside('"')) out += var;
                else if (inside('\'')) out += QStringLiteral("'\"") + var + QStringLiteral("\"'");
                else out += QLatin1Char('"') + var + QLatin1Char('"');
                continue;
            }
            // ${NAME:-x} and other things of the shell's stay
            if (end > 0 && unknown && ours.match(name).hasMatch()) *unknown << text.mid(i, end - i + 1);
        }
        out += c;
        if (!env) continue;
        if (inside('\'')) { if (c == QLatin1Char('\'')) in.removeLast(); continue; }
        if (c == QLatin1Char('\\') && i + 1 < text.size()) { out += text.at(++i); continue; }
        if (c == QLatin1Char('"')) { if (inside('"')) in.removeLast(); else in << c; }
        else if (c == QLatin1Char('`')) { if (inside('`')) in.removeLast(); else in << c; }
        else if (c == QLatin1Char('\'')) { if (!inside('"')) in << c; }
        else if (c == QLatin1Char('(')) { if (!inside('"') || text.at(qMax(0, i - 1)) == QLatin1Char('$')) in << c; }
        else if (c == QLatin1Char(')') && inside('(')) in.removeLast();
    }
    return out;
}

void tellApart(QVector<Task> &tasks)
{
    QHash<QString, int> seen;
    for (const Task &t : std::as_const(tasks)) ++seen[t.id];
    for (Task &t : tasks) if (seen.value(t.id) > 1) t.id += QLatin1Char('\n') + t.command;
    seen.clear();
    for (Task &t : tasks) {
        const int n = ++seen[t.id];
        if (n > 1) t.id += QStringLiteral("\n#%1").arg(n);
        t.slot = t.id;
    }
}

QVector<Task> find(const QString &dir, const Context &ctx, QString *error)
{
    QVector<Task> out;
    const QDir d(dir);
    readList(out, d.filePath(QStringLiteral(".editori/tasks.json")), dir, ctx, error, readOwn);
    readList(out, d.filePath(QStringLiteral(".vscode/tasks.json")), dir, ctx, error, readVsCode);
    npm(out, d);
    cmake(out, d);
    makefile(out, d);
    just(out, d);
    others(out, d);
    tellApart(out);
    return out;
}

Task forFile(const Context &ctx)
{
    if (ctx.file.isEmpty()) return {};
    static const QMap<QString, QString> with = {
        {QStringLiteral("py"), QStringLiteral("python3")}, {QStringLiteral("sh"), QStringLiteral("bash")},
        {QStringLiteral("bash"), QStringLiteral("bash")}, {QStringLiteral("zsh"), QStringLiteral("zsh")},
        {QStringLiteral("fish"), QStringLiteral("fish")}, {QStringLiteral("js"), QStringLiteral("node")},
        {QStringLiteral("mjs"), QStringLiteral("node")}, {QStringLiteral("cjs"), QStringLiteral("node")},
        {QStringLiteral("lua"), QStringLiteral("lua")}, {QStringLiteral("rb"), QStringLiteral("ruby")},
        {QStringLiteral("pl"), QStringLiteral("perl")}, {QStringLiteral("php"), QStringLiteral("php")},
        {QStringLiteral("go"), QStringLiteral("go run")},
    };
    const QFileInfo fi(ctx.file);
    const QString program = with.value(fi.suffix().toLower());
    if (program.isEmpty()) return {};
    Task t;
    t.id = t.slot = QStringLiteral("file\n") + ctx.file;
    t.name = QStringLiteral("Run ") + fi.fileName();
    t.command = t.shown = program + QLatin1Char(' ') + shellQuote(ctx.file);
    t.dir = ctx.root.isEmpty() || !ctx.file.startsWith(ctx.root + QLatin1Char('/')) ? fi.path() : ctx.root;
    return t;
}
}
