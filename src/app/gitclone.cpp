#include "gitclone.h"
#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <unistd.h>

GitClone::GitClone(QObject *parent) : QObject(parent) {}

GitClone::~GitClone()
{
    if (!m_process) return;
    m_process->disconnect(this);
    m_process->terminate();   // so that git can clean up
    if (!m_process->waitForFinished(2000)) m_process->kill();
}

QString GitClone::address(const QString &typed)
{
    QString s = typed.trimmed();
    if (s.startsWith(QLatin1String("git clone "))) s = s.mid(10).trimmed();   // copied from a page's instructions
    static const QRegularExpression shorthand(QStringLiteral("^[A-Za-z0-9][\\w.-]*/[\\w.-]+$"));
    if (shorthand.match(s).hasMatch()) return QStringLiteral("https://github.com/") + s;
    static const QRegularExpression page(QStringLiteral("^(https?://(?:www\\.)?(?:github\\.com|codeberg\\.org)/[^/\\s]+/[^/\\s?#]+)[/?#].*$"));
    if (const auto m = page.match(s); m.hasMatch()) return m.captured(1);
    if (s.startsWith(QLatin1String("~/"))) return QDir::homePath() + s.mid(1);
    return s;
}

QString GitClone::folderName(const QString &typed)
{
    QString s = address(typed);
    if (s.contains(QLatin1Char('\n'))) return {};
    while (s.endsWith(QLatin1Char('/'))) s.chop(1);
    if (s.endsWith(QLatin1String("/.git"))) s.chop(5);
    const int cut = int(qMax(s.lastIndexOf(QLatin1Char('/')), s.lastIndexOf(QLatin1Char(':'))));
    if (cut < 0) return {};
    s = s.mid(cut + 1);
    if (s.endsWith(QLatin1String(".git"))) s.chop(4);
    s = QUrl::fromPercentEncoding(s.toUtf8());
    if (s.isEmpty() || s.startsWith(QLatin1Char('.')) || s.startsWith(QLatin1Char('-')) || s.contains(QLatin1Char('/'))) return {};
    return s;
}

QString GitClone::fromClipboard()
{
    const QString s = QGuiApplication::clipboard()->text().trimmed();
    static const QRegularExpression clear(QStringLiteral("^(?:git clone )?(?:(?:https?|ssh|git)://\\S+/\\S+\\.git/?|[\\w.-]+@[\\w.-]+:\\S+|https?://(?:www\\.)?(?:github\\.com|gitlab\\.com|codeberg\\.org)/[^/\\s]+/[^/\\s]+/?)$"));
    return s.size() < 500 && clear.match(s).hasMatch() ? s : QString();
}

QString GitClone::place(const QString &openFolder) const
{
    const QString last = QSettings().value(QStringLiteral("cloneInto")).toString();
    if (!last.isEmpty() && QFileInfo(last).isDir()) return last;
    return openFolder.isEmpty() ? QDir::homePath() : QFileInfo(openFolder).path();
}

void GitClone::fail(const QString &why)
{
    m_error = why;
    emit changed();
}

bool GitClone::start(const QString &typed, const QString &into)
{
    if (m_process) return false;
    m_error.clear();
    const QString from = address(typed), name = folderName(typed);
    if (from.isEmpty()) { fail(tr("Type or paste the repository's address.")); return false; }
    if (name.isEmpty()) { fail(tr("That doesn't look like a repository's address.")); return false; }
    const QString git = QStandardPaths::findExecutable(QStringLiteral("git"));
    if (git.isEmpty()) { fail(tr("git isn't installed.")); return false; }
    if (!QFileInfo(into).isDir()) { fail(tr("%1 isn't a folder.").arg(into)); return false; }
    m_target = QDir(into).filePath(name);
    if (QFileInfo::exists(m_target) && !(QFileInfo(m_target).isDir() && QDir(m_target).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))) {
        fail(tr("There is already a “%1” in that folder.").arg(name));
        return false;
    }
    m_line.clear();
    m_said.clear();
    m_step = tr("Connecting");
    m_progress = -1;
    m_cancelled = false;
    auto *p = new QProcess(this);
    m_process = p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));   // nobody would see it ask
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    p->setProcessEnvironment(env);
    p->setChildProcessModifier([] { ::setsid(); });
    p->setWorkingDirectory(into);
    p->setStandardOutputFile(QProcess::nullDevice());
    connect(p, &QProcess::readyReadStandardError, this, &GitClone::read);
    const auto ended = [this, p](bool ok) {
        if (m_process != p) return;
        read();
        m_process = nullptr;
        p->deleteLater();
        if (ok) {
            QSettings().setValue(QStringLiteral("cloneInto"), QFileInfo(m_target).path());
            emit changed();
            emit done(m_target);
        } else if (m_cancelled) {
            emit changed();
        } else {
            if (!m_line.trimmed().isEmpty()) m_said << QString::fromUtf8(m_line).trimmed();
            QStringList why;
            for (const QString &l : std::as_const(m_said))
                if (l.startsWith(QLatin1String("fatal: ")) || l.startsWith(QLatin1String("error: ")) || l.startsWith(QLatin1String("ssh: ")) || l.contains(QLatin1String("Permission denied"))
                    || l.contains(QLatin1String("Host key verification"))) why << l;
            QString text = why.isEmpty() ? m_said.value(m_said.size() - 1, tr("git stopped without saying why.")) : why.first();
            if (text.contains(QLatin1String("terminal prompts disabled")) || text.contains(QLatin1String("Authentication failed")))
                text = tr("The repository doesn't exist, or it's private and git has no login saved for it.");
            for (const char *lead : {"fatal: ", "error: "}) if (text.startsWith(QLatin1String(lead))) text = text.mid(7);
            fail(text);
        }
    };
    connect(p, &QProcess::finished, this, [ended](int code, QProcess::ExitStatus st) { ended(st == QProcess::NormalExit && code == 0); });
    connect(p, &QProcess::errorOccurred, this, [this, ended](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        m_said << tr("git could not be started");
        ended(false);
    });
    p->start(git, {QStringLiteral("clone"), QStringLiteral("--progress"), QStringLiteral("--"), from, m_target});
    emit changed();
    return true;
}

void GitClone::cancel()
{
    if (!m_process) return;
    m_cancelled = true;
    m_process->terminate();
}

// "Receiving objects:  42% (420/1000), 1.2 MiB\r": each update overwrites the line before it.
void GitClone::read()
{
    if (!m_process) return;
    m_line += m_process->readAllStandardError();
    static const QRegularExpression percent(QStringLiteral("^(?:remote: )?([A-Z][\\w ]+):\\s+(\\d+)% "));
    bool moved = false;
    for (;;) {
        qsizetype end = 0;
        while (end < m_line.size() && m_line.at(end) != '\r' && m_line.at(end) != '\n') ++end;
        if (end == m_line.size()) break;
        const QString line = QString::fromUtf8(m_line.left(end)).trimmed();
        m_line.remove(0, end + 1);
        if (const auto m = percent.match(line); m.hasMatch()) {
            m_step = m.captured(1);
            m_progress = m.captured(2).toInt() / 100.0;
            moved = true;
        } else if (!line.isEmpty()) {
            m_said << line;
            if (m_said.size() > 200) m_said.removeFirst();
        }
    }
    if (moved) emit changed();
}

#include "moc_gitclone.cpp"
