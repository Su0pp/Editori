#pragma once
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

// Commands a project offers: its own list (.editori/tasks.json), VS Code's (.vscode/tasks.json), and what its
// build files suggest. They are found by reading files only; nothing is run to find them.
namespace Tasks {
struct Task {
    QString id;        // the same task the next time the list is made
    QString slot;      // which terminal tab it runs in
    QString name;      // "npm: dev"
    QString command;   // for the shell; ${file} and the like have become variables in `env`
    QString shown;     // the command to show people
    QString dir;
    QMap<QString, QString> env;
    QString problem;   // why it can't be run, if it can't
};

// Where the editor is, for ${file} and the like.
struct Context {
    QString root;
    QString file;      // empty when there's none on disk
    int line = 1;      // 1-based
};

// One folder's tasks. `error` gets a sentence when a tasks.json can't be read.
QVector<Task> find(const QString &dir, const Context &ctx, QString *error);
// Runs the open file itself, if it's of a kind that can be. Empty id otherwise.
Task forFile(const Context &ctx);

QString shellQuote(const QString &s);
// JSON with comments and trailing commas, as editors write it, to plain JSON. Line numbers stay.
QByteArray plainJson(const QByteArray &text);
// Fills in ${file} and the like. For a shell command (`env` given) each becomes a quoted variable of that
// environment, so that no file name can be read as part of the command. Otherwise the values are put in as
// they are. Names it doesn't know go to `unknown`; ${HOME}-style ones are the shell's and stay.
QString fillIn(const QString &text, const Context &ctx, const QString &dir, QMap<QString, QString> *env, QStringList *unknown);
// Gives tasks that would be mistaken for each other ids of their own.
void tellApart(QVector<Task> &tasks);
}
