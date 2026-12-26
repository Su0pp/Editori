#pragma once
#include <QObject>
#include <QPointer>
#include <QProcess>

// Copies a repository from somewhere else into a new folder, with the git command-line tool.
class GitClone : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool running READ isRunning NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)   // 0 to 1, or -1 while git doesn't say
    Q_PROPERTY(QString step READ step NOTIFY changed)          // "Receiving objects", …
    Q_PROPERTY(QString error READ error NOTIFY changed)
public:
    explicit GitClone(QObject *parent = nullptr);
    ~GitClone() override;
    bool isRunning() const { return m_process; }
    double progress() const { return m_progress; }
    QString step() const { return m_step; }
    QString error() const { return m_error; }

    // What git should be given for what was typed: "owner/name" is on GitHub, and a page inside a GitHub or
    // Codeberg repository stands for the repository.
    Q_INVOKABLE static QString address(const QString &typed);
    // The folder git would make for it, or empty if there's no telling.
    Q_INVOKABLE static QString folderName(const QString &typed);
    // The clipboard's text, if it's clearly a repository's address.
    Q_INVOKABLE static QString fromClipboard();
    // Where the last one went, or a sensible first place.
    Q_INVOKABLE QString place(const QString &openFolder) const;

    Q_INVOKABLE bool start(const QString &typed, const QString &into);
    Q_INVOKABLE void cancel();       // git removes what it had so far
    Q_INVOKABLE void forgetError() { if (!m_error.isEmpty()) { m_error.clear(); emit changed(); } }

signals:
    void changed();
    void done(const QString &folder);

private:
    void read();
    void fail(const QString &why);
    QPointer<QProcess> m_process;
    QByteArray m_line;     // git's current line, as far as it has come
    QStringList m_said;    // what it said that wasn't progress
    QString m_step, m_error, m_target;
    double m_progress = -1;
    bool m_cancelled = false;
};
