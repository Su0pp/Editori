#pragma once
#include <QObject>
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

    const QVector<QTextLayout::FormatRange> &formats(int line);
    int highlightedLineCount() const { return m_counter; }

signals:
    void definitionChanged();

protected:
    void applyFormat(int offset, int length, const KSyntaxHighlighting::Format &format) override;

private:
    void resetAll();
    void onLinesReplaced(int from, int removed, int inserted);
    void ensure(int line);

    Document *m_doc;
    QVector<KSyntaxHighlighting::State> m_states;       // state at end of line i
    QVector<KSyntaxHighlighting::State> m_startStates;  // state line i was highlighted from
    QVector<bool> m_dirty;                              // text changed since last highlight
    QVector<QVector<QTextLayout::FormatRange>> m_formats;
    int m_valid = 0;        // lines [0, m_valid) are known up to date
    int m_counter = 0;
    QVector<QTextLayout::FormatRange> *m_current = nullptr;
};
