#pragma once
#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QVector>

class OpenFile;

// Snippets in VS Code's file format, for a language ("python.json") or for all ("*.code-snippets", whose entries
// may name their languages in "scope"). They come from Editori itself, ~/.config/Editori/snippets, and the opened
// folder's .vscode and .editori/snippets.
class Snippets : public QObject {
    Q_OBJECT
public:
    struct Entry { QString prefix, name, body, detail; bool builtIn = false; };
    explicit Snippets(QObject *parent = nullptr) : QObject(parent) {}

    void setRoot(const QString &path) { m_root = path; m_checked = 0; }
    // The ones for a file's language: the project's first, then the user's, then Editori's.
    QVector<Entry> forFile(const OpenFile *f);
    static QStringList languagesOf(const OpenFile *f);   // names it goes by, best first
    // The values of $TM_FILENAME and the like.
    static QHash<QString, QString> variables(const OpenFile *f, const QString &root);
    static QString userDir();
    // Adds one to a file without disturbing what's there. An error to show, or empty.
    static QString add(const QString &path, const QString &name, const QString &prefix, const QString &body);
    static QString escaped(const QString &text);   // as a snippet that gives just this text

signals:
    void failed(const QString &message);

private:
    struct Loaded { QDateTime time; qint64 size = -1; QVector<QPair<QStringList, Entry>> entries; };   // scope, entry
    const Loaded &load(const QString &path);
    QString m_root;
    QHash<QString, Loaded> m_files;
    QStringList m_paths;      // that there are, best first
    qint64 m_checked = 0;     // when they were last looked for
};
