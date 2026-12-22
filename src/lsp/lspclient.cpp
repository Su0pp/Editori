#include "lspclient.h"
#include "lsptypes.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTimer>

static QLatin1String L(const char *s) { return QLatin1String(s); }

LspClient::LspClient(QObject *parent) : QObject(parent)
{
    connect(&m_proc, &QProcess::readyReadStandardOutput, this, &LspClient::readOutput);
    connect(&m_proc, &QProcess::readyReadStandardError, this, [this] {
        m_errTail = (m_errTail + m_proc.readAllStandardError()).right(2000);
    });
    connect(&m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) died(m_proc.errorString());
    });
    connect(&m_proc, &QProcess::finished, this, [this](int code) {
        const QString last = QString::fromUtf8(m_errTail).trimmed().section(QLatin1Char('\n'), -1).left(200);
        died(last.isEmpty() ? tr("exit code %1").arg(code) : last);
    });
}

LspClient::~LspClient()
{
    // Only reached with a live process when the app quits: give it a moment, then kill.
    m_proc.disconnect(this);
    if (m_proc.state() != QProcess::NotRunning) {
        if (!m_stopping) {
            send({{L("id"), m_nextId++}, {L("method"), L("shutdown")}});
            send({{L("method"), L("exit")}});
            m_proc.closeWriteChannel();
        }
        if (!m_proc.waitForFinished(250)) { m_proc.kill(); m_proc.waitForFinished(500); }
    }
}

void LspClient::start(const QString &program, const QStringList &args, const QString &rootPath)
{
    m_root = rootPath;
    m_proc.setWorkingDirectory(rootPath);
    m_proc.start(program, args);
    const QString uri = Lsp::uriFromPath(rootPath);
    const QJsonArray kinds{L("markdown"), L("plaintext")};
    const QJsonObject textDoc{
        {L("synchronization"), QJsonObject{{L("didSave"), true}}},
        {L("completion"), QJsonObject{
            {L("contextSupport"), true},
            {L("completionItem"), QJsonObject{{L("snippetSupport"), false}, {L("deprecatedSupport"), true},
                {L("documentationFormat"), kinds},
                {L("resolveSupport"), QJsonObject{{L("properties"), QJsonArray{L("additionalTextEdits")}}}}}}}},
        {L("hover"), QJsonObject{{L("contentFormat"), kinds}}},
        {L("signatureHelp"), QJsonObject{{L("signatureInformation"), QJsonObject{
            {L("documentationFormat"), kinds}, {L("activeParameterSupport"), true},
            {L("parameterInformation"), QJsonObject{{L("labelOffsetSupport"), true}}}}}}},
        {L("definition"), QJsonObject{{L("linkSupport"), true}}},
        {L("references"), QJsonObject{}},
        {L("rename"), QJsonObject{}},
        {L("codeAction"), QJsonObject{
            {L("codeActionLiteralSupport"), QJsonObject{{L("codeActionKind"), QJsonObject{{L("valueSet"), QJsonArray{
                L(""), L("quickfix"), L("refactor"), L("refactor.extract"), L("refactor.inline"), L("refactor.rewrite"),
                L("source"), L("source.organizeImports"), L("source.fixAll")}}}}}},
            {L("isPreferredSupport"), true}, {L("disabledSupport"), true}, {L("dataSupport"), true},
            {L("resolveSupport"), QJsonObject{{L("properties"), QJsonArray{L("edit")}}}}}},
        {L("formatting"), QJsonObject{}},
        {L("rangeFormatting"), QJsonObject{}},
        {L("publishDiagnostics"), QJsonObject{{L("versionSupport"), true}, {L("dataSupport"), true}}},
    };
    const QJsonObject params{
        {L("processId"), double(QCoreApplication::applicationPid())},
        {L("clientInfo"), QJsonObject{{L("name"), L("Editori")}}},
        {L("rootPath"), rootPath},
        {L("rootUri"), uri},
        {L("workspaceFolders"), QJsonArray{QJsonObject{{L("uri"), uri}, {L("name"), QFileInfo(rootPath).fileName()}}}},
        {L("capabilities"), QJsonObject{
            {L("general"), QJsonObject{{L("positionEncodings"), QJsonArray{L("utf-16")}}}},
            {L("window"), QJsonObject{{L("workDoneProgress"), true}}},
            {L("workspace"), QJsonObject{{L("configuration"), true}, {L("workspaceFolders"), true},
                {L("applyEdit"), true}, {L("executeCommand"), QJsonObject{}},
                {L("workspaceEdit"), QJsonObject{{L("documentChanges"), true}}}}},
            {L("textDocument"), textDoc}}},
    };
    request(L("initialize"), params, [this](const QJsonValue &r, const QString &error) {
        if (!error.isEmpty()) {
            m_errTail = error.toUtf8();
            m_proc.kill();
            return;
        }
        m_caps = r[L("capabilities")].toObject();
        m_ready = true;
        notify(L("initialized"), QJsonObject());
        notify(L("workspace/didChangeConfiguration"), QJsonObject{{L("settings"), QJsonObject()}});
        emit ready();
    });
}

bool LspClient::provides(const char *capability) const
{
    const QJsonValue v = m_caps.value(L(capability));
    return v.isObject() || v.toBool();
}

void LspClient::send(QJsonObject msg)
{
    if (m_proc.state() == QProcess::NotRunning) return;
    msg.insert(L("jsonrpc"), L("2.0"));
    const QByteArray body = QJsonDocument(msg).toJson(QJsonDocument::Compact);
    m_proc.write("Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
}

int LspClient::request(const QString &method, const QJsonValue &params, Callback done)
{
    const int id = m_nextId++;
    m_pending.insert(id, std::move(done));
    QJsonObject m{{L("id"), id}, {L("method"), method}};
    if (!params.isNull()) m.insert(L("params"), params);
    send(m);
    return id;
}

void LspClient::cancel(int id)
{
    if (m_pending.remove(id)) notify(L("$/cancelRequest"), QJsonObject{{L("id"), id}});
}

void LspClient::notify(const QString &method, const QJsonValue &params)
{
    QJsonObject m{{L("method"), method}};
    if (!params.isNull()) m.insert(L("params"), params);
    send(m);
}

void LspClient::readOutput()
{
    m_in += m_proc.readAllStandardOutput();
    int pos = 0;
    while (true) {
        if (m_expect < 0) {
            const int end = m_in.indexOf("\r\n\r\n", pos);
            if (end < 0) break;
            for (const QByteArray &h : m_in.mid(pos, end - pos).split('\n')) {
                // Some servers print a banner first; contains() finds the header after it.
                const int at = h.toLower().indexOf("content-length:");
                if (at >= 0) m_expect = h.mid(at + 15).trimmed().toInt();
            }
            pos = end + 4;
            if (m_expect < 0) continue;
        }
        if (m_in.size() - pos < m_expect) break;
        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromRawData(m_in.constData() + pos, m_expect));
        pos += m_expect;
        m_expect = -1;
        if (doc.isObject() && !m_stopping) handle(doc.object());
        if (m_dead) return;
    }
    m_in.remove(0, pos);
}

void LspClient::handle(const QJsonObject &msg)
{
    const QJsonValue id = msg.value(L("id"));
    const QString method = msg.value(L("method")).toString();
    if (method.isEmpty()) {
        const auto cb = m_pending.take(id.toInt(-1));
        if (!cb) return;   // cancelled
        const QJsonValue err = msg.value(L("error"));
        cb(msg.value(L("result")), err.isObject() ? (err[L("message")].toString().isEmpty() ? tr("Unknown error") : err[L("message")].toString()) : QString());
        return;
    }
    if (id.isUndefined()) { emit notification(method, msg.value(L("params"))); return; }

    // Requests from the server.
    QJsonValue result = QJsonValue::Null;
    if (method == L("workspace/configuration")) {
        QJsonArray a;
        for (int i = 0; i < msg.value(L("params"))[L("items")].toArray().size(); ++i) a.append(QJsonValue::Null);
        result = a;
    } else if (method == L("workspace/workspaceFolders")) {
        result = QJsonArray{QJsonObject{{L("uri"), Lsp::uriFromPath(m_root)}, {L("name"), QFileInfo(m_root).fileName()}}};
    } else if (method == L("workspace/applyEdit")) {
        const QString refused = m_onEdit ? m_onEdit(msg.value(L("params"))) : tr("Not supported");
        QJsonObject r{{L("applied"), refused.isEmpty()}};
        if (!refused.isEmpty()) r.insert(L("failureReason"), refused);
        result = r;
    } else if (method != L("client/registerCapability") && method != L("client/unregisterCapability")
               && method != L("window/workDoneProgress/create") && method != L("window/showMessageRequest")) {
        send({{L("id"), id}, {L("error"), QJsonObject{{L("code"), -32601}, {L("message"), L("Method not found")}}}});
        return;
    }
    send({{L("id"), id}, {L("result"), result}});
}

void LspClient::died(const QString &reason)
{
    if (m_dead) return;
    m_dead = true;
    m_ready = false;
    if (m_stopping) { m_pending.clear(); deleteLater(); return; }
    const auto pending = std::exchange(m_pending, {});
    for (const Callback &cb : pending) cb(QJsonValue(), tr("The language server stopped"));
    emit exited(reason);
}

void LspClient::stop()
{
    if (m_stopping) return;
    m_stopping = true;
    m_ready = false;
    m_pending.clear();
    disconnect(this, nullptr, nullptr, nullptr);
    if (m_dead || m_proc.state() == QProcess::NotRunning) { deleteLater(); return; }
    send({{L("id"), m_nextId++}, {L("method"), L("shutdown")}});
    send({{L("method"), L("exit")}});
    m_proc.closeWriteChannel();
    QTimer::singleShot(2000, &m_proc, [this] { m_proc.kill(); });
}

#include "moc_lspclient.cpp"
