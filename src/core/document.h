#pragma once
#include <QObject>
#include <QVector>
#include <functional>
#include "textbuffer.h"

struct TextRange;
class SnippetRun;

struct Cursor {
    TextPos pos;          // caret
    TextPos anchor;       // selection anchor (== pos when no selection)
    int preferredCol = -1; // visual column kept across vertical moves
    bool hasSelection() const { return pos != anchor; }
    TextPos start() const { return pos < anchor ? pos : anchor; }
    TextPos end() const { return pos < anchor ? anchor : pos; }
    bool operator==(const Cursor &o) const { return pos == o.pos && anchor == o.anchor; }
};

class Document : public QObject {
    Q_OBJECT
public:
    enum Move { Left, Right, Up, Down, WordLeft, WordRight, LineStart, LineEnd,
                DocStart, DocEnd, PageUp, PageDown };
    Q_ENUM(Move)

    explicit Document(QObject *parent = nullptr);

    const TextBuffer &buffer() const { return m_buf; }
    QString text() const { return m_buf.toPlainText(); }
    void setText(const QString &text);
    int lineCount() const { return m_buf.lineCount(); }
    const QString &line(int i) const { return m_buf.line(i); }

    int tabWidth() const { return m_tabWidth; }
    void setTabWidth(int w) { setIndent(m_insertSpaces, w); }
    bool insertSpaces() const { return m_insertSpaces; }
    void setIndent(bool spaces, int width);
    int visualCol(int line, int col) const;
    int colForVisual(int line, int vcol) const;
    void setPageLines(int n) { m_pageLines = qMax(1, n); }

    const QVector<Cursor> &cursors() const { return m_cursors; }
    int primaryIndex() const { return m_primary; }
    const Cursor &primary() const { return m_cursors.at(m_primary); }
    void setCursors(const QVector<Cursor> &cursors, int primary = -1);
    void setCursor(TextPos p);
    void addCursor(TextPos p);
    void moveCursors(Move m, bool select);
    void selectAll();
    void selectWordAt(TextPos p, bool add = false);
    void selectLines(int fromLine, int toLine);
    void addCursorAtNextOccurrence();
    void addCursorAbove();
    void addCursorBelow();
    void collapseToPrimary();
    QString selectedText() const;
    QPair<int, int> wordRange(int line, int col) const;

    // Editing
    void type(const QString &text);
    void newline();
    void backspace();
    void del();
    void paste(const QString &text);
    void deleteSelections();
    // Replaces sorted, non-overlapping ranges with texts as one undo step.
    void replaceRanges(const QVector<TextRange> &ranges, const QStringList &texts);
    static TextPos posAfterText(TextPos a, const QString &text) { return posAfter(a, text); }
    void indent();
    void outdent();
    void toggleLineComment(const QString &marker);
    void moveLines(int direction);
    void duplicateLines(int direction);
    void deleteLines();
    QString indentUnit() const { return m_insertSpaces ? QString(m_tabWidth, QLatin1Char(' ')) : QStringLiteral("\t"); }
    bool autoClosing() const { return m_autoClose; }
    void setAutoClosing(bool on) { m_autoClose = on; }

    // History
    bool canUndo() const { return m_undoPos > 0; }
    bool canRedo() const { return m_undoPos < m_undo.size(); }
    void undo();
    void redo();
    bool isModified() const { return m_undoPos != m_savedPos; }
    void markSaved();
    void markUnsaved();   // the text isn't what's on disk, and no undoing makes it so

    // The view whose cursors currently live in this document (others keep their own).
    bool isReadOnly() const { return m_readOnly; }
    void setReadOnly(bool ro) { m_readOnly = ro; }

    SnippetRun *snippetRun() const { return m_snippetRun; }   // the snippet being filled in

    QObject *cursorOwner() const { return m_cursorOwner; }
    void setCursorOwner(QObject *o) { m_cursorOwner = o; }
    static TextPos mapThroughEdit(TextPos p, TextPos a, TextPos b, TextPos e);

    static bool isWordChar(QChar c) { return c.isLetterOrNumber() || c == QLatin1Char('_'); }

signals:
    void reset();
    void linesReplaced(int from, int removedCount, int insertedCount);
    // [a, b) was replaced by text now spanning [a, e).
    void textEdited(TextPos a, TextPos b, TextPos e);
    void contentsChanged();
    void cursorsChanged();
    void modifiedChanged(bool modified);
    void indentChanged();

protected:
    enum Kind { KindOther, KindTyping, KindDelete };
    struct Edit { TextPos a, b; QString text; int caretBack = 0; int anchorBack = -1; };
    struct Op { TextPos at; QString removed; QString inserted; };
    struct Group { QVector<Op> ops; QVector<Cursor> before, after; int primaryBefore = 0, primaryAfter = 0; Kind kind = KindOther; qint64 time = 0; };

    // Applies one edit per cursor (edits[i] belongs to m_cursors[i]); records undo.
    void applyEdits(const QVector<Edit> &edits, Kind kind);
    // Applies arbitrary sorted, non-overlapping edits and maps every cursor through them.
    void applyRaw(const QVector<Edit> &edits, Kind kind, const QVector<Cursor> *explicitAfter = nullptr);
    void pushGroup(Group &g, Kind kind);
    QVector<QPair<int, int>> lineBlocks() const;
    TextPos stepBack(TextPos p, int n) const { for (int i = 0; i < n; ++i) p = prevCharPos(p); return p; }
    void editEach(const std::function<Edit(const Cursor &)> &f, Kind kind);
    void normalize();
    TextPos moved(const Cursor &c, Move m, int &preferredCol) const;
    TextPos prevCharPos(TextPos p) const;
    TextPos nextCharPos(TextPos p) const;
    static TextPos posAfter(TextPos a, const QString &text);
    static TextPos shifted(TextPos p, TextPos b, TextPos e);
    void setModifiedState(bool before);

    TextBuffer m_buf;
    QVector<Cursor> m_cursors;
    int m_primary = 0;
    int m_tabWidth = 4;
    bool m_insertSpaces = true;
    int m_pageLines = 30;
    QVector<Group> m_undo;
    int m_undoPos = 0;
    int m_savedPos = 0;
    bool m_breakMerge = false;
    bool m_autoClose = true;
    QObject *m_cursorOwner = nullptr;
    bool m_readOnly = false;
    SnippetRun *m_snippetRun;
};
