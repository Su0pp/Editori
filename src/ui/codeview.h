#pragma once
#include "colorliterals.h"
#include "painteditem.h"
#include <QFont>
#include <QPointer>
#include <QTimer>
#include <QElapsedTimer>
#include <unordered_map>
#include <memory>
#include "document.h"

class Highlighter;
class FindController;
class GitGutter;
class DiffInfo;
class Diagnostics;
class Conflicts;
class QTextLayout;

// Custom code editor surface: paints only visible lines, handles VS Code-style
// keyboard and mouse input on top of a Document.
class CodeView;

// The carets, apart from the text: they blink, and the text shouldn't be painted again for that.
class CaretLayer : public QQuickItem {
public:
    explicit CaretLayer(CodeView *view);
protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
private:
    CodeView *m_view;
};

class CodeView : public PaintedItem {
    Q_OBJECT
    Q_PROPERTY(QObject *document READ documentObject WRITE setDocumentObject NOTIFY documentChanged)
    Q_PROPERTY(QObject *highlighter READ highlighterObject WRITE setHighlighterObject NOTIFY highlighterChanged)
    Q_PROPERTY(qreal fontSize READ fontSize WRITE setFontSize NOTIFY fontChanged)
    // What Ctrl+0 goes back to; setting it also sets fontSize.
    Q_PROPERTY(qreal baseFontSize READ baseFontSize WRITE setBaseFontSize)
    Q_PROPERTY(qreal lineSpacing READ lineSpacing WRITE setLineSpacing NOTIFY fontChanged)
    Q_PROPERTY(qreal scrollSpeed MEMBER m_scrollSpeed)
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY fontChanged)
    Q_PROPERTY(qreal contentY READ contentY WRITE setContentY NOTIFY contentYChanged)
    Q_PROPERTY(qreal contentX READ contentX WRITE setContentX NOTIFY contentXChanged)
    Q_PROPERTY(qreal contentHeight READ contentHeight NOTIFY contentSizeChanged)
    Q_PROPERTY(qreal contentWidth READ contentWidth NOTIFY contentSizeChanged)
    Q_PROPERTY(qreal textAreaWidth READ textAreaWidth NOTIFY contentSizeChanged)
    Q_PROPERTY(qreal lineHeight READ lineHeight NOTIFY fontChanged)
    Q_PROPERTY(int cursorLine READ cursorLine NOTIFY cursorInfoChanged)
    Q_PROPERTY(int cursorColumn READ cursorColumn NOTIFY cursorInfoChanged)
    Q_PROPERTY(int cursorCount READ cursorCount NOTIFY cursorInfoChanged)
    Q_PROPERTY(int selectedChars READ selectedChars NOTIFY cursorInfoChanged)
    Q_PROPERTY(QColor textColor MEMBER m_textColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor lineNumberColor MEMBER m_lineNumberColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor currentLineNumberColor MEMBER m_currentLineNumberColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor currentLineColor MEMBER m_currentLineColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor selectionColor MEMBER m_selectionColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor caretColor MEMBER m_caretColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor indentGuideColor MEMBER m_indentGuideColor NOTIFY colorsChanged)
    Q_PROPERTY(QObject *findController READ findController WRITE setFindController NOTIFY findControllerChanged)
    Q_PROPERTY(QObject *gitGutter READ gitGutter WRITE setGitGutter NOTIFY gitGutterChanged)
    Q_PROPERTY(QObject *diagnostics READ diagnostics WRITE setDiagnostics NOTIFY diagnosticsChanged)
    // While a completion list is showing, its navigation keys go to popupKey() instead of the text.
    // Off: keys for commands (undo, comment, move line…) are left to the window, where they can be changed.
    Q_PROPERTY(bool swatches READ swatches WRITE setSwatches NOTIFY swatchesChanged)   // a square before each colour
    Q_PROPERTY(bool commandKeys MEMBER m_commandKeys)
    Q_PROPERTY(bool popupOpen MEMBER m_popupOpen NOTIFY popupOpenChanged)
    Q_PROPERTY(QObject *conflicts READ conflicts WRITE setConflicts NOTIFY conflictsChanged)
    Q_PROPERTY(int hoveredLine READ hoveredLine NOTIFY hoveredLineChanged)   // under the pointer, or -1
    Q_PROPERTY(QObject *diffInfo READ diffInfo WRITE setDiffInfo NOTIFY diffInfoChanged)

public:
    explicit CodeView(QQuickItem *parent = nullptr);
    ~CodeView() override;

    QObject *documentObject() const { return m_doc; }
    void setDocumentObject(QObject *o);
    QObject *highlighterObject() const;
    void setHighlighterObject(QObject *o);

    qreal fontSize() const { return m_font.pointSizeF(); }
    void setFontSize(qreal s);
    qreal baseFontSize() const { return m_baseFontSize; }
    void setBaseFontSize(qreal s);
    qreal lineSpacing() const { return m_lineSpacing; }
    void setLineSpacing(qreal s);
    QString fontFamily() const { return m_font.family(); }
    void setFontFamily(const QString &f);
    qreal contentY() const { return m_contentY; }
    void setContentY(qreal y);
    qreal contentX() const { return m_contentX; }
    void setContentX(qreal x);
    qreal contentHeight() const;
    qreal contentWidth() const;
    qreal textAreaWidth() const { return width() - textLeft(); }
    qreal lineHeight() const { return m_lineHeight; }
    int cursorLine() const;
    int cursorColumn() const;
    int cursorCount() const { return m_doc ? int(viewCursors().size()) : 0; }
    int selectedChars() const;

    void paint(QPainter *p) override;

    Q_INVOKABLE void zoom(int steps);
    Q_INVOKABLE void resetZoom();
    Q_INVOKABLE void goToLine(int line);
    Q_INVOKABLE void goToPosition(int line, int column);
    // Selects text on one line (columns are character offsets) and centres it.
    Q_INVOKABLE void selectRange(int line, int column, int length);
    // Text of the primary selection if it is on one line (to prefill find), else empty.
    Q_INVOKABLE QString singleLineSelection() const;
    // Named editor commands for the command palette (undo, toggleComment, ...).
    // Puts the caret and scroll position back where a saved session had them.
    Q_INVOKABLE void restoreView(int line, int column, qreal y);
    Q_INVOKABLE bool runAction(const QString &name);
    Q_INVOKABLE void ensureCursorVisible();
    QObject *findController() const;
    QObject *gitGutter() const;
    void setGitGutter(QObject *o);
    QObject *diffInfo() const;
    void setDiffInfo(QObject *o);
    QObject *conflicts() const;
    void setConflicts(QObject *o);
    int hoveredLine() const { return m_hoveredLine; }
    // Lines the primary selection covers: {from, to, any}.
    Q_INVOKABLE QVariantMap selectedLines() const;
    QObject *diagnostics() const;
    void setDiagnostics(QObject *o);
    bool swatches() const { return m_swatches; }
    void setSwatches(bool on);
    // Writes another colour in the place of one that was clicked, in the same notation. `at` comes from swatchClicked().
    Q_INVOKABLE bool setColorAt(const QVariantMap &at, const QColor &color);
    // How a colour would be written there.
    Q_INVOKABLE QString colorText(const QVariantMap &at, const QColor &color) const;
    // Where a character sits in this item (0-based line and character offset).
    Q_INVOKABLE QRectF rectAt(int line, int col);
    QVector<QRectF> caretRects();   // the ones showing right now
    QColor caretColor() const { return m_caretColor; }
    Q_INVOKABLE int caretLine() const { return m_doc ? viewPrimary().pos.line : 0; }
    Q_INVOKABLE int caretColumn() const { return m_doc ? viewPrimary().pos.col : 0; }
    // Problems under a character: [{message, source, severity}], worst first.
    Q_INVOKABLE QVariantList problemsAt(int line, int col) const;
    void setFindController(QObject *o);
    // Make this view's cursors the document's live cursors (done on focus).
    Q_INVOKABLE void claimCursors();
    bool ownsCursors() const { return m_doc && m_doc->cursorOwner() == this; }

signals:
    void documentChanged();
    void highlighterChanged();
    void fontChanged();
    void contentYChanged();
    void contentXChanged();
    void contentSizeChanged();
    void cursorInfoChanged();
    void colorsChanged();
    void findControllerChanged();
    void gitGutterChanged();
    void diffInfoChanged();
    void diagnosticsChanged();
    void popupOpenChanged();
    void conflictsChanged();
    void hoveredLineChanged();
    void swatchesChanged();
    void swatchClicked(const QVariantMap &at, const QColor &color, const QRectF &rect);
    void changeBarClicked(int line, qreal x, qreal y);   // the coloured bar beside a changed line
    void typed(const QString &text);          // typed by the user, after it was inserted
    void completionRequested();
    void popupKey(int key);
    void escapePressed();
    void definitionRequested();               // Ctrl+click; the caret is already there
    void hoverAt(int line, int col, const QRectF &wordRect);   // the mouse rests on a word
    void hoverEnded();

protected:
    void keyPressEvent(QKeyEvent *e) override;
    void inputMethodEvent(QInputMethodEvent *e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery q) const override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void hoverMoveEvent(QHoverEvent *e) override;
    void hoverLeaveEvent(QHoverEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void focusInEvent(QFocusEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;
    void geometryChange(const QRectF &n, const QRectF &o) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;

private:
    enum DragMode { DragNone, DragChar, DragWord, DragLine };
    struct LineLayout { QString text; std::unique_ptr<QTextLayout> layout; QVector<ColorLiteral> colors; };

    void updateMetrics();
    QVector<TextPos> bracketPair();   // {open, close} around the caret's bracket, or empty
    void invalidateLayouts();
    QTextLayout *layoutFor(int line);
    qreal textLeft() const { return m_gutterWidth; }
    qreal xForPos(TextPos p);
    TextPos posAt(QPointF pt);
    void restartBlink();
    void update() { PaintedItem::update(); if (m_carets) m_carets->update(); }
    friend class CaretLayer;
    void scrollToTarget(qreal y, bool smooth);
    void onSmoothTick();
    void onAutoScroll();
    void extendDrag(QPointF pt);
    void copy(bool cut);
    void pasteClipboard(bool selectionClipboard = false);
    void updateSelectionClipboard();
    void recomputeLongestLine();
    void emitCursorInfo();
    const QVector<Cursor> &viewCursors() const { return ownsCursors() ? m_doc->cursors() : m_saved; }
    const Cursor &viewPrimary() const;
    void releaseDocument();
    void endHover();
    void setHoveredLine(int line);
    bool onChangeBar(QPointF pt, int line) const;
    void setLink(TextPos a, int length);
    qreal swatchSize() const { return qRound(m_lineHeight * 0.52); }

    QPointer<Document> m_doc;
    QVector<Cursor> m_saved{Cursor{}};  // this view's cursors while another view owns the doc
    int m_savedPrimary = 0;
    QPointer<Highlighter> m_hl;
    QPointer<FindController> m_find;
    QPointer<QObject> m_gutter;   // GitGutter
    bool m_keepViewOnReset = false;
    QPointer<QObject> m_diff;     // DiffInfo for read-only diff documents
    QPointer<QObject> m_diags;    // Diagnostics
    QPointer<Conflicts> m_conflicts;
    int m_hoveredLine = -1;
    bool m_popupOpen = false;
    bool m_swatches = false;
    qreal m_swatchRoom = 0;   // the most any line seen so far needed
    QRectF swatchRect(int line, const ColorLiteral &c);
    const ColorLiteral *swatchAt(QPointF pt, int *line);
    bool m_commandKeys = true;
    QTimer m_hoverTimer;
    QPointF m_hoverPt;
    QRectF m_hoverRect;           // word a hover was announced for
    TextPos m_link;               // word underlined while Ctrl is held
    int m_linkLength = 0;
    QFont m_font;
    qreal m_baseFontSize = 11;
    qreal m_lineSpacing = 1.45;
    qreal m_scrollSpeed = 1.0;
    QVector<TextPos> m_brackets;
    TextPos m_bracketsFor;
    bool m_bracketsValid = false;
    bool m_bracketsWaiting = false;
    bool m_plainLayouts = false;   // some cached layouts were made before their line was highlighted
    qreal m_lineHeight = 20;
    qreal m_charWidth = 8;
    qreal m_ascentPad = 0;
    qreal m_gutterWidth = 56;
    qreal m_contentY = 0;
    qreal m_contentX = 0;
    qreal m_targetY = 0;
    int m_longestLine = 0;
    std::unordered_map<int, LineLayout> m_layouts;

    bool m_caretVisible = true;
    CaretLayer *m_carets = nullptr;
    QTimer m_blink;
    QTimer m_smooth;
    QTimer m_autoScroll;

    DragMode m_drag = DragNone;
    Cursor m_dragOrigin;
    QVector<Cursor> m_dragBase;   // other cursors kept during Alt+drag
    QPointF m_lastMouse;
    QElapsedTimer m_clickTimer;
    QPointF m_clickPos;
    int m_clickCount = 0;
    QString m_lineCopy;           // text of last "copy whole line" (VS Code behaviour)

    QColor m_textColor{"#c0caf5"};
    QColor m_lineNumberColor{"#3b4261"};
    QColor m_currentLineNumberColor{"#a9b1d6"};
    QColor m_currentLineColor{"#1e2030"};
    QColor m_selectionColor{"#33467c"};
    QColor m_caretColor{"#c0caf5"};
    QColor m_indentGuideColor{"#292e42"};

    static constexpr int kMaxPaintedChars = 10000;
    static constexpr qreal kWheelLines = 6.0;      // lines per mouse-wheel notch
    static constexpr qreal kTouchpadScale = 2.4;   // touchpad pixel multiplier
};
