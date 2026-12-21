#include "terminallist.h"
#include "terminalsession.h"
#include <QPointer>
#include <QTimer>

TerminalList::TerminalList(QObject *parent) : QAbstractListModel(parent) {}
TerminalList::~TerminalList() { qDeleteAll(m_sessions); }

int TerminalList::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : m_sessions.size(); }

QVariant TerminalList::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_sessions.size()) return {};
    TerminalSession *s = m_sessions.at(index.row());
    switch (role) {
    case SessionRole: return QVariant::fromValue<QObject *>(s);
    case Qt::DisplayRole: case TitleRole: return s->title();
    case RunningRole: return s->isRunning();
    default: return {};
    }
}

QHash<int, QByteArray> TerminalList::roleNames() const
{
    return {{SessionRole, "session"}, {TitleRole, "title"}, {RunningRole, "running"}};
}

void TerminalList::setCurrentIndex(int i)
{
    i = m_sessions.isEmpty() ? -1 : qBound(0, i, int(m_sessions.size()) - 1);
    if (i == m_current) return;
    m_current = i;
    emit currentChanged();
}

QObject *TerminalList::current() const { return sessionAt(m_current); }
QObject *TerminalList::sessionAt(int i) const { return i >= 0 && i < m_sessions.size() ? m_sessions.at(i) : nullptr; }

void TerminalList::setColors(const QVector<QColor> &colors)
{
    TerminalSession::setColors(colors);
    for (TerminalSession *s : std::as_const(m_sessions)) s->applyColors();
}

int TerminalList::newTerminal(const QString &cwd)
{
    auto *s = new TerminalSession;
    const int row = m_sessions.size();
    beginInsertRows({}, row, row);
    m_sessions.append(s);
    endInsertRows();
    auto refresh = [this, s](QVector<int> roles) {
        const int i = m_sessions.indexOf(s);
        if (i >= 0) emit dataChanged(index(i), index(i), roles);
    };
    connect(s, &TerminalSession::titleChanged, this, [refresh] { refresh({TitleRole}); });
    connect(s, &TerminalSession::runningChanged, this, [refresh] { refresh({RunningRole}); });
    // A shell that exits closes its tab (deferred: we are inside the session's signal).
    connect(s, &TerminalSession::finished, this, [this, s] {
        QPointer<TerminalSession> guard(s);
        QTimer::singleShot(0, this, [this, guard] {
            if (!guard) return;
            const int i = m_sessions.indexOf(guard.data());
            if (i >= 0) close(i);
        });
    });
    s->startShell(cwd, m_shell);
    emit countChanged();
    m_current = -2;
    setCurrentIndex(row);
    return row;
}

void TerminalList::close(int i)
{
    if (i < 0 || i >= m_sessions.size()) return;
    beginRemoveRows({}, i, i);
    TerminalSession *s = m_sessions.takeAt(i);
    endRemoveRows();
    s->terminate();
    s->deleteLater();
    emit countChanged();
    const int next = m_current > i ? m_current - 1 : qMin(m_current, int(m_sessions.size()) - 1);
    m_current = -2;
    setCurrentIndex(next);
}

#include "moc_terminallist.cpp"
