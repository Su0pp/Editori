#include "gitgutter.h"
#include "document.h"
#include "linediff.h"
#include <QCoreApplication>
#include <QPointer>
#include <QThreadPool>

GitGutter::GitGutter(QObject *parent) : QObject(parent)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(200);
    connect(&m_timer, &QTimer::timeout, this, &GitGutter::recompute);
}

QObject *GitGutter::documentObject() const { return m_doc; }

void GitGutter::setDocumentObject(QObject *o)
{
    auto *d = qobject_cast<Document *>(o);
    if (d == m_doc) return;
    if (m_doc) disconnect(m_doc, nullptr, this, nullptr);
    m_doc = d;
    if (m_doc) connect(m_doc, &Document::contentsChanged, &m_timer, qOverload<>(&QTimer::start));
    emit documentChanged();
    recompute();
}

void GitGutter::setBase(const QString &text, bool hasBase)
{
    m_hasBase = hasBase;
    QString t = text;
    t.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    m_base = hasBase ? t.split(QLatin1Char('\n')) : QStringList();
    recompute();
}

void GitGutter::recompute()
{
    m_timer.stop();
    const int gen = ++m_generation;   // any result still in flight is now stale
    if (!m_doc || !m_hasBase) {
        if (!m_marks.isEmpty()) { m_marks.clear(); emit marksChanged(); }
        return;
    }
    // The diff can take a while on big, very different files: run it on the pool and
    // deliver on the GUI thread, dropping it if the gutter is gone or a newer run started.
    // One diff at a time per gutter: while one runs, further edits only ask for one more run.
    if (m_inFlight) { m_rerun = true; return; }
    m_inFlight = true;
    const QStringList base = m_base, lines = m_doc->buffer().lines();
    QPointer<GitGutter> self(this);
    QThreadPool::globalInstance()->start([self, gen, base, lines] {
        QVector<int> marks = gutterMarks(base, lines);
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, gen, marks = std::move(marks)] {
            if (!self) return;
            self->m_inFlight = false;
            if (gen == self->m_generation) {
                self->m_marks = marks;
                emit self->marksChanged();
            }
            if (self->m_rerun || gen != self->m_generation) { self->m_rerun = false; self->recompute(); }
        }, Qt::QueuedConnection);
    });
}

#include "moc_gitgutter.cpp"
