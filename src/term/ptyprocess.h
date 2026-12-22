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
    // Asks the program to end (as Ctrl+C does), then insists. finished() follows as usual.
    void stop();
    // Where the program in the foreground is working, then the one the terminal was started with.
    QStringList workingDirs() const;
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
    void ended(int code);

    int m_fd = -1;
    pid_t m_pid = -1;
    QSocketNotifier *m_notifier = nullptr;
    QSocketNotifier *m_writeNotifier = nullptr;
    void signalAll(int sig);
    QTimer *m_reaper = nullptr;
    QTimer *m_stopper = nullptr;
    int m_stopStep = 0;
    pid_t m_left = -1;      // stopping: the program is gone, but not all it started
    int m_leftCode = 0;
    QByteArray m_pendingWrite;
};
