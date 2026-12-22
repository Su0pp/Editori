// The part of LanguageService that changes files on a server's advice: quick fixes,
// whole-file actions, commands, and applying edits that span files.
#include "languageservice.h"
#include "document.h"
#include "lspclient.h"
#include "openfile.h"
#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <memory>

static QLatin1String L(const char *s) { return QLatin1String(s); }
static constexpr int kMaxFixes = 60;
static constexpr int kCommandGraceMs = 2000;

// Commands the server doesn't list are ones its own editor extension would carry out.
// Pyright is the exception: it runs its commands but doesn't list them.
bool LanguageService::canRun(const LspClient *c, const QString &command)
{
    return command.startsWith(L("pyright."))
           || c->capabilities().value(L("executeCommandProvider"))[L("commands")].toArray().contains(command);
}

LanguageService::Basis LanguageService::basisFor(const QString &server)
{
    Basis b{server, {}, m_stamps};
    for (auto it = m_docs.cbegin(); it != m_docs.cend(); ++it)
        if (it->open && it->server == server) b.versions.insert(it->path, it->version);
    return b;
}

QString LanguageService::applyWorkspaceEdit(const QVector<Lsp::FileEdits> &files, const Basis &basis, const QString &oldName)
{
    struct Target { OpenFile *file; std::unique_ptr<OpenFile> owned; QVector<Lsp::Edit> edits; };
    std::vector<Target> targets;
    const bool renaming = !oldName.isEmpty();
    // Check everything before changing anything, so the work is never left half done.
    for (const Lsp::FileEdits &fe : files) {
        const QString path = localPath(fe.path);
        Target t{openFileFor(path), nullptr, fe.edits};
        bool tracked = false;   // the server has been following this very text
        if (t.file) {
            flush(t.file);
            const Doc d = m_docs.value(t.file);
            tracked = d.open && d.server == basis.server && basis.versions.contains(d.path);
            if (tracked && basis.versions.value(d.path) != d.version)
                return tr("%1 changed while the server was working.").arg(t.file->name());
        } else {
            // The answer was about the text in a tab that has since been closed, not the file on disk.
            for (auto it = basis.versions.cbegin(); it != basis.versions.cend(); ++it)
                if (it.key() == path || realPath(it.key()) == realPath(path)) return tr("%1 was closed while the server was working.").arg(QFileInfo(path).fileName());
            const QString real = QFileInfo(path).canonicalFilePath();
            if (!(real.isEmpty() ? path : real).startsWith(m_realRoot + QLatin1Char('/')))
                return tr("it would change %1, which is outside this folder.").arg(path);
            t.owned = std::make_unique<OpenFile>();
            QString error;
            if (!t.owned->load(path, &error)) return error;
            t.file = t.owned.get();
        }
        // The server answers for files it isn't following from its own copy, which may be old.
        bool current = tracked;
        if (!current && renaming) current = Lsp::replacesOnly(t.file->doc()->buffer(), t.edits, oldName);
        else if (!current && !t.file->isModified()) {
            const QFileInfo fi(path);
            const auto seen = basis.stamps.value(QDir(m_root).relativeFilePath(path), {-1, -1});
            current = seen == qMakePair(fi.lastModified().toMSecsSinceEpoch(), fi.size());
        }
        if (!current) return tr("the server's copy of %1 seems out of date. Open that file and try again.").arg(t.file->name());
        if (!Lsp::normalizeEdits(t.file->doc()->buffer(), t.edits))
            return tr("the server sent overlapping changes for %1.").arg(t.file->name());
        targets.push_back(std::move(t));
    }
    int open = 0;
    QStringList failed;
    bool written = false;
    for (Target &t : targets) {
        Lsp::applyEdits(t.file->doc(), Lsp::refined(t.file->doc()->buffer(), t.edits));
        if (!t.owned) { ++open; continue; }
        QString error;
        if (!t.file->save(&error)) failed << t.file->name();
        else { written = true; noteWritten(t.file->path()); }
    }
    if (written) checkFiles();
    if (!failed.isEmpty())
        emit notice((renaming ? tr("Renamed, but these files couldn't be saved: %1") : tr("Done, but these files couldn't be saved: %1")).arg(failed.join(L(", "))));
    else if (targets.size() > 1) {
        const QString did = (renaming ? tr("Renamed in %1 files.") : tr("Changed %1 files.")).arg(targets.size());
        emit notice(open ? did + tr(" The open ones aren't saved yet.") : did);
    }
    return {};
}

// ---------- asking ----------

QVariantList LanguageService::fixes() const
{
    QVariantList out;
    for (const Fix &f : m_fixes.items)
        out << QVariantMap{{L("title"), f.title}, {L("preferred"), f.preferred},
                           {L("kind"), f.kind.startsWith(L("refactor")) ? L("refactor") : f.kind.startsWith(L("source")) ? L("source") : L("fix")}};
    return out;
}

QObject *LanguageService::fixFile() const { return m_fixes.file; }
QObject *LanguageService::bulbFile() const { return m_bulbFile; }

bool LanguageService::canFix(QObject *obj) const
{
    LspClient *c = clientFor(qobject_cast<OpenFile *>(obj));
    return c && c->provides("codeActionProvider");
}

QPair<TextPos, TextPos> LanguageService::fixRange(OpenFile *f) const
{
    const Cursor c = f->doc()->primary();
    if (c.hasSelection()) return {c.start(), c.end()};
    if (!f->diagnostics()->at(c.pos).isEmpty()) return {c.pos, c.pos};
    const Diagnostic *near = nullptr;
    auto distance = [&](const Diagnostic &d) { return qMin(qAbs(d.a.col - c.pos.col), d.b.line == d.a.line ? qAbs(d.b.col - c.pos.col) : INT_MAX); };
    for (const Diagnostic &d : f->diagnostics()->items())
        if (d.a.line == c.pos.line && (!near || distance(d) < distance(*near))) near = &d;
    return near ? qMakePair(near->a, near->b) : qMakePair(c.pos, c.pos);
}

int LanguageService::askForFixes(OpenFile *f, TextPos a, TextPos b, const QString &only, bool automatic, FixAnswer done)
{
    LspClient *c = clientFor(f);
    const auto files = m_docs.keys();
    for (OpenFile *o : files) flush(o);
    QJsonArray problems;
    for (const Diagnostic &d : f->diagnostics()->items()) {
        if ((d.b < a || b < d.a) && d.a.line != a.line) continue;
        QJsonObject raw = d.raw;
        raw.insert(L("range"), Lsp::range(d.a, d.b));   // it may have moved since
        problems.append(raw);
    }
    QJsonObject context{{L("diagnostics"), problems}, {L("triggerKind"), automatic ? 2 : 1}};
    if (!only.isEmpty()) context.insert(L("only"), QJsonArray{only});
    FixSet set{f, basisFor(m_docs[f].server), f->doc()->primary().pos, {}};
    QPointer<LspClient> client(c);
    return c->request(L("textDocument/codeAction"),
        QJsonObject{{L("textDocument"), docId(f)}, {L("range"), Lsp::range(a, b)}, {L("context"), context}},
        [set, client, done](const QJsonValue &r, const QString &err) mutable {
            for (const QJsonValue &v : r.toArray()) {
                const QJsonObject o = v.toObject();
                const Fix fix{o.value(L("title")).toString().section(QLatin1Char('\n'), 0, 0), o.value(L("kind")).toString(), o.value(L("isPreferred")).toBool(), o};
                if (fix.title.isEmpty() || o.contains(L("disabled"))) continue;
                const QJsonValue command = o.value(L("command"));
                const QString name = command.isString() ? command.toString() : command[L("command")].toString();
                if (!name.isEmpty() && !o.contains(L("edit")) && client && !canRun(client, name)) continue;
                set.items << fix;
            }
            auto rank = [](const Fix &x) {
                return x.kind.startsWith(L("refactor")) ? 3 : x.kind.startsWith(L("source")) ? 4 : x.preferred ? 0 : x.kind.startsWith(L("quickfix")) ? 1 : 2;
            };
            std::stable_sort(set.items.begin(), set.items.end(), [&](const Fix &x, const Fix &y) { return rank(x) < rank(y); });
            if (set.items.size() > kMaxFixes) set.items.resize(kMaxFixes);
            done(set, err);
        });
}

void LanguageService::requestFixes(QObject *obj)
{
    auto *f = qobject_cast<OpenFile *>(obj);
    LspClient *c = clientOrNotice(f, "codeActionProvider", tr("suggest fixes"));
    if (!c) return;
    dismissCompletion();
    closeFixes();
    const auto range = fixRange(f);
    m_fixClient = c;
    m_fixId = askForFixes(f, range.first, range.second, {}, false, [this](const FixSet &set, const QString &err) {
        m_fixClient = nullptr;
        if (!set.file || !m_docs.contains(set.file)) return;
        flush(set.file);
        if (set.basis.versions.value(m_docs[set.file].path) != m_docs[set.file].version || set.file->doc()->primary().pos != set.at) return;
        if (!err.isEmpty()) { emit notice(err); return; }
        if (set.items.isEmpty()) { emit notice(tr("No fixes available here.")); return; }
        m_fixes = set;
        emit fixesChanged();
    });
}

void LanguageService::fixesAt(QObject *obj, int line, int col)
{
    auto *f = qobject_cast<OpenFile *>(obj);
    if (!f) return;
    f->doc()->setCursor({line, col});
    requestFixes(f);
}

void LanguageService::closeFixes()
{
    if (m_fixClient) m_fixClient->cancel(m_fixId);
    m_fixClient = nullptr;
    if (m_fixes.items.isEmpty()) return;
    m_fixes = {};
    emit fixesChanged();
}

void LanguageService::lookForBulb()
{
    OpenFile *f = m_activeFile;
    if (m_bulbClient) m_bulbClient->cancel(m_bulbId);
    m_bulbClient = nullptr;
    const int line = f ? f->doc()->primary().pos.line : -1;
    if (!f || !canFix(f) || f->doc()->cursors().size() > 1 || !f->diagnostics()->severityOnLine(line)) { setBulb(nullptr, -1); return; }
    const auto range = fixRange(f);
    m_bulbClient = clientFor(f);
    m_bulbId = askForFixes(f, range.first, range.second, {}, true, [this, line](const FixSet &set, const QString &) {
        m_bulbClient = nullptr;
        if (!set.file || set.file != m_activeFile || set.file->doc()->primary().pos.line != line) return;
        const bool any = std::any_of(set.items.begin(), set.items.end(), [](const Fix &x) {
            return x.kind.startsWith(L("quickfix"));
        });
        setBulb(any ? set.file.data() : nullptr, any ? line : -1);
    });
}

void LanguageService::setBulb(OpenFile *f, int line)
{
    if (m_bulbFile == f && m_bulbLine == line) return;
    m_bulbFile = f;
    m_bulbLine = line;
    emit bulbChanged();
}

// ---------- applying ----------

void LanguageService::applyFix(int row)
{
    const FixSet set = m_fixes;
    closeFixes();
    if (row >= 0 && row < set.items.size() && set.file) runFix(set, set.items.at(row));
}

void LanguageService::sourceAction(QObject *obj, const QString &kind)
{
    auto *f = qobject_cast<OpenFile *>(obj);
    const bool imports = kind == L("source.organizeImports");
    if (!clientOrNotice(f, "codeActionProvider", imports ? tr("organize imports") : tr("fix whole files"))) return;
    const int last = f->doc()->lineCount() - 1;
    const int gen = m_generation;
    askForFixes(f, {0, 0}, {last, int(f->doc()->line(last).size())}, kind, false, [this, imports, kind, gen](const FixSet &set, const QString &err) {
        if (gen != m_generation || !set.file) return;
        if (!err.isEmpty()) { emit notice(err); return; }
        for (const Fix &x : set.items) if (x.kind.startsWith(kind)) { runFix(set, x); return; }
        LspClient *c = m_servers.value(set.basis.server).client;
        if (!c) return;
        const Lsp::ServerSpec spec = m_servers.value(set.basis.server).spec;
        if (imports && spec.name == L("pyright")) {   // says it can, but only through this command
            runCommand(set.basis, L("pyright.organizeimports"), QJsonArray{docId(set.file).value(L("uri"))});
            return;
        }
        emit notice((imports ? tr("%1 has no import changes to offer here.") : tr("%1 has nothing to fix automatically here.")).arg(spec.name));
    });
}

void LanguageService::runFix(const FixSet &set, Fix fix)
{
    LspClient *c = m_servers.value(set.basis.server).client;
    if (!c || !c->isReady()) return;
    const QJsonObject action = fix.raw;
    const bool plainCommand = action.value(L("command")).isString();
    if (plainCommand || action.contains(L("edit")) || !c->capabilities().value(L("codeActionProvider"))[L("resolveProvider")].toBool()) {
        finishFix(set.basis, action);
        return;
    }
    const int gen = m_generation;
    c->request(L("codeAction/resolve"), action, [this, set, action, gen](const QJsonValue &r, const QString &err) {
        if (gen != m_generation || !set.file) return;
        // Some servers can't resolve an action that only runs a command; it's complete as it is.
        if (!err.isEmpty() && !action.contains(L("command"))) { emit notice(tr("Couldn't do that: %1").arg(err)); return; }
        finishFix(set.basis, r.isObject() ? r.toObject() : action);
    });
}

void LanguageService::finishFix(const Basis &basis, const QJsonObject &action)
{
    const QJsonValue edit = action.value(L("edit"));
    bool changed = false;
    if (edit.isObject()) {
        bool ok = true;
        const auto edits = Lsp::parseWorkspaceEdit(edit, &ok);
        const QString why = ok ? applyWorkspaceEdit(edits, basis, {}) : tr("the server asked for a change Editori doesn't support.");
        if (!why.isEmpty()) { emit notice(tr("Nothing changed: %1").arg(why)); return; }
        changed = !edits.isEmpty();
    }
    // Either the action is a command itself, or it has one to run after its edit.
    const QJsonValue v = action.value(L("command"));
    const QJsonObject command = v.isString() ? action : v.toObject();
    const QString name = command.value(L("command")).toString();
    LspClient *c = m_servers.value(basis.server).client;
    if (name.isEmpty()) {
        if (!changed) emit notice(tr("The server had nothing to change."));
        return;
    }
    if (c && canRun(c, name)) runCommand(edit.isObject() ? basisFor(basis.server) : basis, name, command.value(L("arguments")));
}

void LanguageService::runCommand(const Basis &basis, const QString &name, const QJsonValue &arguments)
{
    LspClient *c = m_servers.value(basis.server).client;
    if (!c || !c->isReady()) return;
    const auto files = m_docs.keys();
    for (OpenFile *f : files) flush(f);
    Command &cmd = m_commands[basis.server];
    cmd.basis = basis;
    ++cmd.running;
    const int gen = m_generation;
    const QString server = basis.server;
    QJsonObject params{{L("command"), name}};
    if (arguments.isArray()) params.insert(L("arguments"), arguments);
    c->request(L("workspace/executeCommand"), params, [this, gen, server](const QJsonValue &, const QString &err) {
        if (gen != m_generation) return;
        const auto it = m_commands.find(server);
        if (it != m_commands.end()) { it->running = qMax(0, it->running - 1); it->ended.start(); }
        if (!err.isEmpty()) emit notice(tr("Couldn't do that: %1").arg(err));
    });
}

QString LanguageService::serverEdit(const QString &server, const QJsonValue &params)
{
    // Only as part of something the user just asked for: a server doesn't get to change files by itself.
    const Command cmd = m_commands.value(server);
    if (cmd.running == 0 && (!cmd.ended.isValid() || cmd.ended.elapsed() >= kCommandGraceMs)) return tr("Not asked for");
    bool ok = true;
    const auto edits = Lsp::parseWorkspaceEdit(params[L("edit")], &ok);
    const QString why = ok ? applyWorkspaceEdit(edits, cmd.basis, {}) : tr("the server asked for a change Editori doesn't support.");
    if (!why.isEmpty()) { emit notice(tr("Nothing changed: %1").arg(why)); return why; }
    const auto files = m_docs.keys();
    for (OpenFile *f : files) flush(f);
    m_commands[server].basis = basisFor(server);   // the command may send more, based on this
    return {};
}
