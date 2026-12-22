#include "snippets.h"
#include "document.h"
#include "highlighter.h"
#include "lsptypes.h"
#include "openfile.h"
#include "tasks.h"
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

QString Snippets::userDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/Editori/snippets");
}

QStringList Snippets::languagesOf(const OpenFile *f)
{
    QStringList l;
    const QString id = Lsp::languageIdForPath(f->isUntitled() ? QString() : f->path());
    if (!id.isEmpty()) l << id;
    static const QHash<QString, QString> names = {{"c++", "cpp"}, {"bash", "shellscript"}, {"zsh", "shellscript"}, {"c#", "csharp"},
                                                  {"typescript react (tsx)", "typescriptreact"}, {"javascript react (jsx)", "javascriptreact"}};
    const QString shown = f->languageName().toLower();
    for (const QString &n : {names.value(shown), shown}) if (!n.isEmpty() && !l.contains(n)) l << n;
    if (l.contains(QStringLiteral("javascriptreact"))) l << QStringLiteral("javascript");
    if (l.contains(QStringLiteral("typescriptreact"))) l << QStringLiteral("typescript");
    for (QString &n : l) n.replace(QLatin1Char('/'), QLatin1Char('-'));   // they are file names too
    return l;
}

const Snippets::Loaded &Snippets::load(const QString &path)
{
    Loaded &l = m_files[path];
    const QFileInfo fi(path);
    if (l.size == fi.size() && l.time == fi.lastModified()) return l;
    l = {fi.lastModified(), fi.size(), {}};
    QFile f(path);
    if (!fi.isFile() || fi.size() > 4 * 1024 * 1024 || !f.open(QIODevice::ReadOnly)) return l;
    const QByteArray plain = Tasks::plainJson(f.readAll());
    if (plain.trimmed().isEmpty()) return l;
    QJsonParseError e;
    const QJsonObject o = QJsonDocument::fromJson(plain, &e).object();
    if (e.error != QJsonParseError::NoError) {
        emit failed(tr("Snippets in %1 can't be used, line %2: %3").arg(fi.fileName()).arg(plain.left(e.offset).count('\n') + 1).arg(e.errorString()));
        return l;
    }
    const auto lines = [](const QJsonValue &v) {
        if (!v.isArray()) return v.toString();
        QStringList s;
        for (const QJsonValue x : v.toArray()) s << x.toString();
        return s.join(QLatin1Char('\n'));
    };
    for (auto it = o.begin(); it != o.end(); ++it) {
        const QJsonObject s = it.value().toObject();
        const QString body = lines(s.value(QLatin1String("body")));
        if (body.isEmpty()) continue;
        QStringList scope;
        for (const QString &x : s.value(QLatin1String("scope")).toString().split(QLatin1Char(','), Qt::SkipEmptyParts)) scope << x.trimmed().toLower();
        const QJsonValue p = s.value(QLatin1String("prefix"));
        QStringList prefixes;
        if (p.isArray()) { for (const QJsonValue x : p.toArray()) prefixes << x.toString(); }
        else prefixes << p.toString();
        QString detail = lines(s.value(QLatin1String("description"))).simplified();
        if (detail.isEmpty()) detail = it.key();
        for (const QString &x : std::as_const(prefixes)) l.entries.append({scope, Entry{x.trimmed(), it.key(), body, detail}});
    }
    return l;
}

QVector<Snippets::Entry> Snippets::forFile(const OpenFile *f)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_checked == 0 || now - m_checked > 1500 || now < m_checked) {   // asked with every key typed
        m_checked = now;
        m_paths.clear();
        QStringList dirs;
        if (!m_root.isEmpty()) dirs << m_root + QStringLiteral("/.editori/snippets") << m_root + QStringLiteral("/.vscode");
        dirs << userDir() << QStringLiteral(":/data/snippets");
        for (const QString &dir : std::as_const(dirs)) {
            const bool vscode = dir.endsWith(QLatin1String("/.vscode"));   // other .json files there are something else
            const QStringList names = QDir(dir).entryList(vscode ? QStringList{QStringLiteral("*.code-snippets")}
                : QStringList{QStringLiteral("*.json"), QStringLiteral("*.code-snippets")}, QDir::Files, QDir::Name);
            for (const QString &n : names) m_paths << dir + QLatin1Char('/') + n;
        }
        for (const QString &p : std::as_const(m_paths)) if (!p.startsWith(QLatin1Char(':'))) load(p);
    }
    const QStringList langs = languagesOf(f);
    QVector<Entry> out;
    QStringList seen;
    for (const QString &path : std::as_const(m_paths)) {
        const QFileInfo fi(path);
        const bool global = fi.suffix() == QLatin1String("code-snippets");
        if (!global && !langs.contains(fi.completeBaseName().toLower())) continue;
        for (const auto &e : load(path).entries) {
            if (!e.first.isEmpty() && std::none_of(langs.cbegin(), langs.cend(), [&](const QString &x) { return e.first.contains(x); })) continue;
            // One of the user's own replaces a built-in one with the same prefix.
            if (path.startsWith(QLatin1Char(':')) && seen.contains(e.second.prefix)) continue;
            out << e.second;
            out.last().builtIn = path.startsWith(QLatin1Char(':'));
            if (!path.startsWith(QLatin1Char(':'))) seen << e.second.prefix;
        }
    }
    return out;
}

QHash<QString, QString> Snippets::variables(const OpenFile *f, const QString &root)
{
    const QFileInfo fi(f->path());
    const QDateTime now = QDateTime::currentDateTime();
    const Cursor &c = f->doc()->primary();
    const auto word = f->doc()->wordRange(c.pos.line, c.pos.col);
    const QLocale en = QLocale::c();
    const QString marker = f->hl()->lineCommentMarker();
    return {
        {"TM_SELECTED_TEXT", f->doc()->buffer().text(c.start(), c.end())}, {"SELECTION", f->doc()->buffer().text(c.start(), c.end())},
        {"TM_CURRENT_LINE", f->doc()->line(c.pos.line)}, {"TM_CURRENT_WORD", f->doc()->line(c.pos.line).mid(word.first, word.second - word.first).trimmed()},
        {"TM_LINE_INDEX", QString::number(c.pos.line)}, {"TM_LINE_NUMBER", QString::number(c.pos.line + 1)},
        {"TM_FILENAME", f->name()}, {"TM_FILENAME_BASE", QFileInfo(f->name()).completeBaseName()},
        {"TM_DIRECTORY", f->isUntitled() ? QString() : fi.path()}, {"TM_FILEPATH", f->path()},
        {"RELATIVE_FILEPATH", root.isEmpty() || f->isUntitled() ? f->path() : QDir(root).relativeFilePath(f->path())},
        {"WORKSPACE_FOLDER", root}, {"WORKSPACE_NAME", QFileInfo(root).fileName()},
        {"CLIPBOARD", QGuiApplication::clipboard()->text()},
        {"CURRENT_YEAR", now.toString("yyyy")}, {"CURRENT_YEAR_SHORT", now.toString("yy")}, {"CURRENT_MONTH", now.toString("MM")},
        {"CURRENT_MONTH_NAME", en.monthName(now.date().month())}, {"CURRENT_MONTH_NAME_SHORT", en.monthName(now.date().month(), QLocale::ShortFormat)},
        {"CURRENT_DATE", now.toString("dd")}, {"CURRENT_DAY_NAME", en.dayName(now.date().dayOfWeek())},
        {"CURRENT_DAY_NAME_SHORT", en.dayName(now.date().dayOfWeek(), QLocale::ShortFormat)},
        {"CURRENT_HOUR", now.toString("HH")}, {"CURRENT_MINUTE", now.toString("mm")}, {"CURRENT_SECOND", now.toString("ss")},
        {"CURRENT_SECONDS_UNIX", QString::number(now.toSecsSinceEpoch())},
        {"LINE_COMMENT", marker},
    };
}

QString Snippets::escaped(const QString &text)
{
    QString s = text;
    return s.replace(QLatin1Char('\\'), QLatin1String("\\\\")).replace(QLatin1Char('$'), QLatin1String("\\$"));
}

QString Snippets::add(const QString &path, const QString &name, const QString &prefix, const QString &body)
{
    QByteArray text = "{\n}\n";
    QFile f(path);
    if (f.exists()) {
        if (!f.open(QIODevice::ReadOnly)) return tr("Couldn't read %1.").arg(path);
        const QByteArray had = f.readAll();
        f.close();
        if (!had.trimmed().isEmpty()) text = had;
    }
    const QByteArray plain = Tasks::plainJson(text);
    const QJsonDocument doc = QJsonDocument::fromJson(plain);
    if (!plain.trimmed().isEmpty() && !doc.isObject()) return tr("%1 has a mistake in it. Fix that first.").arg(QFileInfo(path).fileName());
    QString key = name;
    for (int n = 2; doc.object().contains(key); ++n) key = name + QStringLiteral(" %1").arg(n);

    // The closing brace of the whole thing, and whether anything stands before it.
    int close = -1;
    bool any = false, comma = false;
    int depth = 0;
    int lastEnd = 0;   // after the last character that isn't space or comment
    for (int i = 0; i < text.size(); ++i) {
        const char c = text.at(i);
        const char next = i + 1 < text.size() ? text.at(i + 1) : '\0';
        if (c == '/' && next == '/') { while (i < text.size() && text.at(i) != '\n') ++i; continue; }
        if (c == '/' && next == '*') { const int e = text.indexOf("*/", i + 2); i = e < 0 ? text.size() : e + 1; continue; }
        if (c == '"') {
            for (++i; i < text.size() && text.at(i) != '"'; ++i) if (text.at(i) == '\\') ++i;
            any = true; comma = false; lastEnd = i + 1;
            continue;
        }
        if (isspace(static_cast<unsigned char>(c))) continue;
        if ((c == '}' || c == ']') && --depth == 0) { close = i; break; }
        if (c == '{' || c == '[') { if (depth++ > 0) any = true; else { lastEnd = i + 1; continue; } }
        comma = c == ',';
        if (!comma) any = true;
        lastEnd = i + 1;
    }
    if (close < 0) return tr("%1 has a mistake in it. Fix that first.").arg(QFileInfo(path).fileName());

    const auto quoted = [](const QString &s) {
        const QByteArray a = QJsonDocument(QJsonArray{s}).toJson(QJsonDocument::Compact);
        return a.mid(1, a.size() - 2);
    };
    QByteArrayList lines;
    for (const QString &l : body.split(QLatin1Char('\n'))) lines << "\t\t\t" + quoted(l);
    const QByteArray entry = "\n\t" + quoted(key) + ": {\n\t\t\"prefix\": " + quoted(prefix) + ",\n\t\t\"body\": [\n" + lines.join(",\n") + "\n\t\t]\n\t}";
    // Before the brace, keeping comments that end the file; the comma goes right after the entry it follows.
    QByteArray out = text.left(lastEnd) + (any && !comma ? "," : "") + text.mid(lastEnd, close - lastEnd);
    while (!out.isEmpty() && isspace(static_cast<unsigned char>(out.back()))) out.chop(1);
    out += entry + "\n" + text.mid(close);
    if (!QJsonDocument::fromJson(Tasks::plainJson(out)).isObject()) return tr("Couldn't add to %1.").arg(QFileInfo(path).fileName());
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile o(path);
    if (!o.open(QIODevice::WriteOnly) || o.write(out) != out.size() || !o.commit()) return tr("Couldn't save %1: %2").arg(path, o.errorString());
    return {};
}

#include "moc_snippets.cpp"
