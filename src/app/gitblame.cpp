#include "gitblame.h"
#include "document.h"
#include "gitlog.h"
#include "gitrepo.h"
#include "openfile.h"
#include <QHash>

static constexpr int kMaxLines = 50000;

GitBlame::GitBlame(QObject *parent) : QObject(parent)
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &GitBlame::ask);
}

QObject *GitBlame::file() const { return m_file; }

void GitBlame::clear()
{
    ++m_generation;
    m_timer.stop();
    m_lines.clear();
    m_commits.clear();
    ++m_revision;
    emit changed();
}

void GitBlame::setEnabled(bool on)
{
    if (on == m_enabled) return;
    m_enabled = on;
    clear();
    if (on) reload();
}

void GitBlame::setFile(OpenFile *f, GitRepo *repo)
{
    if (f && (f->isDiff() || f->isImage() || f->isUntitled())) f = nullptr;
    if (f == m_file && repo == m_repo) return;
    if (m_file) disconnect(m_file->doc(), nullptr, this, nullptr);
    m_file = f;
    m_repo = repo;
    clear();
    if (!f) return;
    connect(f->doc(), &Document::linesReplaced, this, [this](int from, int removed, int inserted) {
        ++m_generation;   // an answer on its way is about the text before this
        m_timer.start(1500);
        if (from + removed > m_lines.size()) return;
        m_lines.remove(from, removed);
        m_lines.insert(from, inserted, -1);
        ++m_revision;
        emit changed();
    });
    connect(f->doc(), &Document::reset, this, [this] { clear(); m_timer.start(200); });
    reload();
}

void GitBlame::reload() { if (m_enabled && m_file) m_timer.start(150); }

void GitBlame::ask()
{
    if (!m_enabled || !m_file || !m_repo || !m_repo->isRepo() || m_repo->headOid().isEmpty() || m_file->doc()->lineCount() > kMaxLines) return;
    const QString rel = m_repo->relativePath(m_file->path());
    const QString status = m_repo->fileStatus(rel);
    if (rel.isEmpty() || status == QLatin1String("U") || status == QLatin1String("A") || status == QLatin1String("C")) return;
    const int gen = ++m_generation;
    m_repo->read({QStringLiteral("blame"), QStringLiteral("--porcelain"), QStringLiteral("--contents"), QStringLiteral("-"), QStringLiteral("--"), rel},
                 m_file->fileBytes(), [this, gen, guard = QPointer<GitBlame>(this)](bool ok, const QByteArray &out) {
        if (!guard || gen != m_generation || !ok) return;
        QVector<int> lines;
        QVector<Commit> commits;
        QHash<QByteArray, int> known;
        int current = -1;
        for (const QByteArray &l : out.split('\n')) {
            if (l.startsWith('\t')) { lines << (current >= 0 && commits.at(current).oid.isEmpty() ? -1 : current); continue; }
            const int sp = l.indexOf(' ');
            const QByteArray key = l.left(sp);
            if (key.size() >= 40) {   // SHA-1 or SHA-256
                if (!known.contains(key)) {
                    known.insert(key, commits.size());
                    commits << Commit{key.count('0') == key.size() ? QString() : QString::fromLatin1(key), {}, {}, {}, {}, 0};
                }
                current = known.value(key);
            } else if (current >= 0) {
                Commit &c = commits[current];
                if (key == "author") c.author = QString::fromUtf8(l.mid(sp + 1));
                else if (key == "author-time") c.when = l.mid(sp + 1).toLongLong();
                else if (key == "filename") c.rel = QString::fromUtf8(l.mid(sp + 1));
                else if (key == "previous") c.orig = QString::fromUtf8(l.mid(l.indexOf(' ', sp + 1) + 1));
                else if (key == "summary") c.summary = QString::fromUtf8(l.mid(sp + 1));
            }
        }
        m_lines = lines;
        m_commits = commits;
        ++m_revision;
        emit changed();
    }, QStringLiteral("blame"));
}

QVariantMap GitBlame::at(int line) const
{
    if (line < 0 || line >= m_lines.size()) return {};
    const int c = m_lines.at(line);
    if (c < 0) return {{QStringLiteral("text"), tr("Not committed yet")}, {QStringLiteral("oid"), QString()}};
    const Commit &k = m_commits.at(c);
    return {{QStringLiteral("text"), k.author + QStringLiteral(", ") + agoText(k.when) + QStringLiteral("  ·  ") + k.summary}, {QStringLiteral("oid"), k.oid},
            {QStringLiteral("rel"), k.rel}, {QStringLiteral("orig"), k.orig == k.rel ? QString() : k.orig}};
}

#include "moc_gitblame.cpp"
