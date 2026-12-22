#pragma once
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>
#include <QVector>

class GitRepo;
class OpenFile;

// Who last changed each line of the current file. Follows edits, and asks git again once they settle.
class GitBlame : public QObject {
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(QObject *file READ file NOTIFY changed)
public:
    explicit GitBlame(QObject *parent = nullptr);
    void setEnabled(bool on);
    void setFile(OpenFile *f, GitRepo *repo);
    int revision() const { return m_revision; }
    QObject *file() const;
    // {text, oid, rel, orig} for a line; empty when there's nothing to say. oid is empty for uncommitted lines.
    Q_INVOKABLE QVariantMap at(int line) const;
    void reload();   // after a commit, checkout...

signals:
    void changed();

private:
    struct Commit { QString oid, author, summary, rel, orig; qint64 when = 0; };   // rel, orig: the file's names then
    void ask();
    void clear();

    QPointer<OpenFile> m_file;
    QPointer<GitRepo> m_repo;
    bool m_enabled = true;
    QVector<int> m_lines;        // index into m_commits, -1 for lines not committed yet
    QVector<Commit> m_commits;
    QTimer m_timer;
    int m_generation = 0, m_revision = 0;
};
