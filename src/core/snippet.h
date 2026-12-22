#pragma once
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QVector>
#include "textbuffer.h"

class Document;

// Text with places to fill in, written as in VS Code: $1, ${1:default}, ${1|one,two|}, $0 and $TM_FILENAME.
struct Snippet {
    struct Stop {
        int number = 0;
        int start = 0, end = 0;   // in text
        int parent = -1;          // the stop whose default this one is in
    };
    QString text;
    QVector<Stop> stops;          // in the order they are written
    // `variables` by name; one that isn't there gives its default, or nothing.
    static Snippet parse(const QString &body, const QHash<QString, QString> &variables = {});
};

// The places of a snippet that has just been put in a document, followed through edits. Tab goes from one to the next.
class SnippetRun : public QObject {
    Q_OBJECT
public:
    explicit SnippetRun(Document *doc);
    // Puts a snippet in the place of [a, b), indented like that line, and goes to its first stop.
    void insert(TextPos a, TextPos b, const Snippet &snippet);
    bool active() const { return !m_stops.isEmpty(); }
    // Tab / Shift+Tab. False if the caret is somewhere else, so the key means what it always does.
    bool step(int direction);
    void end();
    struct Place { TextPos a, b; int number; int parent; };
    const QVector<Place> &places() const { return m_stops; }
    int current() const { return m_current; }

signals:
    void changed();

private:
    void edited(TextPos a, TextPos b, TextPos e);
    void caretMoved();
    void go(int number);
    bool inCurrent(TextPos p) const;
    QVector<int> order() const;   // the numbers, 0 last

    Document *m_doc;
    QVector<Place> m_stops;
    int m_current = -1;
    bool m_busy = false;
};
