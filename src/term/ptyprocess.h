#pragma once
#include <QObject>
#include <QSize>
#include <QStringList>
#include <sys/types.h>

class QSocketNotifier;
class QTimer;

// A child process attached to a pseudo-terminal.
class Pty : public QObject {
    Q_OBJECT
public:
    explicit Pty(QObject *parent = nullptr);
    ~Pty() override;

    // env: full environment as "KEY=value" entries.
    bool start(const QString &program, const QStringList &args, const QString &cwd,
               int cols, int rows, const QStringList &env);
    void write(const QByteArray &data);
    void resize(int cols, int rows);
    void kill();
    pid_t pid() const { return m_pid; }
    bool isRunning() const { return m_pid > 0; }

signals:
    void dataReceived(const QByteArray &data);
    void finished(int exitCode);

private:
    void onReadable();
    void onWritable();
    void drain();
    void closeFd();
    void reap();

    int m_fd = -1;
    pid_t m_pid = -1;
    QSocketNotifier *m_notifier = nullptr;
    QSocketNotifier *m_writeNotifier = nullptr;
    QTimer *m_reaper = nullptr;
    QByteArray m_pendingWrite;
};
