#include "terminallist.h"
#include <QPointer>
#include <QTimer>

TerminalList::TerminalList(QObject *parent) : QAbstractListModel(parent) {}
TerminalList::~TerminalList() { for (const Pane &p : std::as_const(m_panes)) delete p.session; }

int TerminalList::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : m_panes.size(); }

QVariant TerminalList::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_panes.size()) return {};
    const int row = index.row();
    const Pane &p = m_panes.at(row);
    switch (role) {
    case SessionRole: return QVariant::fromValue<QObject *>(p.session);
    case Qt::DisplayRole: case TitleRole: return p.session->title();
    case RunningRole: return p.session->isRunning();
    case TabRole: return p.tab;
    case FirstRole: return firstOf(p.tab) == row;
    case PanesRole: return paneCount(p.tab);
    case ShareRole: return p.share;
    case OffsetRole: {
        double x = 0;
        for (int i = firstOf(p.tab); i < row; ++i) x += m_panes.at(i).share;
        return x;
    }
    case TabTitleRole: return m_panes.at(shownOf(p.tab)).session->title();
    case TabStateRole: { const TerminalSession *t = taskIn(p.tab); return t ? t->taskState() : QString(); }
    default: return {};
    }
}

QHash<int, QByteArray> TerminalList::roleNames() const
{
    return {{SessionRole, "session"}, {TitleRole, "title"}, {RunningRole, "running"}, {TabRole, "tab"}, {FirstRole, "first"},
            {PanesRole, "panes"}, {OffsetRole, "offset"}, {ShareRole, "share"}, {TabTitleRole, "tabTitle"}, {TabStateRole, "tabState"}};
}

int TerminalList::paneCount(int tab) const
{
    int n = 0;
    for (const Pane &p : m_panes) n += p.tab == tab;
    return n;
}

int TerminalList::firstOf(int tab) const
{
    for (int i = 0; i < m_panes.size(); ++i) if (m_panes.at(i).tab == tab) return i;
    return -1;
}

int TerminalList::shownOf(int tab) const
{
    const int i = rowOf(m_last.value(tab));
    return i >= 0 ? i : firstOf(tab);
}

int TerminalList::rowOf(const TerminalSession *s) const
{
    for (int i = 0; s && i < m_panes.size(); ++i) if (m_panes.at(i).session == s) return i;
    return -1;
}

TerminalSession *TerminalList::taskIn(int tab) const
{
    for (const Pane &p : m_panes) if (p.tab == tab && !p.task.isEmpty()) return p.session;
    return nullptr;
}

void TerminalList::changed()
{
    if (!m_panes.isEmpty()) emit dataChanged(index(0), index(m_panes.size() - 1));
    emit layoutsChanged();
}

void TerminalList::select(int row)
{
    m_current = row;
    if (row >= 0) m_last.insert(m_panes.at(row).tab, m_panes.at(row).session);
    changed();
    emit currentChanged();
}

void TerminalList::setCurrentIndex(int i)
{
    i = m_panes.isEmpty() ? -1 : qBound(0, i, int(m_panes.size()) - 1);
    if (i != m_current) select(i);
}

void TerminalList::showTab(int tab)
{
    const int row = shownOf(tab);
    if (row >= 0) setCurrentIndex(row);
}

void TerminalList::movePane(int step)
{
    const int to = m_current + step;
    if (to >= 0 && to < m_panes.size() && m_panes.at(to).tab == currentTab()) setCurrentIndex(to);
}

void TerminalList::moveEdge(int i, double by)
{
    if (i < 0 || i + 1 >= m_panes.size() || m_panes.at(i).tab != m_panes.at(i + 1).tab) return;
    double &a = m_panes[i].share, &b = m_panes[i + 1].share;
    const double least = qMin(kMinShare, qMin(a, b));
    const double d = qBound(least - a, by, b - least);
    if (d == 0) return;
    a += d;
    b -= d;
    changed();
}

QObject *TerminalList::current() const { return sessionAt(m_current); }
QObject *TerminalList::sessionAt(int i) const { return i >= 0 && i < m_panes.size() ? m_panes.at(i).session : nullptr; }

void TerminalList::setColors(const QVector<QColor> &colors)
{
    TerminalSession::setColors(colors);
    for (const Pane &p : std::as_const(m_panes)) p.session->applyColors();
}

void TerminalList::setResolver(TerminalSession::Resolver r)
{
    m_resolver = std::move(r);
    for (const Pane &p : std::as_const(m_panes)) p.session->setResolver(m_resolver);
}

int TerminalList::insert(int row, int tab, double share, const QString &task)
{
    auto *s = new TerminalSession;
    s->setResolver(m_resolver);
    beginInsertRows({}, row, row);
    m_panes.insert(row, {s, tab, share, task});
    if (m_current >= row) ++m_current;
    endInsertRows();
    auto refresh = [this, s](QVector<int> roles) {
        const int i = rowOf(s);
        if (i < 0) return;
        emit dataChanged(index(i), index(i), roles);
        const int f = firstOf(m_panes.at(i).tab);   // the tab shows this too
        emit dataChanged(index(f), index(f), {TabTitleRole, TabStateRole});
    };
    connect(s, &TerminalSession::titleChanged, this, [refresh] { refresh({TitleRole}); });
    connect(s, &TerminalSession::runningChanged, this, [refresh] { refresh({RunningRole}); });
    // A shell that exits closes its pane (deferred: we are inside the session's signal). A task stays.
    const auto closeLater = [this, s] {
        QPointer<TerminalSession> guard(s);
        QTimer::singleShot(0, this, [this, guard] { if (guard) close(rowOf(guard.data())); });
    };
    connect(s, &TerminalSession::closeRequested, this, closeLater);
    connect(s, &TerminalSession::finished, this, [this, s, closeLater] {
        if (!s->isTask()) { closeLater(); return; }
        const int i = rowOf(s);
        if (i >= 0) emit taskEnded(m_panes.at(i).tab, s->title(), s->taskState(), s->exitCode());
    });
    return row;
}

int TerminalList::newTerminal(const QString &cwd)
{
    const int row = insert(m_panes.size(), m_nextTab++, 1.0);
    m_panes.at(row).session->startShell(cwd, m_shell);
    emit countChanged();
    select(row);
    return row;
}

int TerminalList::split(int i)
{
    if (i < 0 || i >= m_panes.size() || paneCount(m_panes.at(i).tab) >= kMaxPanes) return -1;
    const QStringList dirs = m_panes.at(i).session->workingDirs();   // the shell's own is last
    const int tab = m_panes.at(i).tab;
    const double share = 1.0 / (paneCount(tab) + 1);   // the same room for each again
    for (Pane &p : m_panes) if (p.tab == tab) p.share = share;
    const int row = insert(i + 1, tab, share);
    m_panes.at(row).session->startShell(dirs.isEmpty() ? QString() : dirs.last(), m_shell);
    emit countChanged();
    select(row);
    return row;
}

int TerminalList::runTask(const QString &key, const TerminalSession::Task &task)
{
    int row = -1;
    for (int i = 0; i < m_panes.size() && row < 0; ++i) if (m_panes.at(i).task == key) row = i;
    const bool fresh = row < 0;
    if (fresh) row = insert(m_panes.size(), m_nextTab++, 1.0, key);
    TerminalSession *s = m_panes.at(row).session;
    if (!s->isRunning()) s->startTask(task);
    if (fresh) emit countChanged();
    select(row);
    return row;
}

void TerminalList::restartTask(int tab)
{
    if (TerminalSession *s = taskIn(tab)) s->restartTask();
}

void TerminalList::stopTask(int tab)
{
    if (TerminalSession *s = taskIn(tab)) s->stopTask();
}

void TerminalList::close(int i)
{
    if (i < 0 || i >= m_panes.size()) return;
    const Pane gone = m_panes.at(i);
    const int first = firstOf(gone.tab);
    beginRemoveRows({}, i, i);
    m_panes.removeAt(i);
    endRemoveRows();
    if (m_last.value(gone.tab) == gone.session) m_last.remove(gone.tab);
    // Its neighbour takes over the room.
    const int heir = i > first ? i - 1 : i < m_panes.size() && m_panes.at(i).tab == gone.tab ? i : -1;
    if (heir >= 0) m_panes[heir].share += gone.share;
    gone.session->terminate();
    gone.session->deleteLater();
    int next = m_current;
    if (m_current > i) --next;
    else if (m_current == i) {
        if (heir >= 0) next = heir;
        else next = m_panes.isEmpty() ? -1 : shownOf(m_panes.at(qMin(i, int(m_panes.size()) - 1)).tab);
    }
    emit countChanged();
    select(next);
}

void TerminalList::closeTab(int tab)
{
    // The one in use last, so that the panes before it don't each become the current one.
    for (int i = m_panes.size() - 1; i >= 0; --i) if (m_panes.at(i).tab == tab && i != m_current) close(i);
    const int i = firstOf(tab);
    if (i >= 0) close(i);
}

#include "moc_terminallist.cpp"
