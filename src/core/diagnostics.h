#pragma once
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QVector>
#include "textbuffer.h"

class Document;

struct Diagnostic {
    enum Severity { Error = 1, Warning = 2, Info = 3, Hint = 4 };
    TextPos a, b;
    int severity = Error;
    QString message, source, code;
    QJsonObject raw;   // as the server sent it, to ask for fixes
};

// Problems reported for one document. Ranges follow edits until the server reports again.
class Diagnostics : public QObject {
    Q_OBJECT
public:
    explicit Diagnostics(QObject *parent = nullptr) : QObject(parent) {}
    void setDocument(Document *d);
    void set(QVector<Diagnostic> items);
    const QVector<Diagnostic> &items() const { return m_items; }
    QVector<Diagnostic> at(TextPos p) const;
    // Most severe problem starting on a line, or 0.
    int severityOnLine(int line) const;

signals:
    void changed();

private:
    void reindex() const;
    QPointer<Document> m_doc;
    QVector<Diagnostic> m_items;   // sorted by start
    mutable QHash<int, int> m_lines;
    mutable bool m_stale = false;   // m_lines is rebuilt when next asked for
};
