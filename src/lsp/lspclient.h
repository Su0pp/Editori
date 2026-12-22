#pragma once
#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QProcess>
#include <functional>

// One language server process: JSON-RPC framing, the initialize handshake and shutdown.
// Everything is asynchronous.
class LspClient : public QObject {
    Q_OBJECT
public:
    using Callback = std::function<void(const QJsonValue &result, const QString &error)>;

    explicit LspClient(QObject *parent = nullptr);
    ~LspClient() override;

    void start(const QString &program, const QStringList &args, const QString &rootPath);
    bool isReady() const { return m_ready; }
    const QJsonObject &capabilities() const { return m_caps; }
    // True if a "xxxProvider" capability is present and not false.
    bool provides(const char *capability) const;

    int request(const QString &method, const QJsonValue &params, Callback done);
    void cancel(int id);   // the callback is never called
    void notify(const QString &method, const QJsonValue &params);

    // Answers a server's own request to change files: returns why not, or nothing once done.
    void setEditHandler(std::function<QString(const QJsonValue &params)> h) { m_onEdit = std::move(h); }

    void stop();   // asks the server to exit, then deletes this object; no more signals

signals:
    void ready();
    void notification(const QString &method, const QJsonValue &params);
    void exited(const QString &reason);   // crashed, quit by itself or couldn't start

private:
    void send(QJsonObject msg);
    void readOutput();
    void handle(const QJsonObject &msg);
    void died(const QString &reason);

    QProcess m_proc;
    QByteArray m_in;
    int m_expect = -1;       // body length of the message being read
    QByteArray m_errTail;
    QHash<int, Callback> m_pending;
    std::function<QString(const QJsonValue &)> m_onEdit;
    QJsonObject m_caps;
    QString m_root;
    int m_nextId = 1;
    bool m_ready = false;
    bool m_stopping = false;
    bool m_dead = false;
};
