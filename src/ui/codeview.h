#pragma once
#include <QQuickPaintedItem>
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
class QTextLayout;

// Custom code editor surface: paints only visible lines, handles VS Code-style
// keyboard and mouse input on top of a Document.
class CodeView : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QObject *document READ documentObject WRITE setDocumentObject NOTIFY documentChanged)
    Q_PROPERTY(QObject *highlighter READ highlighterObject WRITE setHighlighterObject NOTIFY highlighterChanged)
    Q_PROPERTY(qreal fontSize READ fontSize WRITE setFontSize NOTIFY fontChanged)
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
    Q_INVOKABLE bool runAction(const QString &name);
    Q_INVOKABLE void ensureCursorVisible();
    QObject *findController() const;
    QObject *gitGutter() const;
    void setGitGutter(QObject *o);
    QObject *diffInfo() const;
    void setDiffInfo(QObject *o);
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

protected:
    void keyPressEvent(QKeyEvent *e) override;
    void inputMethodEvent(QInputMethodEvent *e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery q) const override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void focusInEvent(QFocusEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;
    void geometryChange(const QRectF &n, const QRectF &o) override;

private:
    enum DragMode { DragNone, DragChar, DragWord, DragLine };
    struct LineLayout { QString text; std::unique_ptr<QTextLayout> layout; };

    void updateMetrics();
    void invalidateLayouts();
    QTextLayout *layoutFor(int line);
    qreal textLeft() const { return m_gutterWidth; }
    qreal xForPos(TextPos p);
    TextPos posAt(QPointF pt);
    void restartBlink();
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

    QPointer<Document> m_doc;
    QVector<Cursor> m_saved{Cursor{}};  // this view's cursors while another view owns the doc
    int m_savedPrimary = 0;
    QPointer<Highlighter> m_hl;
    QPointer<FindController> m_find;
    QPointer<QObject> m_gutter;   // GitGutter
    bool m_keepViewOnReset = false;
    QPointer<QObject> m_diff;     // DiffInfo for read-only diff documents
    QFont m_font;
    qreal m_baseFontSize = 11;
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
