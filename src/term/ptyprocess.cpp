#include "ptyprocess.h"
#include <QCoreApplication>
#include <QSocketNotifier>
#include <QPointer>
#include <QTimer>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <pty.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {
// Reaps killed children in the background so closing a tab never blocks the UI.
// Children still alive after ~1 s get SIGKILL.
class BackgroundReaper : public QObject {
public:
    static BackgroundReaper *instance()
    {
        static QPointer<BackgroundReaper> r;
        if (!r) r = new BackgroundReaper(QCoreApplication::instance());
        return r;
    }
    void add(pid_t pid) { m_pids.append({pid, 0}); if (!m_timer.isActive()) m_timer.start(); poll(); }
private:
    explicit BackgroundReaper(QObject *parent) : QObject(parent)
    {
        m_timer.setInterval(50);
        connect(&m_timer, &QTimer::timeout, this, &BackgroundReaper::poll);
    }
    void poll()
    {
        for (int i = m_pids.size() - 1; i >= 0; --i) {
            auto &e = m_pids[i];
            int st = 0;
            const pid_t r = waitpid(e.first, &st, WNOHANG);
            if (r != 0) { m_pids.removeAt(i); continue; }  // reaped (or no longer ours)
            if (++e.second == 20) { ::kill(-e.first, SIGKILL); ::kill(e.first, SIGKILL); }
        }
        if (m_pids.isEmpty()) m_timer.stop();
    }
    QVector<QPair<pid_t, int>> m_pids;
    QTimer m_timer;
};
}

Pty::Pty(QObject *parent) : QObject(parent)
{
    // Poll for the child's exit from the start: a background job can keep the tty open
    // after the shell exits, so EOF alone is not a reliable signal.
    m_reaper = new QTimer(this);
    m_reaper->setInterval(150);
    connect(m_reaper, &QTimer::timeout, this, &Pty::reap);
    m_stopper = new QTimer(this);
    m_stopper->setInterval(2000);
    connect(m_stopper, &QTimer::timeout, this, [this] {
        if (++m_stopStep > 2) { m_stopper->stop(); return; }   // nothing more to be done
        signalAll(m_stopStep == 1 ? SIGHUP : SIGKILL);
    });
}

Pty::~Pty()
{
    kill();
}

bool Pty::start(const QString &program, const QStringList &args, const QString &cwd,
                int cols, int rows, const QStringList &env)
{
    if (m_pid > 0 || m_left > 0) return false;
    // Prepare everything before fork(): only async-signal-safe calls in the child.
    std::vector<QByteArray> argStore, envStore;
    argStore.push_back(program.toLocal8Bit());
    for (const QString &a : args) argStore.push_back(a.toLocal8Bit());
    for (const QString &e : env) envStore.push_back(e.toLocal8Bit());
    std::vector<char *> argv, envp;
    for (QByteArray &a : argStore) argv.push_back(a.data());
    argv.push_back(nullptr);
    for (QByteArray &e : envStore) envp.push_back(e.data());
    envp.push_back(nullptr);
    const QByteArray dir = cwd.toLocal8Bit();

    struct winsize ws = {};
    ws.ws_col = static_cast<unsigned short>(qMax(1, cols));
    ws.ws_row = static_cast<unsigned short>(qMax(1, rows));
    int fd = -1;
    const pid_t pid = forkpty(&fd, nullptr, nullptr, &ws);
    if (pid < 0) return false;
    if (pid == 0) {
        if (!dir.isEmpty() && chdir(dir.constData()) != 0) { /* stay in the inherited directory */ }
        signal(SIGPIPE, SIG_DFL);
        execvpe(argv[0], argv.data(), envp.data());
        _exit(127);
    }
    m_pid = pid;
    m_fd = fd;
    fcntl(m_fd, F_SETFL, fcntl(m_fd, F_GETFL) | O_NONBLOCK);
    fcntl(m_fd, F_SETFD, FD_CLOEXEC);
    m_notifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &Pty::onReadable);
    m_writeNotifier = new QSocketNotifier(m_fd, QSocketNotifier::Write, this);
    m_writeNotifier->setEnabled(false);
    connect(m_writeNotifier, &QSocketNotifier::activated, this, &Pty::onWritable);
    m_reaper->start();
    return true;
}

void Pty::onReadable()
{
    char buf[65536];
    QByteArray chunk;
    // Read a bounded amount per wake-up so heavy output can't starve the UI.
    for (int i = 0; i < 4; ++i) {
        const ssize_t n = ::read(m_fd, buf, sizeof buf);
        if (n > 0) { chunk.append(buf, int(n)); continue; }
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) break;
        // EOF / EIO: the terminal side is closed; the reaper will notice the exit.
        if (!chunk.isEmpty()) emit dataReceived(chunk);
        closeFd();
        reap();
        return;
    }
    if (!chunk.isEmpty()) emit dataReceived(chunk);
}

void Pty::write(const QByteArray &data)
{
    if (m_fd < 0 || data.isEmpty()) return;
    m_pendingWrite.append(data);
    onWritable();
}

// Writes as much as the pty accepts right now; the rest waits for the write notifier.
void Pty::onWritable()
{
    while (m_fd >= 0 && !m_pendingWrite.isEmpty()) {
        const ssize_t n = ::write(m_fd, m_pendingWrite.constData(), size_t(m_pendingWrite.size()));
        if (n > 0) { m_pendingWrite.remove(0, n); continue; }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) break;
        m_pendingWrite.clear();  // EIO etc.: the other side is gone
        break;
    }
    if (m_writeNotifier) m_writeNotifier->setEnabled(m_fd >= 0 && !m_pendingWrite.isEmpty());
}

void Pty::resize(int cols, int rows)
{
    if (m_fd < 0) return;
    struct winsize ws = {};
    ws.ws_col = static_cast<unsigned short>(qMax(1, cols));
    ws.ws_row = static_cast<unsigned short>(qMax(1, rows));
    ioctl(m_fd, TIOCSWINSZ, &ws);
}

void Pty::drain()
{
    if (m_fd < 0) return;
    char buf[65536];
    QByteArray chunk;
    for (;;) {
        const ssize_t n = ::read(m_fd, buf, sizeof buf);
        if (n > 0) { chunk.append(buf, int(n)); if (chunk.size() > 4 * 1024 * 1024) break; continue; }
        if (n < 0 && errno == EINTR) continue;
        break;
    }
    if (!chunk.isEmpty()) emit dataReceived(chunk);
}

void Pty::closeFd()
{
    if (m_notifier) { m_notifier->setEnabled(false); m_notifier->deleteLater(); m_notifier = nullptr; }
    if (m_writeNotifier) { m_writeNotifier->setEnabled(false); m_writeNotifier->deleteLater(); m_writeNotifier = nullptr; }
    m_pendingWrite.clear();
    if (m_fd >= 0) { ::close(m_fd); m_fd = -1; }
}

void Pty::reap()
{
    if (m_left > 0) {   // wait for the rest of what's being stopped
        if (m_stopper->isActive() && ::kill(-m_left, 0) == 0) return;
        m_left = -1;
        ended(m_leftCode);
        return;
    }
    if (m_pid <= 0) { m_reaper->stop(); return; }
    int status = 0;
    const pid_t r = waitpid(m_pid, &status, WNOHANG);
    if (r == 0) return;  // still running
    const pid_t group = m_pid;
    m_pid = -1;
    int code = -1;
    if (r > 0) code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    if (m_stopper->isActive() && ::kill(-group, 0) == 0) {
        m_left = group;
        m_leftCode = code;
        return;
    }
    ended(code);
}

void Pty::ended(int code)
{
    m_reaper->stop();
    m_stopper->stop();
    drain();  // show the last output before closing
    closeFd();
    emit finished(code);
}

void Pty::signalAll(int sig)
{
    const pid_t group = m_pid > 0 ? m_pid : m_left;
    if (group <= 0) return;
    const pid_t front = m_fd >= 0 ? tcgetpgrp(m_fd) : -1;
    if (front > 0 && front != group) ::kill(-front, sig);
    ::kill(-group, sig);
}

void Pty::stop()
{
    if (m_pid <= 0 || m_stopper->isActive()) return;
    m_stopStep = 0;
    signalAll(SIGINT);
    m_stopper->start();
}

QStringList Pty::workingDirs() const
{
    QStringList out;
    const pid_t front = m_fd >= 0 ? tcgetpgrp(m_fd) : -1;
    for (const pid_t p : {front, m_pid}) {
        if (p <= 0) continue;
        char buf[4096];
        const ssize_t n = ::readlink(("/proc/" + QByteArray::number(qint64(p)) + "/cwd").constData(), buf, sizeof buf);
        if (n <= 0) continue;
        const QString dir = QString::fromLocal8Bit(buf, int(n));
        if (!out.contains(dir)) out << dir;
    }
    return out;
}

void Pty::kill()
{
    m_reaper->stop();
    m_stopper->stop();
    if (m_left > 0) { ::kill(-m_left, SIGKILL); m_left = -1; }
    if (m_pid > 0) {
        const pid_t pid = m_pid;
        m_pid = -1;
        ::kill(-pid, SIGHUP);  // the shell leads its own session: hang up the whole group
        ::kill(pid, SIGHUP);
        BackgroundReaper::instance()->add(pid);
    }
    closeFd();
}

#include "moc_ptyprocess.cpp"
