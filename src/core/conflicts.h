#pragma once
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>
#include <QVector>

class Document;

// The conflicts a merge left in a document, found by their markers.
class Conflicts : public QObject {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY changed)
public:
    struct Region {
        int start, base, mid, end;   // the marker lines; base is -1 without a "|||||||" part
        bool unclear;                // more than one "=======" inside: which one divides it can't be told
        QString ours, theirs;        // what the markers call the two sides
    };
    enum Part { None, Marker, Ours, Base, Theirs };
    explicit Conflicts(Document *doc, QObject *parent = nullptr);
    // Any line that looks like it belongs to a conflict, whole or not.
    static bool hasLeftovers(const QStringList &lines);
    static QVector<Region> find(const QStringList &lines);

    int count() const { return m_regions.size(); }
    int revision() const { return m_revision; }
    const QVector<Region> &regions() const { return m_regions; }
    Part partAt(int line) const;
    Q_INVOKABLE QVariantMap at(int i) const;       // {line, ours, theirs, unclear}
    Q_INVOKABLE void resolve(int i, const QString &keep);   // "ours", "theirs" or "both"
    Q_INVOKABLE int next(int line, int direction) const;    // line of the next conflict, wrapping; -1 if none
    void refresh();

signals:
    void changed();

private:
    QPointer<Document> m_doc;
    QVector<Region> m_regions;
    QTimer m_timer;
    int m_revision = 0;
};
