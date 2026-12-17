#pragma once
#include <QObject>
#include <QPointer>
#include <QRegularExpression>
#include <QVector>
#include "textbuffer.h"

class Document;

struct TextRange {
    TextPos a, b;
    bool operator==(const TextRange &o) const { return a == o.a && b == o.b; }
};

struct SearchQuery {
    QString pattern;
    bool caseSensitive = false;
    bool wholeWord = false;
    bool regex = false;
    // Returns an invalid expression (and sets *error for bad regexes) when unusable.
    QRegularExpression compile(QString *error) const;
};

// Non-empty matches of re in line, as (column, length), at most cap.
QVector<QPair<int, int>> findInLine(const QString &line, const QRegularExpression &re, int cap);
// Expands $0/$&, $1..$99, $$ and \n \t \\ for regex replacements; plain text otherwise.
QString expandReplacement(const QRegularExpressionMatch &m, const QString &replacement, bool regex);

// Tracks every match of a query in one Document and drives find/replace on it.
class FindController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject *document READ documentObject WRITE setDocumentObject NOTIFY documentChanged)
    Q_PROPERTY(QString pattern READ pattern WRITE setPattern NOTIFY queryChanged)
    Q_PROPERTY(bool caseSensitive READ caseSensitive WRITE setCaseSensitive NOTIFY queryChanged)
    Q_PROPERTY(bool wholeWord READ wholeWord WRITE setWholeWord NOTIFY queryChanged)
    Q_PROPERTY(bool regex READ regex WRITE setRegex NOTIFY queryChanged)
    Q_PROPERTY(bool active READ isActive WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(int count READ count NOTIFY matchesChanged)
    Q_PROPERTY(int current READ current NOTIFY matchesChanged)
    Q_PROPERTY(bool limited READ isLimited NOTIFY matchesChanged)
    Q_PROPERTY(QString error READ error NOTIFY matchesChanged)
    Q_PROPERTY(bool scanning READ isScanning NOTIFY scanningChanged)

public:
    static constexpr int kMaxMatches = 20000;
    static constexpr int kQueryBudgetMs = 40;  // time spent synchronously before continuing in slices
    static constexpr int kEditBudgetMs = 10;
    static constexpr int kSliceMs = 8;

    explicit FindController(QObject *parent = nullptr);

    QObject *documentObject() const;
    void setDocumentObject(QObject *o);
    void setQuery(const SearchQuery &q);
    QString pattern() const { return m_query.pattern; }
    void setPattern(const QString &p) { SearchQuery q = m_query; q.pattern = p; setQuery(q); }
    bool caseSensitive() const { return m_query.caseSensitive; }
    void setCaseSensitive(bool b) { SearchQuery q = m_query; q.caseSensitive = b; setQuery(q); }
    bool wholeWord() const { return m_query.wholeWord; }
    void setWholeWord(bool b) { SearchQuery q = m_query; q.wholeWord = b; setQuery(q); }
    bool regex() const { return m_query.regex; }
    void setRegex(bool b) { SearchQuery q = m_query; q.regex = b; setQuery(q); }
    bool isActive() const { return m_active; }
    void setActive(bool a);

    int count() const { return m_matches.size(); }
    int current() const;  // 1-based index of the match equal to the primary selection, 0 if none
    bool isLimited() const { return m_limited; }
    bool isScanning() const { return m_scanLine >= 0; }
    QString error() const { return m_error; }
    const QVector<TextRange> &matches() const { return m_matches; }
    // Index range [first, second) of matches starting on lines [firstLine, lastLine].
    QPair<int, int> matchesInLines(int firstLine, int lastLine) const;

    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void replaceCurrent(const QString &replacement);
    Q_INVOKABLE int replaceAll(const QString &replacement);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void rescan();
    // Remember where the caret was when the find bar opened; typing searches from there.
    Q_INVOKABLE void markOrigin();
    Q_INVOKABLE void jumpFromOrigin();

signals:
    void documentChanged();
    void queryChanged();
    void activeChanged();
    void matchesChanged();
    void scanningChanged();

private:
    void onEdited();
    void startScan(int budgetMs);
    void runSlice(int generation, int budgetMs);
    void ensureComplete();  // finishes a running or pending scan synchronously
    void select(int index);
    QString replacementFor(const TextRange &r, const QString &replacement) const;

    QPointer<Document> m_doc;
    SearchQuery m_query;
    QRegularExpression m_re;
    QVector<TextRange> m_matches;
    QString m_error;
    bool m_limited = false;
    bool m_active = true;
    TextPos m_origin;
    QVector<TextRange> m_pending;  // matches found so far by the running scan
    int m_scanLine = -1;           // next line to scan, -1 when idle
    int m_scanGen = 0;
    bool m_stale = false;          // document changed while inactive
    bool m_pendingLimited = false;
};
