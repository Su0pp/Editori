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
class ProblemModel;
class Snippets;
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
    Q_PROPERTY(QObject *problemModel READ problemModelObject CONSTANT)
    // The open menu of fixes: [{title, kind: fix|refactor|source, preferred}], empty when closed.
    Q_PROPERTY(QVariantList fixes READ fixes NOTIFY fixesChanged)
    Q_PROPERTY(QObject *fixFile READ fixFile NOTIFY fixesChanged)
    Q_PROPERTY(int fixLine READ fixLine NOTIFY fixesChanged)
    Q_PROPERTY(int fixColumn READ fixColumn NOTIFY fixesChanged)
    // Where the lightbulb belongs: the caret's line, when its problem can be fixed. -1 for nowhere.
    Q_PROPERTY(QObject *bulbFile READ bulbFile NOTIFY bulbChanged)
    Q_PROPERTY(int bulbLine READ bulbLine NOTIFY bulbChanged)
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
    // Snippets to offer along with the server's suggestions, and where there's no server.
    void setSnippets(Snippets *s) { m_snippets = s; }
    CompletionModel *completion() const { return m_completion; }
    int revision() const { return m_revision; }
    int errorCount() const { return m_errors; }
    int warningCount() const { return m_warnings; }
    QString signatureHtml() const { return m_signature; }
    QObject *signatureFile() const;
    QObject *problemModelObject() const;
    ProblemModel *problemModel() const { return m_problems; }
    QVariantList fixes() const;
    QObject *fixFile() const;
    int fixLine() const { return m_fixes.at.line; }
    int fixColumn() const { return m_fixes.at.col; }
    QObject *bulbFile() const;
    int bulbLine() const { return m_bulbLine; }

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
    // Opens the menu of fixes for the caret (or selection).
    Q_INVOKABLE void requestFixes(QObject *file);
    Q_INVOKABLE void fixesAt(QObject *file, int line, int col);   // moves the caret there first
    Q_INVOKABLE void applyFix(int row);
    Q_INVOKABLE void closeFixes();   // also drops an answer still on its way
    Q_INVOKABLE bool canFix(QObject *file) const;
    // Runs a whole-file action such as "source.organizeImports" or "source.fixAll".
    Q_INVOKABLE void sourceAction(QObject *file, const QString &kind);
    // Next (or previous) problem in the file from the caret, wrapping: {line, col} or empty.
    Q_INVOKABLE QVariantMap nextProblem(QObject *file, int direction) const;
    Q_INVOKABLE void restart(QObject *file);

signals:
    void statusChanged();
    void problemsChanged();
    void signatureChanged();
    void fixesChanged();
    void bulbChanged();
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

    using Stamps = QHash<QString, QPair<qint64, qint64>>;   // relative path -> modified time, size
    // What the server knew when it was asked. Its answer only fits files that are still like that.
    struct Basis { QString server; QHash<QString, int> versions; Stamps stamps; };
    struct Fix { QString title, kind; bool preferred = false; QJsonObject raw; };
    struct FixSet { QPointer<OpenFile> file; Basis basis; TextPos at; QVector<Fix> items; };
    using FixAnswer = std::function<void(const FixSet &set, const QString &error)>;

    Basis basisFor(const QString &server);
    // The caret's problem (or the nearest one on its line), or the selection.
    QPair<TextPos, TextPos> fixRange(OpenFile *f) const;
    int askForFixes(OpenFile *f, TextPos a, TextPos b, const QString &only, bool automatic, FixAnswer done);
    void runFix(const FixSet &set, Fix fix);
    void finishFix(const Basis &basis, const QJsonObject &action);
    void runCommand(const Basis &basis, const QString &name, const QJsonValue &arguments);
    static bool canRun(const LspClient *c, const QString &command);
    void noteWritten(const QString &path);   // by Editori itself: servers hear of it, and it isn't an outside change
    QString serverEdit(const QString &server, const QJsonValue &params);
    void lookForBulb();
    void setBulb(OpenFile *f, int line);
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
    bool offerSnippets(OpenFile *f, bool asked);   // on their own
    QMetaObject::Connection m_looseCaret;   // of a file without a server, while its list is open
    Snippets *m_snippets = nullptr;         // null while turned off
    void requestCompletion(OpenFile *f, int triggerKind, const QString &ch, bool asked = false);
    void requestSignature(OpenFile *f);
    void showLocations(OpenFile *from, const QString &title, const QVector<Lsp::Location> &locs, bool jumpIfSingle);
    // All or nothing: returns why it wasn't done, or nothing. `oldName` is set for renames.
    QString applyWorkspaceEdit(const QVector<Lsp::FileEdits> &files, const Basis &basis, const QString &oldName);
    void startScan();
    void sendFileEvents(const QVector<QPair<QString, int>> &events);   // path, 1 created / 2 changed / 3 deleted
    QString realPath(const QString &path) const;   // cached
    void dropDiagnosticsOf(const QString &server);
    OpenFile *openFileFor(const QString &path) const;
    QString localPath(const QString &path) const;   // back under the folder as the user opened it
    void setDiagnostics(const QString &server, const QString &path, const QVector<Diagnostic> &items);
    void bumpStatus();
    void refreshProblemModel();

    std::function<QVector<OpenFile *>()> m_openFiles;
    QHash<QString, Lsp::ServerSpec> m_overrides;
    QHash<QString, Server> m_servers;
    QHash<OpenFile *, Doc> m_docs;
    QHash<QString, QVector<Diagnostic>> m_diags;   // by path, including files that aren't open
    QHash<QString, QString> m_diagOwner;           // path -> server that reported it
    mutable QHash<QString, QString> m_realPaths;
    Stamps m_stamps;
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
    ProblemModel *m_problems;
    FixSet m_fixes;
    int m_fixId = 0, m_bulbId = 0;
    QPointer<LspClient> m_fixClient, m_bulbClient;
    QTimer m_bulbTimer;
    QPointer<OpenFile> m_bulbFile;
    int m_bulbLine = -1;
    // What the edits a command sends back are based on, by server.
    struct Command { Basis basis; int running = 0; QElapsedTimer ended; };   // some servers answer first and edit right after
    QHash<QString, Command> m_commands;
    int m_lastVersion = 0;       // shared by all documents, so a reopened one never repeats a version
    bool m_enabled = true;
    int m_generation = 0;   // bumped when the folder changes
};
