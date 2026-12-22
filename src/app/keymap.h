#pragma once
#include <QMap>
#include <QObject>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

// Which keys run which command. Main.qml says what commands there are and their usual keys; what the user
// changed is kept in ~/.config/Editori/shortcuts.json as {"command id": ["Ctrl+K", …]}.
class KeyMap : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap keys READ keys NOTIFY changed)       // id -> ["Ctrl+P"]
    Q_PROPERTY(QVariantMap labels READ labels NOTIFY changed)   // id -> "Ctrl+P / F1", for reading
    Q_PROPERTY(QVariantMap hints READ hints NOTIFY changed)     // id -> " (Ctrl+P)", to end a tooltip with
    Q_PROPERTY(QStringList altered READ altered NOTIFY changed) // ids whose keys aren't the usual ones
public:
    explicit KeyMap(QObject *parent = nullptr);

    // [{id, title, keys, where}]; `where` is always, all, app, editor, terminal
    Q_INVOKABLE void setCommands(const QVariantList &commands);
    QVariantMap keys() const { return m_keys; }
    QVariantMap labels() const { return m_labels; }
    QVariantMap hints() const { return m_hints; }
    QStringList altered() const;

    // The pressed keys as text, or empty while only Ctrl, Shift… are down.
    Q_INVOKABLE static QString describe(int key, int modifiers);
    // Why these keys can't be a shortcut, or empty.
    Q_INVOKABLE static QString objection(const QString &keys);
    Q_INVOKABLE static QString label(const QString &keys);
    // Gives a command these keys (all of them), taking them from commands that would answer to them too.
    // Returns the titles of those.
    Q_INVOKABLE QStringList assign(const QString &id, const QStringList &keys);
    Q_INVOKABLE void reset(const QString &id);
    Q_INVOKABLE void resetAll();
    static QString filePath();

signals:
    void changed();
    void failed(const QString &message);

private:
    struct Command { QString id, title, where; QStringList usual; };
    void rebuild();
    void load();
    void save();
    static bool overlap(const QString &a, const QString &b);
    QStringList keysOf(const Command &c) const { return m_mine.value(c.id, c.usual); }

    QVector<Command> m_commands;
    QMap<QString, QStringList> m_mine;
    QVariantMap m_keys, m_labels, m_hints;
};
