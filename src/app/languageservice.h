#pragma once
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariant>
#include <functional>
#include "lsptypes.h"

class CompletionModel;
class LspClient;
class OpenFile;

// Language smarts for the open files: starts the right server for each language, keeps
// it in sync with what's being typed, and turns its answers into things the UI can show.
class LanguageService : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject *completion READ completionObject CONSTANT)
    Q_PROPERTY(int revision READ revision NOTIFY statusChanged)
    Q_PROPERTY(int errorCount READ errorCount NOTIFY problemsChanged)
    Q_PROPERTY(int warningCount READ warningCount NOTIFY problemsChanged)
    Q_PROPERTY(QString signatureHtml READ signatureHtml NOTIFY signatureChanged)
    Q_PROPERTY(QObject *signatureFile READ signatureFile NOTIFY signatureChanged)
public:
    explicit LanguageService(std::function<QVector<OpenFile *>()> openFiles, QObject *parent = nullptr);
    ~LanguageService() override;

    void setRoot(const QString &path);
    void setEnabled(bool on);   // off stops every server
    void attach(OpenFile *f);
    void detach(OpenFile *f);
    // The file in front: suggestions and hints for any other are dropped.
    void setActiveFile(OpenFile *f);
    // Looks for files changed outside Editori and tells the servers, then runs `then`.
    // `changed` lists files known to have been written, whatever their timestamps say.
    void checkFiles(const std::function<void()> &then = {}, const QStringList &changed = {});
    // Overrides which command serves files with this suffix (used by the tests).
    void setServerForSuffix(const QString &suffix, const Lsp::ServerSpec &spec) { m_overrides.insert(suffix, spec); }

    QObject *completionObject() const;
    CompletionModel *completion() const { return m_completion; }
    int revision() const { return m_revision; }
    int errorCount() const { return m_errors; }
    int warningCount() const { return m_warnings; }
    QString signatureHtml() const { return m_signature; }
    QObject *signatureFile() const;

    // {name, state: none|missing|starting|ready|failed, detail}
    Q_INVOKABLE QVariantMap status(QObject *file) const;
    // Everything below acts at the file's caret. Results come back through the signals.
    Q_INVOKABLE void typed(QObject *file, const QString &text);
    Q_INVOKABLE void triggerCompletion(QObject *file);
    Q_INVOKABLE void acceptCompletion(int row);
    Q_INVOKABLE void dismissCompletion();   // also drops an answer still on its way
    Q_INVOKABLE void closeSignature();
    Q_INVOKABLE void hover(QObject *file, int line, int col);
    Q_INVOKABLE void goToDefinition(QObject *file);
    Q_INVOKABLE void findReferences(QObject *file);
    Q_INVOKABLE QString wordAtCaret(QObject *file) const;
    Q_INVOKABLE void rename(QObject *file, const QString &newName);
    Q_INVOKABLE void format(QObject *file);
    // For format on save: formats if it can and calls `done` when the text is ready to be saved,
    // after 1.5 s at the latest. Never complains.
    void formatThen(OpenFile *file, const std::function<void()> &done);
    Q_INVOKABLE QVariantList problems() const;
    // Next (or previous) problem in the file from the caret, wrapping: {line, col} or empty.
    Q_INVOKABLE QVariantMap nextProblem(QObject *file, int direction) const;
    Q_INVOKABLE void restart(QObject *file);

signals:
    void statusChanged();
    void problemsChanged();
    void signatureChanged();
    void hoverReady(QObject *file, int line, int col, const QString &markdown);
    void jumpRequested(const QString &path, int line, int col);
    void locationsReady(const QString &title, const QVariantList &items);
    void notice(const QString &text);

private:
    struct Server {
        Lsp::ServerSpec spec;
        LspClient *client = nullptr;
        QString state;      // starting | ready | failed
        QString detail;
        QHash<QString, QString> progress;
        int crashes = 0;
        QElapsedTimer up;   // since it became ready
    };
    struct Doc {
        QString server;     // key into m_servers; empty when there's none
        QString path, languageId;
        QStringList sent;
        int version = 0;
        bool open = false;
        QString missing;    // name of the server that would handle it
    };

    void startServer(const QString &key);
    void serverExited(const QString &key, const QString &reason);
    void onNotification(const QString &key, const QString &method, const QJsonValue &params);
    void openDoc(OpenFile *f);
    void closeDoc(OpenFile *f);
    void flush(OpenFile *f);
    LspClient *clientFor(OpenFile *f) const;
    // Like clientFor, for things the user asked for: says why when there's no answer to be had.
    LspClient *clientOrNotice(OpenFile *f, const char *capability, const QString &what);
    QJsonObject caretParams(OpenFile *f) const;
    QJsonObject docId(OpenFile *f) const;
    void onCaret(OpenFile *f);
    void requestCompletion(OpenFile *f, int triggerKind, const QString &ch);
    void requestSignature(OpenFile *f);
    void showLocations(OpenFile *from, const QString &title, const QVector<Lsp::Location> &locs, bool jumpIfSingle);
    void applyWorkspaceEdit(const QVector<Lsp::FileEdits> &files, const QHash<QString, int> &versions,
                            const QString &server, const QString &oldName);
    void startScan();
    void sendFileEvents(const QVector<QPair<QString, int>> &events);   // path, 1 created / 2 changed / 3 deleted
    QString realPath(const QString &path) const;   // cached
    void dropDiagnosticsOf(const QString &server);
    OpenFile *openFileFor(const QString &path) const;
    QString localPath(const QString &path) const;   // back under the folder as the user opened it
    void setDiagnostics(const QString &server, const QString &path, const QVector<Diagnostic> &items);
    void bumpStatus();

    std::function<QVector<OpenFile *>()> m_openFiles;
    QHash<QString, Lsp::ServerSpec> m_overrides;
    QHash<QString, Server> m_servers;
    QHash<OpenFile *, Doc> m_docs;
    QHash<QString, QVector<Diagnostic>> m_diags;   // by path, including files that aren't open
    QHash<QString, QString> m_diagOwner;           // path -> server that reported it
    mutable QHash<QString, QString> m_realPaths;
    QHash<QString, QPair<qint64, qint64>> m_stamps;   // relative path -> modified time, size
    bool m_haveStamps = false;
    bool m_scanning = false;
    QVector<std::function<void()>> m_afterScan;    // waiting for the scan that hasn't started yet
    QVector<std::function<void()>> m_afterThisScan;
    QPointer<OpenFile> m_activeFile;
    CompletionModel *m_completion;
    QString m_root, m_realRoot;
    int m_revision = 0;
    int m_errors = 0, m_warnings = 0;
    QTimer m_problemTimer;
    QTimer m_flushTimer;
    QTimer m_signatureTimer;
    int m_completionId = 0, m_signatureId = 0, m_hoverId = 0;
    QPointer<LspClient> m_completionClient, m_signatureClient, m_hoverClient;
    bool m_accepting = false;
    QString m_signature;
    QPointer<OpenFile> m_signatureFile;
    int m_signatureLine = 0;
    bool m_enabled = true;
    int m_generation = 0;   // bumped when the folder changes
};
