#pragma once
#include <QAbstractListModel>
#include <QColor>
#include <QVector>

class TerminalSession;

// The integrated terminal's tabs.
class TerminalList : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentChanged)
    Q_PROPERTY(QObject *current READ current NOTIFY currentChanged)
public:
    enum Roles { SessionRole = Qt::UserRole + 1, TitleRole, RunningRole };
    explicit TerminalList(QObject *parent = nullptr);
    ~TerminalList() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return m_sessions.size(); }
    int currentIndex() const { return m_current; }
    void setCurrentIndex(int i);
    QObject *current() const;
    Q_INVOKABLE QObject *sessionAt(int i) const;
    Q_INVOKABLE int newTerminal(const QString &cwd);
    void setColors(const QVector<QColor> &colors);
    void setShell(const QString &command) { m_shell = command; }   // empty: the login shell
    Q_INVOKABLE void close(int i);

signals:
    void countChanged();
    void currentChanged();

private:
    QVector<TerminalSession *> m_sessions;
    int m_current = -1;
    QString m_shell;
};
