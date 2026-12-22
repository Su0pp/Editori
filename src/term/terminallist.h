#pragma once
#include <QAbstractListModel>
#include <QColor>
#include <QHash>
#include <QVector>
#include <functional>
#include "terminalsession.h"

// The integrated terminal's panes. A tab holds one or more of them side by side; the panes of a tab
// are neighbours in the list, and its first pane stands for the tab in the tab row.
class TerminalList : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentChanged)
    Q_PROPERTY(QObject *current READ current NOTIFY currentChanged)
    Q_PROPERTY(int currentTab READ currentTab NOTIFY currentChanged)       // tab id, -1 for none
    Q_PROPERTY(bool canSplit READ canSplit NOTIFY layoutsChanged)
    Q_PROPERTY(int currentPanes READ currentPanes NOTIFY layoutsChanged)   // in the current tab
public:
    enum Roles { SessionRole = Qt::UserRole + 1, TitleRole, RunningRole, TabRole, FirstRole, PanesRole, OffsetRole,
                 ShareRole, TabTitleRole, TabStateRole };
    static constexpr int kMaxPanes = 4;
    static constexpr double kMinShare = 0.12;
    explicit TerminalList(QObject *parent = nullptr);
    ~TerminalList() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return m_panes.size(); }
    int currentIndex() const { return m_current; }
    void setCurrentIndex(int i);
    QObject *current() const;
    int currentTab() const { return m_current >= 0 && m_current < m_panes.size() ? m_panes.at(m_current).tab : -1; }
    bool canSplit() const { return currentTab() >= 0 && paneCount(currentTab()) < kMaxPanes; }
    int currentPanes() const { return paneCount(currentTab()); }
    Q_INVOKABLE QObject *sessionAt(int i) const;
    Q_INVOKABLE int newTerminal(const QString &cwd);
    // A new shell beside pane `i`, in the same folder. -1 when the tab is full.
    Q_INVOKABLE int split(int i);
    // Runs a task in its own tab; the same `key` uses the same tab again. One that's still running is only shown.
    int runTask(const QString &key, const TerminalSession::Task &task);
    // Shows a tab, with the pane that was last used in it.
    Q_INVOKABLE void showTab(int tab);
    // Goes to the pane left (-1) or right (1) of the current one.
    Q_INVOKABLE void movePane(int step);
    // Moves the edge between pane `i` and the next one; `by` is a part of the whole width.
    Q_INVOKABLE void moveEdge(int i, double by);
    void setColors(const QVector<QColor> &colors);
    void setShell(const QString &command) { m_shell = command; }   // empty: the login shell
    void setResolver(TerminalSession::Resolver r);
    Q_INVOKABLE void close(int i);
    Q_INVOKABLE void closeTab(int tab);
    Q_INVOKABLE void restartTask(int tab);
    Q_INVOKABLE void stopTask(int tab);

signals:
    void countChanged();
    void currentChanged();
    void layoutsChanged();
    void taskEnded(int tab, const QString &title, const QString &state, int exitCode);

private:
    struct Pane {
        TerminalSession *session;
        int tab;
        double share;
        QString task;   // key, for a task
    };
    int insert(int row, int tab, double share, const QString &task = {});
    void changed();     // panes, shares or tabs moved: every row may read differently
    void select(int row);
    int paneCount(int tab) const;
    int firstOf(int tab) const;
    int shownOf(int tab) const;   // the pane last used in a tab
    TerminalSession *taskIn(int tab) const;
    int rowOf(const TerminalSession *s) const;

    QVector<Pane> m_panes;
    QHash<int, TerminalSession *> m_last;   // tab -> pane last used
    int m_current = -1;
    int m_nextTab = 1;
    QString m_shell;
    TerminalSession::Resolver m_resolver;
};
