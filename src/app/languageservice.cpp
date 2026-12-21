#include "languageservice.h"
#include "tokyotheme.h"
#include "completionmodel.h"
#include "document.h"
#include "fileindex.h"
#include "lspclient.h"
#include "openfile.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QThreadPool>
#include <algorithm>
#include <memory>

static QLatin1String L(const char *s) { return QLatin1String(s); }
static constexpr int kMaxChars = 4 * 1024 * 1024;   // bigger files aren't sent to a server
static constexpr int kMaxCrashes = 3;
static constexpr qint64 kHealthyMs = 3 * 60 * 1000;   // running this long forgives earlier crashes

static QString canonical(const QString &path)
{
    const QString c = QFileInfo(path).canonicalFilePath();
    return c.isEmpty() ? path : c;
}

LanguageService::LanguageService(std::function<QVector<OpenFile *>()> openFiles, QObject *parent)
    : QObject(parent), m_openFiles(std::move(openFiles)), m_completion(new CompletionModel(this))
{
    m_flushTimer.setSingleShot(true);
    m_flushTimer.setInterval(200);
    connect(&m_flushTimer, &QTimer::timeout, this, [this] {
        const auto files = m_docs.keys();
        for (OpenFile *f : files) flush(f);
    });
    m_problemTimer.setSingleShot(true);
    m_problemTimer.setInterval(80);
    connect(&m_problemTimer, &QTimer::timeout, this, [this] {
        m_errors = m_warnings = 0;
        for (const auto &list : std::as_const(m_diags))
            for (const Diagnostic &d : list) {
                m_errors += d.severity == Diagnostic::Error;
                m_warnings += d.severity == Diagnostic::Warning;
            }
        emit problemsChanged();
    });
    m_signatureTimer.setSingleShot(true);
    m_signatureTimer.setInterval(60);
    connect(&m_signatureTimer, &QTimer::timeout, this, [this] { if (m_signatureFile) requestSignature(m_signatureFile); });
}

LanguageService::~LanguageService()
{
    for (Server &s : m_servers) {
        if (!s.client) continue;
        s.client->disconnect(this);
        delete s.client;
    }
}

QObject *LanguageService::completionObject() const { return m_completion; }
QObject *LanguageService::signatureFile() const { return m_signatureFile; }
void LanguageService::bumpStatus() { ++m_revision; emit statusChanged(); }

// ---------- servers ----------

void LanguageService::setRoot(const QString &path)
{
    ++m_generation;
    m_root = path;
    m_realRoot = canonical(path);
    m_haveStamps = false;
    m_stamps.clear();
    m_realPaths.clear();
    dismissCompletion();
    closeSignature();
    for (Server &s : m_servers) if (s.client) s.client->stop();
    m_servers.clear();
    m_diags.clear();
    m_diagOwner.clear();
    m_problemTimer.start();
    const auto files = m_docs.keys();
    for (OpenFile *f : files) {
        f->diagnostics()->set({});
        f->doc()->disconnect(this);
        f->disconnect(this);
    }
    m_docs.clear();
    if (!path.isEmpty()) checkFiles();   // what later scans are compared with
    for (OpenFile *f : m_openFiles()) attach(f);
    bumpStatus();
}

void LanguageService::setEnabled(bool on)
{
    if (on == m_enabled) return;
    m_enabled = on;
    setRoot(m_root);
}

void LanguageService::attach(OpenFile *f)
{
    if (!m_enabled || !f || f->isDiff() || f->isImage() || f->isUntitled() || m_root.isEmpty()) return;
    if (m_docs.contains(f)) detach(f);
    Doc d;
    d.path = f->path();
    QVector<Lsp::ServerSpec> specs;
    const QString suffix = QFileInfo(d.path).suffix();
    if (m_overrides.contains(suffix)) { d.languageId = suffix; specs = {m_overrides.value(suffix)}; }
    else { d.languageId = Lsp::languageIdForPath(d.path); specs = Lsp::serversFor(d.languageId); }
    if (specs.isEmpty()) return;

    // The program has to be installed: one lying in the opened folder is never run.
    for (const Lsp::ServerSpec &s : std::as_const(specs)) {
        QString exe = QStandardPaths::findExecutable(s.command.first());
        // Started from a launcher, PATH often lacks the places language tools install to.
        if (exe.isEmpty()) exe = QStandardPaths::findExecutable(s.command.first(), {QDir::homePath() + L("/.local/bin"),
                                     QDir::homePath() + L("/.cargo/bin"), QDir::homePath() + L("/go/bin"), QDir::homePath() + L("/.npm-global/bin")});
        if (exe.isEmpty()) continue;
        d.server = s.command.first();
        if (!m_servers.contains(d.server)) {
            Server srv;
            srv.spec = s;
            srv.spec.command[0] = exe;
            m_servers.insert(d.server, srv);
        }
        break;
    }
    if (d.server.isEmpty()) d.missing = specs.first().name;
    m_docs.insert(f, d);

    connect(f->doc(), &Document::contentsChanged, this, [this] { m_flushTimer.start(); });
    connect(f->doc(), &Document::cursorsChanged, this, [this, f] { onCaret(f); });
    connect(f, &OpenFile::saved, this, [this, f] {
        flush(f);
        if (LspClient *c = clientFor(f)) c->notify(L("textDocument/didSave"), QJsonObject{{L("textDocument"), docId(f)}});
    });
    if (!d.server.isEmpty()) {
        if (m_servers[d.server].state.isEmpty()) startServer(d.server);
        else openDoc(f);
    }
    bumpStatus();
}

void LanguageService::detach(OpenFile *f)
{
    if (!m_docs.contains(f)) return;
    closeDoc(f);
    f->doc()->disconnect(this);
    f->disconnect(this);
    f->diagnostics()->set({});
    if (m_completion->file() == f || m_activeFile == f) dismissCompletion();
    if (m_signatureFile == f) closeSignature();
    m_docs.remove(f);
    bumpStatus();
}

void LanguageService::startServer(const QString &key)
{
    Server &s = m_servers[key];
    s.state = QStringLiteral("starting");
    s.detail.clear();
    s.progress.clear();
    auto *c = new LspClient(this);
    s.client = c;
    connect(c, &LspClient::ready, this, [this, key] {
        m_servers[key].state = QStringLiteral("ready");
        m_servers[key].up.start();
        const auto files = m_docs.keys();
        for (OpenFile *f : files) if (m_docs[f].server == key) openDoc(f);
        bumpStatus();
    });
    connect(c, &LspClient::notification, this, [this, key](const QString &m, const QJsonValue &p) { onNotification(key, m, p); });
    connect(c, &LspClient::exited, this, [this, key](const QString &why) { serverExited(key, why); });
    c->start(s.spec.command.first(), s.spec.command.mid(1), m_root);
    bumpStatus();
}

void LanguageService::serverExited(const QString &key, const QString &reason)
{
    if (!m_servers.contains(key)) return;
    Server &s = m_servers[key];
    const bool wasReady = s.state == L("ready");
    if (s.client) s.client->deleteLater();
    s.client = nullptr;
    s.progress.clear();
    for (auto it = m_docs.begin(); it != m_docs.end(); ++it)
        if (it->server == key) { it->open = false; it->sent.clear(); }
    dropDiagnosticsOf(key);
    if (m_completion->file() && m_docs.value(m_completion->file()).server == key) m_completion->close();
    if (m_signatureFile && m_docs.value(m_signatureFile).server == key) closeSignature();
    // A server that never came up won't by trying again; one that crashed may.
    if (wasReady && s.up.isValid() && s.up.elapsed() > kHealthyMs) s.crashes = 0;
    if (wasReady && ++s.crashes <= kMaxCrashes) {
        s.state = QStringLiteral("starting");
        const int gen = m_generation;
        QTimer::singleShot(500 * s.crashes, this, [this, key, gen] {
            if (gen == m_generation && m_servers.contains(key) && !m_servers[key].client && m_servers[key].state == L("starting"))
                startServer(key);
        });
    } else {
        s.state = QStringLiteral("failed");
        s.detail = reason;
        emit notice(tr("%1 stopped: %2").arg(s.spec.name, reason));
    }
    bumpStatus();
}

void LanguageService::restart(QObject *obj)
{
    auto *f = qobject_cast<OpenFile *>(obj);
    if (!f) return;
    if (!m_docs.contains(f) || m_docs[f].server.isEmpty()) {   // it may have been installed since
        attach(f);
        const QVariantMap st = status(f);
        if (st.value(L("state")).toString() == L("missing")) emit notice(tr("%1 isn't installed yet.").arg(st.value(L("name")).toString()));
        return;
    }
    const QString key = m_docs[f].server;
    Server &s = m_servers[key];
    if (s.client) s.client->stop();
    s.client = nullptr;
    s.crashes = 0;
    for (auto it = m_docs.begin(); it != m_docs.end(); ++it)
        if (it->server == key) { it->open = false; it->sent.clear(); }
    dropDiagnosticsOf(key);
    startServer(key);
}

QVariantMap LanguageService::status(QObject *obj) const
{
    auto *f = qobject_cast<OpenFile *>(obj);
    if (!f || !m_docs.contains(f)) return {{L("state"), L("none")}, {L("name"), QString()}, {L("detail"), QString()}};
    const Doc &d = m_docs[f];
    if (d.server.isEmpty()) return {{L("state"), L("missing")}, {L("name"), d.missing}, {L("detail"), QString()}};
    const Server s = m_servers.value(d.server);
    const QString detail = s.progress.isEmpty() ? s.detail : s.progress.cbegin().value();
    return {{L("state"), s.state}, {L("name"), s.spec.name}, {L("detail"), detail}};
}

void LanguageService::onNotification(const QString &key, const QString &method, const QJsonValue &p)
{
    if (method == L("textDocument/publishDiagnostics")) {
        const QString path = localPath(Lsp::pathFromUri(p[L("uri")].toString()));
        if (path.isEmpty()) return;
        const QJsonValue version = p[L("version")];
        OpenFile *f = openFileFor(path);
        if (f) flush(f);
        // About an older text than the one we've sent since: a newer report is on its way.
        if (f && m_docs.contains(f) && version.isDouble() && version.toInt() < m_docs[f].version) return;
        setDiagnostics(key, path, Lsp::parseDiagnostics(p[L("diagnostics")].toArray()));
    } else if (method == L("$/progress")) {
        Server &s = m_servers[key];
        const QString token = p[L("token")].toVariant().toString();
        const QJsonValue v = p[L("value")];
        const QString kind = v[L("kind")].toString();
        if (kind == L("end")) {
            s.progress.remove(token);
        } else {
            QString text = kind == L("begin") ? v[L("title")].toString() : s.progress.value(token).section(L(" · "), 0, 0);
            if (v[L("percentage")].isDouble()) text += L(" · ") + QString::number(v[L("percentage")].toInt()) + L("%");
            if (s.progress.value(token) == text) return;
            s.progress.insert(token, text);
        }
        bumpStatus();
    } else if (method == L("window/showMessage") && p[L("type")].toInt() == 1) {
        emit notice(m_servers[key].spec.name + L(": ") + p[L("message")].toString().section(QLatin1Char('\n'), 0, 0));
    }
}

// ---------- document sync ----------

LspClient *LanguageService::clientFor(OpenFile *f) const
{
    const auto it = m_docs.constFind(f);
    if (it == m_docs.cend() || !it->open) return nullptr;
    LspClient *c = m_servers.value(it->server).client;
    return c && c->isReady() ? c : nullptr;
}

QJsonObject LanguageService::docId(OpenFile *f) const { return {{L("uri"), Lsp::uriFromPath(m_docs.value(f).path)}}; }

QJsonObject LanguageService::caretParams(OpenFile *f) const
{
    return {{L("textDocument"), docId(f)}, {L("position"), Lsp::position(f->doc()->primary().pos)}};
}

void LanguageService::openDoc(OpenFile *f)
{
    Doc &d = m_docs[f];
    LspClient *c = m_servers.value(d.server).client;
    if (d.open || !c || !c->isReady()) return;
    qsizetype size = 0;
    for (const QString &l : f->doc()->buffer().lines()) size += l.size() + 1;
    if (size > kMaxChars) return;
    d.sent = f->doc()->buffer().lines();
    d.open = true;
    ++d.version;
    c->notify(L("textDocument/didOpen"), QJsonObject{{L("textDocument"), QJsonObject{
        {L("uri"), Lsp::uriFromPath(d.path)}, {L("languageId"), d.languageId}, {L("version"), d.version},
        {L("text"), d.sent.join(QLatin1Char('\n'))}}}});
}

void LanguageService::closeDoc(OpenFile *f)
{
    if (LspClient *c = clientFor(f)) c->notify(L("textDocument/didClose"), QJsonObject{{L("textDocument"), docId(f)}});
    Doc &d = m_docs[f];
    d.open = false;
    d.sent.clear();
}

void LanguageService::flush(OpenFile *f)
{
    LspClient *c = clientFor(f);
    if (!c) return;
    Doc &d = m_docs[f];
    const QStringList now = f->doc()->buffer().lines();
    const QJsonValue sync = c->capabilities().value(L("textDocumentSync"));
    const int kind = sync.isObject() ? sync[L("change")].toInt() : sync.toInt();
    if (kind == 0) return;
    const QJsonArray changes = Lsp::contentChanges(d.sent, now, kind == 2);
    if (changes.isEmpty()) return;
    d.sent = now;
    ++d.version;
    c->notify(L("textDocument/didChange"), QJsonObject{
        {L("textDocument"), QJsonObject{{L("uri"), Lsp::uriFromPath(d.path)}, {L("version"), d.version}}},
        {L("contentChanges"), changes}});
}

LspClient *LanguageService::clientOrNotice(OpenFile *f, const char *capability, const QString &what)
{
    if (!f) return nullptr;
    const QVariantMap st = status(f);
    const QString state = st.value(L("state")).toString(), name = st.value(L("name")).toString();
    if (state == L("none")) { emit notice(tr("There's no language server for this file, so Editori can't %1.").arg(what)); return nullptr; }
    if (state == L("missing")) { emit notice(tr("Install %1 to %2 here.").arg(name, what)); return nullptr; }
    if (state == L("failed")) { emit notice(tr("%1 isn't running. Use “Language Server: Restart” to try again.").arg(name)); return nullptr; }
    LspClient *c = clientFor(f);
    if (!c) { emit notice(state == L("ready") ? tr("This file is too large for %1.").arg(name) : tr("%1 is still starting.").arg(name)); return nullptr; }
    if (!c->provides(capability)) { emit notice(tr("%1 can't %2.").arg(name, what)); return nullptr; }
    flush(f);
    return c;
}

// ---------- completion ----------

void LanguageService::onCaret(OpenFile *f)
{
    if (m_accepting) return;
    if (m_completion->isActive() && m_completion->file() == f) {
        if (f->doc()->cursors().size() > 1) m_completion->close();
        else {
            m_completion->cursorMoved(f->doc()->primary().pos);
            if (m_completion->isActive() && m_completion->isIncomplete()) requestCompletion(f, 3, QString());
        }
    }
    if (m_signatureFile == f && !m_signature.isEmpty()) {
        if (f->doc()->primary().pos.line != m_signatureLine) closeSignature();
        else m_signatureTimer.start();
    }
}

void LanguageService::typed(QObject *obj, const QString &text)
{
    auto *f = qobject_cast<OpenFile *>(obj);
    LspClient *c = f ? clientFor(f) : nullptr;
    if (!c || text.isEmpty() || f->doc()->cursors().size() > 1) return;
    const QString last = text.right(1);
    const TextPos p = f->doc()->primary().pos;
    const QString line = f->doc()->line(p.line);
    if (c->provides("completionProvider")) {
        const QJsonArray triggers = c->capabilities().value(L("completionProvider"))[L("triggerCharacters")].toArray();
        if (triggers.contains(last)) {
            requestCompletion(f, 2, last);
        } else if (Document::isWordChar(last.at(0)) && !m_completion->isActive()) {
            int s = p.col;
            while (s > 0 && Document::isWordChar(line.at(s - 1))) --s;
            if (s < p.col && !line.at(s).isDigit()) requestCompletion(f, 1, QString());
        }
    }
    if (c->provides("signatureHelpProvider")
        && c->capabilities().value(L("signatureHelpProvider"))[L("triggerCharacters")].toArray().contains(last)) {
        m_signatureFile = f;
        m_signatureLine = p.line;
        requestSignature(f);
    }
}

void LanguageService::triggerCompletion(QObject *obj)
{
    auto *f = qobject_cast<OpenFile *>(obj);
    if (clientOrNotice(f, "completionProvider", tr("suggest completions"))) requestCompletion(f, 1, QString());
}

void LanguageService::dismissCompletion()
{
    if (m_completionClient) m_completionClient->cancel(m_completionId);
    m_completionClient = nullptr;
    m_completion->close();
}

void LanguageService::setActiveFile(OpenFile *f)
{
    if (f == m_activeFile) return;
    m_activeFile = f;
    if (m_completion->file() != f || !m_completion->isActive()) dismissCompletion();
    if (m_signatureFile && m_signatureFile != f) closeSignature();
}

void LanguageService::requestCompletion(OpenFile *f, int triggerKind, const QString &ch)
{
    LspClient *c = clientFor(f);
    if (!c) return;
    flush(f);
    if (m_completionClient) m_completionClient->cancel(m_completionId);
    QJsonObject params = caretParams(f);
    QJsonObject ctx{{L("triggerKind"), triggerKind}};
    if (!ch.isEmpty()) ctx.insert(L("triggerCharacter"), ch);
    params.insert(L("context"), ctx);
    const TextPos at = f->doc()->primary().pos;
    QPointer<OpenFile> file(f);
    m_completionClient = c;
    m_completionId = c->request(L("textDocument/completion"), params, [this, file, at](const QJsonValue &r, const QString &err) {
        if (!file || !err.isEmpty()) return;
        // Still useful if only more of the same word was typed while waiting.
        const TextPos now = file->doc()->primary().pos;
        if (now.line != at.line || now.col < at.col || file->doc()->cursors().size() > 1) return;
        const QString typed = file->doc()->line(at.line).mid(at.col, now.col - at.col);
        for (QChar ch : typed) if (!Document::isWordChar(ch)) return;
        m_completion->show(file, r, at, now);
    });
}

void LanguageService::acceptCompletion(int row)
{
    OpenFile *f = m_completion->file();
    const CompletionModel::Item *item = m_completion->item(row);
    if (!f || !item) { m_completion->close(); return; }
    const QJsonObject raw = item->raw;
    const bool hadExtra = !item->extra.isEmpty();
    QVector<Lsp::Edit> edits = m_completion->editsFor(row);
    m_completion->close();
    Document *doc = f->doc();
    const Lsp::Edit main = edits.takeFirst();
    QVector<Lsp::Edit> before;
    for (const Lsp::Edit &e : std::as_const(edits)) if (e.b <= main.a) before << e;
    edits << main;   // last, so an import inserted right at the word goes in front of it
    if (!Lsp::normalizeEdits(doc->buffer(), edits)) { edits = {main}; before.clear(); }   // bad extras: still insert the word

    // Where the caret belongs: after the inserted word, moved by the edits before it.
    TextPos start = main.a;
    std::stable_sort(before.begin(), before.end(), [](const Lsp::Edit &x, const Lsp::Edit &y) { return y.a < x.a; });
    for (const Lsp::Edit &e : std::as_const(before)) start = Document::mapThroughEdit(start, e.a, e.b, Document::posAfterText(e.a, e.text));
    const TextPos caret = Document::posAfterText(start, main.text);
    m_accepting = true;
    Lsp::applyEdits(doc, edits);
    doc->setCursor(caret);
    m_accepting = false;

    // Some servers only work out the import line when the item is chosen.
    LspClient *c = clientFor(f);
    if (hadExtra || !c || !c->capabilities().value(L("completionProvider"))[L("resolveProvider")].toBool()) return;
    // The answer is about the text before the insertion: only lines above it, and only while those are untouched.
    auto touched = std::make_shared<int>(main.a.line);
    auto *guard = new QObject(f);
    connect(doc, &Document::textEdited, guard, [touched](TextPos a, TextPos, TextPos) { *touched = qMin(*touched, a.line); });
    connect(doc, &Document::reset, guard, [touched] { *touched = -1; });
    QTimer::singleShot(5000, guard, &QObject::deleteLater);
    QPointer<OpenFile> file(f);
    QPointer<QObject> alive(guard);
    c->request(L("completionItem/resolve"), raw, [file, alive, touched](const QJsonValue &r, const QString &err) {
        if (!file || !alive) return;
        alive->deleteLater();
        if (!err.isEmpty()) return;
        const auto extra = Lsp::parseEdits(r[L("additionalTextEdits")]);
        for (const Lsp::Edit &e : extra) if (e.b.line > *touched || (e.b.line == *touched && e.b.col > 0)) return;
        if (!extra.isEmpty()) Lsp::applyEdits(file->doc(), extra);
    });
}

// ---------- signature help ----------

void LanguageService::requestSignature(OpenFile *f)
{
    LspClient *c = clientFor(f);
    if (!c) return;
    flush(f);
    if (m_signatureClient) m_signatureClient->cancel(m_signatureId);
    QPointer<OpenFile> file(f);
    m_signatureClient = c;
    m_signatureId = c->request(L("textDocument/signatureHelp"), caretParams(f), [this, file](const QJsonValue &r, const QString &err) {
        const QJsonArray sigs = r[L("signatures")].toArray();
        if (!file || m_signatureFile != file || !err.isEmpty() || sigs.isEmpty()) { closeSignature(); return; }
        const QJsonValue sig = sigs.at(qBound(0, r[L("activeSignature")].toInt(), int(sigs.size()) - 1));
        const QString label = sig[L("label")].toString();
        const int active = sig[L("activeParameter")].toInt(r[L("activeParameter")].toInt());
        const QJsonValue param = sig[L("parameters")].toArray().at(active)[L("label")];
        int from = -1, to = -1;
        if (param.isArray()) { from = param.toArray().at(0).toInt(); to = param.toArray().at(1).toInt(); }
        else if (param.isString()) { from = label.indexOf(param.toString()); to = from + param.toString().size(); }
        QString html = label.toHtmlEscaped();
        if (from >= 0 && to > from && to <= label.size())
            html = label.left(from).toHtmlEscaped() + TokyoTheme::accentTag() + label.mid(from, to - from).toHtmlEscaped()
                   + L("</b></font>") + label.mid(to).toHtmlEscaped();
        html.replace(QLatin1Char('\n'), L("<br>"));
        if (sigs.size() > 1) html += QStringLiteral(" <font color=\"%1\">+%2</font>").arg(TokyoTheme::ui(TokyoTheme::Faint).name()).arg(sigs.size() - 1);
        m_signatureLine = file->doc()->primary().pos.line;
        if (html == m_signature) return;
        m_signature = html;
        emit signatureChanged();
    });
}

void LanguageService::closeSignature()
{
    m_signatureTimer.stop();
    if (m_signatureClient) m_signatureClient->cancel(m_signatureId);
    m_signatureFile = nullptr;
    if (m_signature.isEmpty()) return;
    m_signature.clear();
    emit signatureChanged();
}

// ---------- hover, definition, references ----------

void LanguageService::hover(QObject *obj, int line, int col)
{
    auto *f = qobject_cast<OpenFile *>(obj);
    if (!f) return;
    if (m_hoverClient) m_hoverClient->cancel(m_hoverId);
    LspClient *c = clientFor(f);
    if (!c || !c->provides("hoverProvider")) return;
    flush(f);
    QPointer<OpenFile> file(f);
    m_hoverClient = c;
    m_hoverId = c->request(L("textDocument/hover"),
        QJsonObject{{L("textDocument"), docId(f)}, {L("position"), Lsp::position({line, col})}},
        [this, file, line, col](const QJsonValue &r, const QString &err) {
            if (!file || !err.isEmpty()) return;
            const QString md = Lsp::hoverMarkdown(r[L("contents")]);
            if (!md.isEmpty()) emit hoverReady(file, line, col, md);
        });
}

void LanguageService::goToDefinition(QObject *obj)
{
    auto *f = qobject_cast<OpenFile *>(obj);
    LspClient *c = clientOrNotice(f, "definitionProvider", tr("go to definitions"));
    if (!c) return;
    const QString word = wordAtCaret(f);
    const int gen = m_generation;
    QPointer<OpenFile> file(f);
    c->request(L("textDocument/definition"), caretParams(f), [this, file, word, gen](const QJsonValue &r, const QString &err) {
        if (gen != m_generation) return;
        if (!err.isEmpty()) { emit notice(err); return; }
        const auto locs = Lsp::parseLocations(r);
        if (locs.isEmpty()) { emit notice(word.isEmpty() ? tr("No definition found.") : tr("No definition found for “%1”.").arg(word)); return; }
        showLocations(file, tr("Definitions of “%1”").arg(word), locs, true);
    });
}

void LanguageService::findReferences(QObject *obj)
{
    auto *f = qobject_cast<OpenFile *>(obj);
    LspClient *c = clientOrNotice(f, "referencesProvider", tr("find references"));
    if (!c) return;
    const QString word = wordAtCaret(f);
    const int gen = m_generation;
    QPointer<OpenFile> file(f);
    QJsonObject params = caretParams(f);
    params.insert(L("context"), QJsonObject{{L("includeDeclaration"), true}});
    c->request(L("textDocument/references"), params, [this, file, word, gen](const QJsonValue &r, const QString &err) {
        if (gen != m_generation) return;
        if (!err.isEmpty()) { emit notice(err); return; }
        const auto locs = Lsp::parseLocations(r);
        if (locs.isEmpty()) { emit notice(word.isEmpty() ? tr("No references found.") : tr("No references found for “%1”.").arg(word)); return; }
        showLocations(file, tr("References to “%1”").arg(word), locs, false);
    });
}

void LanguageService::showLocations(OpenFile *, const QString &title, const QVector<Lsp::Location> &locs, bool jumpIfSingle)
{
    if (jumpIfSingle && locs.size() == 1) {
        emit jumpRequested(localPath(locs.first().path), locs.first().a.line, locs.first().a.col);
        return;
    }
    QVariantList items;
    QString lastPath;
    QStringList lines;
    for (const Lsp::Location &l : locs) {
        if (items.size() >= 1000) break;
        const QString path = localPath(l.path);
        if (path != lastPath) {
            lastPath = path;
            lines.clear();
            if (OpenFile *f = openFileFor(path)) lines = f->doc()->buffer().lines();
            else {
                QFile file(path);
                if (file.size() < 5 * 1024 * 1024 && file.open(QIODevice::ReadOnly)) lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
            }
        }
        items << QVariantMap{{L("path"), path}, {L("line"), l.a.line}, {L("col"), l.a.col},
                             {L("length"), l.a.line == l.b.line ? l.b.col - l.a.col : 0},
                             {L("text"), lines.value(l.a.line).trimmed().left(200)}, {L("severity"), 0}};
    }
    emit locationsReady(title, items);
}

QString LanguageService::wordAtCaret(QObject *obj) const
{
    auto *f = qobject_cast<OpenFile *>(obj);
    if (!f) return {};
    const TextPos p = f->doc()->primary().pos;
    const QString line = f->doc()->line(p.line);
    int a = qMin(p.col, int(line.size())), b = a;
    while (a > 0 && Document::isWordChar(line.at(a - 1))) --a;
    while (b < line.size() && Document::isWordChar(line.at(b))) ++b;
    return line.mid(a, b - a);
}

// ---------- rename and format ----------

void LanguageService::rename(QObject *obj, const QString &newName)
{
    auto *f = qobject_cast<OpenFile *>(obj);
    LspClient *c = clientOrNotice(f, "renameProvider", tr("rename symbols"));
    if (!c) return;
    const auto files = m_docs.keys();
    for (OpenFile *o : files) flush(o);
    const QString oldName = wordAtCaret(f), server = m_docs[f].server;
    QJsonObject params = caretParams(f);
    params.insert(L("newName"), newName);
    const int gen = m_generation, version = m_docs[f].version;
    QPointer<OpenFile> file(f);
    // First let the server know about files that changed on disk: it answers for those from memory.
    checkFiles([=] {
        LspClient *c = file && gen == m_generation ? clientFor(file) : nullptr;
        if (!c) return;
        const auto files = m_docs.keys();
        for (OpenFile *o : files) flush(o);
        if (m_docs[file].version != version) { emit notice(tr("Not renamed: the file changed meanwhile.")); return; }
        QHash<QString, int> versions;   // what the answer will be based on
        for (const Doc &d : std::as_const(m_docs)) if (d.open && d.server == server) versions.insert(d.path, d.version);
        c->request(L("textDocument/rename"), params, [this, gen, versions, server, oldName](const QJsonValue &r, const QString &err) {
        if (gen != m_generation) return;
        if (!err.isEmpty()) { emit notice(tr("Couldn't rename: %1").arg(err)); return; }
        bool ok = true;
        const auto edits = Lsp::parseWorkspaceEdit(r, &ok);
        if (!ok) { emit notice(tr("Couldn't rename: the server asked for a change Editori doesn't support.")); return; }
        if (edits.isEmpty()) { emit notice(tr("There's nothing to rename here.")); return; }
        applyWorkspaceEdit(edits, versions, server, oldName);
        });
    });
}

void LanguageService::applyWorkspaceEdit(const QVector<Lsp::FileEdits> &files, const QHash<QString, int> &versions,
                                         const QString &server, const QString &oldName)
{
    struct Target { OpenFile *file; std::unique_ptr<OpenFile> owned; QVector<Lsp::Edit> edits; };
    std::vector<Target> targets;
    // Check everything before changing anything, so a rename is never left half done.
    for (const Lsp::FileEdits &fe : files) {
        const QString path = localPath(fe.path);
        Target t{openFileFor(path), nullptr, fe.edits};
        bool tracked = false;   // the server has been following this very text
        if (t.file) {
            flush(t.file);
            const Doc d = m_docs.value(t.file);
            tracked = d.open && d.server == server && versions.contains(d.path);
            if (tracked && versions.value(d.path) != d.version) {
                emit notice(tr("Not renamed: %1 changed while the server was working.").arg(t.file->name()));
                return;
            }
        } else {
            if (!canonical(path).startsWith(m_realRoot + QLatin1Char('/'))) {
                emit notice(tr("Not renamed: it would change %1, which is outside this folder.").arg(path));
                return;
            }
            t.owned = std::make_unique<OpenFile>();
            QString error;
            if (!t.owned->load(path, &error)) { emit notice(tr("Not renamed: %1").arg(error)); return; }
            t.file = t.owned.get();
        }
        if (!tracked && !Lsp::replacesOnly(t.file->doc()->buffer(), t.edits, oldName)) {
            emit notice(tr("Not renamed: the server's copy of %1 seems out of date. Open that file and try again.").arg(t.file->name()));
            return;
        }
        if (!Lsp::normalizeEdits(t.file->doc()->buffer(), t.edits)) {
            emit notice(tr("Not renamed: the server sent overlapping changes for %1.").arg(t.file->name()));
            return;
        }
        targets.push_back(std::move(t));
    }
    int open = 0;
    QStringList failed, written;
    for (Target &t : targets) {
        Lsp::applyEdits(t.file->doc(), t.edits);
        if (!t.owned) { ++open; continue; }
        QString error;
        if (!t.file->save(&error)) failed << t.file->name();
        else written << t.file->path();
    }
    if (!written.isEmpty()) checkFiles({}, written);
    if (!failed.isEmpty()) emit notice(tr("Renamed, but these files couldn't be saved: %1").arg(failed.join(L(", "))));
    else if (targets.size() > 1)
        emit notice(open ? tr("Renamed in %1 files. The open ones aren't saved yet.").arg(targets.size()) : tr("Renamed in %1 files.").arg(targets.size()));
}

void LanguageService::format(QObject *obj)
{
    auto *f = qobject_cast<OpenFile *>(obj);
    if (!f) return;
    const Cursor sel = f->doc()->primary();
    LspClient *running = clientFor(f);
    const bool part = sel.hasSelection() && running && running->provides("documentRangeFormattingProvider");
    LspClient *c = clientOrNotice(f, part ? "documentRangeFormattingProvider" : "documentFormattingProvider", tr("format files"));
    if (!c) return;
    QJsonObject params{{L("textDocument"), docId(f)},
                       {L("options"), QJsonObject{{L("tabSize"), f->doc()->tabWidth()}, {L("insertSpaces"), f->doc()->insertSpaces()}}}};
    if (part) params.insert(L("range"), Lsp::range(sel.start(), sel.end()));
    QPointer<OpenFile> file(f);
    const int version = m_docs[f].version;
    c->request(part ? L("textDocument/rangeFormatting") : L("textDocument/formatting"), params,
               [this, file, version](const QJsonValue &r, const QString &err) {
        if (!file || !m_docs.contains(file)) return;
        if (!err.isEmpty()) { emit notice(tr("Couldn't format: %1").arg(err)); return; }
        flush(file);
        if (m_docs[file].version != version) { emit notice(tr("Not formatted: the file changed while the server was working.")); return; }
        QVector<Lsp::Edit> edits = Lsp::parseEdits(r);
        if (!Lsp::normalizeEdits(file->doc()->buffer(), edits)
            || !Lsp::applyEdits(file->doc(), Lsp::refined(file->doc()->buffer(), edits))) emit notice(tr("Couldn't format: the server sent overlapping changes."));
    });
}

void LanguageService::formatThen(OpenFile *f, const std::function<void()> &done)
{
    LspClient *c = clientFor(f);
    if (!c || !c->provides("documentFormattingProvider")) { done(); return; }
    flush(f);
    const int version = m_docs[f].version;
    auto finished = std::make_shared<bool>(false);
    auto finish = [finished, done] { if (!*finished) { *finished = true; done(); } };
    QPointer<OpenFile> file(f);
    QPointer<LspClient> client(c);
    const int id = c->request(L("textDocument/formatting"),
        QJsonObject{{L("textDocument"), docId(f)},
                    {L("options"), QJsonObject{{L("tabSize"), f->doc()->tabWidth()}, {L("insertSpaces"), f->doc()->insertSpaces()}}}},
        [this, file, version, finish](const QJsonValue &r, const QString &err) {
            if (file && err.isEmpty() && m_docs.contains(file)) {
                flush(file);
                QVector<Lsp::Edit> edits = Lsp::parseEdits(r);
                if (m_docs[file].version == version && Lsp::normalizeEdits(file->doc()->buffer(), edits))
                    Lsp::applyEdits(file->doc(), Lsp::refined(file->doc()->buffer(), edits));
            }
            finish();
        });
    QTimer::singleShot(1500, this, [client, id, finished, finish] {
        if (*finished) return;
        if (client) client->cancel(id);
        finish();
    });
}

// ---------- problems ----------

OpenFile *LanguageService::openFileFor(const QString &path) const
{
    const auto files = m_openFiles();
    for (OpenFile *f : files) if (!f->isDiff() && f->path() == path) return f;
    const QString real = realPath(path);
    for (OpenFile *f : files) if (!f->isDiff() && !f->isUntitled() && realPath(f->path()) == real) return f;
    return nullptr;
}

QString LanguageService::localPath(const QString &path) const
{
    if (path.isEmpty() || m_root == m_realRoot || path.startsWith(m_root + QLatin1Char('/'))) return path;
    return path.startsWith(m_realRoot + QLatin1Char('/')) ? m_root + path.mid(m_realRoot.size()) : path;
}

QString LanguageService::realPath(const QString &path) const
{
    auto it = m_realPaths.constFind(path);
    if (it == m_realPaths.cend()) it = m_realPaths.insert(path, canonical(path));
    return it.value();
}

void LanguageService::dropDiagnosticsOf(const QString &server)
{
    const QStringList paths = m_diagOwner.keys(server);
    for (const QString &p : paths) setDiagnostics(server, p, {});
}

// ---------- files changed outside the editor ----------

void LanguageService::checkFiles(const std::function<void()> &then, const QStringList &changed)
{
    QVector<QPair<QString, int>> events;
    for (const QString &p : changed) events.append({p, 2});
    sendFileEvents(events);
    if (m_root.isEmpty()) { if (then) then(); return; }
    // A scan already running may have passed the file that matters: queue for a fresh one.
    m_afterScan.append(then);
    if (!m_scanning) startScan();
}

void LanguageService::startScan()
{
    m_scanning = true;
    m_afterThisScan = std::exchange(m_afterScan, {});
    const QString root = m_root;
    const int gen = m_generation;
    QPointer<LanguageService> self(this);
    QThreadPool::globalInstance()->start([self, root, gen] {
        QHash<QString, QPair<qint64, qint64>> now;
        const QStringList files = FileIndex::scan(root);
        now.reserve(files.size());
        for (const QString &rel : files) {
            const QFileInfo fi(root + QLatin1Char('/') + rel);
            if (fi.exists()) now.insert(rel, {fi.lastModified().toMSecsSinceEpoch(), fi.size()});
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, gen, root, now] {
            if (!self) return;
            auto *s = self.data();
            s->m_scanning = false;
            if (gen == s->m_generation) {
                if (s->m_haveStamps) {
                    QVector<QPair<QString, int>> events;
                    for (auto it = now.cbegin(); it != now.cend(); ++it) {
                        const auto old = s->m_stamps.constFind(it.key());
                        if (old == s->m_stamps.cend()) events.append({root + QLatin1Char('/') + it.key(), 1});
                        else if (old.value() != it.value()) events.append({root + QLatin1Char('/') + it.key(), 2});
                    }
                    for (auto it = s->m_stamps.cbegin(); it != s->m_stamps.cend(); ++it)
                        if (!now.contains(it.key())) events.append({root + QLatin1Char('/') + it.key(), 3});
                    s->sendFileEvents(events);
                }
                s->m_stamps = now;
                s->m_haveStamps = true;
            }
            const auto done = std::exchange(s->m_afterThisScan, {});
            for (const auto &f : done) if (f) f();
            if (!s->m_afterScan.isEmpty() && !s->m_scanning) s->startScan();
        }, Qt::QueuedConnection);
    });
}

void LanguageService::sendFileEvents(const QVector<QPair<QString, int>> &events)
{
    if (events.isEmpty()) return;
    QJsonArray changes;
    for (const auto &e : events) changes.append(QJsonObject{{L("uri"), Lsp::uriFromPath(e.first)}, {L("type"), e.second}});
    for (const Server &s : std::as_const(m_servers))
        if (s.client && s.client->isReady()) s.client->notify(L("workspace/didChangeWatchedFiles"), QJsonObject{{L("changes"), changes}});
}

void LanguageService::setDiagnostics(const QString &server, const QString &path, const QVector<Diagnostic> &items)
{
    if (items.isEmpty()) { m_diags.remove(path); m_diagOwner.remove(path); }
    else { m_diags.insert(path, items); m_diagOwner.insert(path, server); }
    if (OpenFile *f = openFileFor(path)) f->diagnostics()->set(items);
    m_problemTimer.start();
}

QVariantList LanguageService::problems() const
{
    struct P { QString path; Diagnostic d; };
    QVector<P> all;
    for (auto it = m_diags.cbegin(); it != m_diags.cend(); ++it) {
        OpenFile *f = openFileFor(it.key());   // open files' ranges have followed the edits
        const QVector<Diagnostic> items = f ? f->diagnostics()->items() : it.value();
        for (const Diagnostic &d : items) all.append({it.key(), d});
    }
    std::stable_sort(all.begin(), all.end(), [](const P &x, const P &y) {
        if (x.d.severity != y.d.severity) return x.d.severity < y.d.severity;
        return x.path != y.path ? x.path < y.path : x.d.a < y.d.a;
    });
    QVariantList out;
    for (const P &p : std::as_const(all)) {
        if (out.size() >= 1000) break;
        out << QVariantMap{{L("path"), p.path}, {L("line"), p.d.a.line}, {L("col"), p.d.a.col},
                           {L("length"), p.d.a.line == p.d.b.line ? p.d.b.col - p.d.a.col : 0},
                           {L("text"), p.d.message.section(QLatin1Char('\n'), 0, 0)}, {L("severity"), p.d.severity}};
    }
    return out;
}

QVariantMap LanguageService::nextProblem(QObject *obj, int direction) const
{
    auto *f = qobject_cast<OpenFile *>(obj);
    if (!f) return {};
    QVector<TextPos> at;
    for (const Diagnostic &d : f->diagnostics()->items()) if (d.severity <= Diagnostic::Warning) at << d.a;
    if (at.isEmpty()) return {};
    const TextPos p = f->doc()->primary().pos;
    TextPos hit = direction > 0 ? at.first() : at.last();
    if (direction > 0) { for (const TextPos &x : at) if (x > p) { hit = x; break; } }
    else { for (int i = at.size() - 1; i >= 0; --i) if (at.at(i) < p) { hit = at.at(i); break; } }
    return {{L("line"), hit.line}, {L("col"), hit.col}};
}

#include "moc_languageservice.cpp"
