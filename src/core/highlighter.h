#pragma once
#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QTextLayout>
#include <QVector>
#include <KSyntaxHighlighting/AbstractHighlighter>
#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/State>

namespace KSyntaxHighlighting { class Repository; }
class Document;

// Lazily highlights a Document line by line. A cached line is reused only if its text is
// unchanged and it was highlighted from the same start state, so edits stay local.
// Lines longer than kMaxHighlightChars are highlighted on a prefix only.
class Highlighter : public QObject, public KSyntaxHighlighting::AbstractHighlighter {
    Q_OBJECT
    Q_INTERFACES(KSyntaxHighlighting::AbstractHighlighter)
public:
    static constexpr int kMaxHighlightChars = 10000;
    explicit Highlighter(Document *doc, QObject *parent = nullptr);
    static KSyntaxHighlighting::Repository &repository();

    void setDefinitionForFile(const QString &path);
    void setDefinitionByName(const QString &name);
    QString definitionName() const;
    QString lineCommentMarker() const;
    QPair<QString, QString> blockCommentMarkers() const;

    // A run of characters with the same TokyoTheme::Role. Small, as a file has millions of them.
    struct Span { quint16 start; quint16 length; quint8 role; };
    const QVector<Span> &spans(int line);
    QVector<QTextLayout::FormatRange> formats(int line);   // the same, ready for a QTextLayout
    // For painting: getting far into a big file means highlighting everything before it, so
    // that is done in slices. advance() works for at most `ms` and says whether `line` is
    // ready; want() continues in the background and progressed() reports.
    bool ready(int line) const { return !definition().isValid() || m_valid > qMin(line, int(m_states.size()) - 1); }
    bool advance(int line, int ms);
    void want(int line);
    int highlightedLineCount() const { return m_counter; }

signals:
    void definitionChanged();
    void progressed();

protected:
    void applyFormat(int offset, int length, const KSyntaxHighlighting::Format &format) override;

private:
    void resetAll();
    void onLinesReplaced(int from, int removed, int inserted);
    void ensure(int line);
    void step();   // highlights line m_valid

    Document *m_doc;
    QVector<KSyntaxHighlighting::State> m_states;       // state at end of line i
    QVector<KSyntaxHighlighting::State> m_startStates;  // state line i was highlighted from
    QVector<bool> m_dirty;                              // text changed since last highlight
    QVector<QVector<Span>> m_spans;
    int m_valid = 0;        // lines [0, m_valid) are known up to date
    int m_counter = 0;
    int m_wanted = -1;
    QTimer m_slice;
    QElapsedTimer m_reported;
    QVector<Span> m_current;   // of the line being highlighted
    bool m_collecting = false;
};
