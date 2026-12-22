#pragma once
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QVector>

class Document;

// Change markers for one document against a base text (the git index version).
class GitGutter : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject *document READ documentObject WRITE setDocumentObject NOTIFY documentChanged)
public:
    explicit GitGutter(QObject *parent = nullptr);
    QObject *documentObject() const;
    void setDocumentObject(QObject *o);
    // hasBase = false: untracked file or no repository, so no markers.
    void setBase(const QString &text, bool hasBase);
    const QStringList &base() const { return m_base; }   // split at every line break
    bool hasBase() const { return m_hasBase; }
    const QVector<int> &marks() const { return m_marks; }
    int markAt(int line) const { return m_marks.value(line, 0); }
    void recompute();

signals:
    void documentChanged();
    void marksChanged();

private:
    int m_generation = 0;
    bool m_inFlight = false;
    bool m_rerun = false;
    QPointer<Document> m_doc;
    QStringList m_base;
    bool m_hasBase = false;
    QVector<int> m_marks;
    QTimer m_timer;
};
