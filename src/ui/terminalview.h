#pragma once
#include <QElapsedTimer>
#include <QFont>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QTimer>

#include "termlinks.h"

class TerminalSession;

// Paints a TerminalSession's cell grid and turns keyboard/mouse input into terminal input.
class TerminalView : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QObject *session READ sessionObject WRITE setSessionObject NOTIFY sessionChanged)
    Q_PROPERTY(qreal baseFontSize READ baseFontSize WRITE setBaseFontSize)
    Q_PROPERTY(qreal scrollSpeed MEMBER m_scrollSpeed)
    Q_PROPERTY(qreal fontSize READ fontSize WRITE setFontSize NOTIFY fontChanged)
    Q_PROPERTY(int scrollOffset READ scrollOffset WRITE setScrollOffset NOTIFY scrollChanged)
    Q_PROPERTY(int scrollbackLines READ scrollbackLines NOTIFY scrollChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(bool autoResize READ autoResize WRITE setAutoResize NOTIFY autoResizeChanged)
    // Alt+Left/Right go to the pane beside this one instead of to the shell.
    Q_PROPERTY(bool inSplit MEMBER m_inSplit NOTIFY inSplitChanged)
    // What the pointer is on, if it can be opened: how to, and where it is drawn.
    Q_PROPERTY(QString linkHint READ linkHint NOTIFY linkChanged)
    Q_PROPERTY(QRectF linkRect READ linkRect NOTIFY linkChanged)
    Q_PROPERTY(QColor linkColor MEMBER m_linkColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor cursorColor MEMBER m_cursorColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor selectionColor MEMBER m_selectionColor NOTIFY colorsChanged)
public:
    static constexpr int kWheelLines = 6;
    explicit TerminalView(QQuickItem *parent = nullptr);

    QObject *sessionObject() const;
    void setSessionObject(QObject *o);
    qreal fontSize() const { return m_font.pointSizeF(); }
    void setFontSize(qreal s);
    qreal baseFontSize() const { return m_baseFontSize; }
    void setBaseFontSize(qreal s) { m_baseFontSize = s; setFontSize(s); }
    int scrollOffset() const { return m_scroll; }
    void setScrollOffset(int lines);
    int scrollbackLines() const;
    bool hasSelection() const { return m_selActive && m_selA != m_selB; }

    Q_INVOKABLE void copySelection();
    Q_INVOKABLE void paste();
    Q_INVOKABLE QString selectedText() const;
    Q_INVOKABLE void clearScrollPosition() { setScrollOffset(0); }
    // Pixel rectangle of a screen cell (whole pixels), for drawing and tests.
    QRectF cellRect(int row, int col, int width = 1) const;
    // Off while the panel animates or is hidden, so the pty is only resized at settled sizes.
    bool autoResize() const { return m_autoResize; }
    void setAutoResize(bool on);

    QString linkHint() const;
    QRectF linkRect() const;

    void paint(QPainter *p) override;

signals:
    void sessionChanged();
    void fontChanged();
    void scrollChanged();
    void selectionChanged();
    void colorsChanged();
    void autoResizeChanged();
    void inSplitChanged();
    void linkChanged();
    void paneRequested(int step);
    void fileRequested(const QString &path, int line, int col);   // 1-based, 0 when not known
    void urlRequested(const QString &url);

protected:
    bool event(QEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    void hoverEnterEvent(QHoverEvent *e) override { hoverMoveEvent(e); }
    void hoverMoveEvent(QHoverEvent *e) override;
    void hoverLeaveEvent(QHoverEvent *e) override;
    void inputMethodEvent(QInputMethodEvent *e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery q) const override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void mouseUngrabEvent() override { m_linkPressed = m_selecting = false; }
    void wheelEvent(QWheelEvent *e) override;
    void geometryChange(const QRectF &n, const QRectF &o) override;
    void focusInEvent(QFocusEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;

private:
    struct Pos { int line; int col; bool operator==(const Pos &o) const { return line == o.line && col == o.col; }
                 bool operator!=(const Pos &o) const { return !(*this == o); }
                 bool operator<(const Pos &o) const { return line < o.line || (line == o.line && col < o.col); } };
    void updateMetrics();
    void fitSession();
    Pos posAt(QPointF pt) const;   // line = absolute (scrollback + screen) index
    int sourceRow(int viewRow) const { return viewRow - m_scroll; }
    bool isSelected(int absLine, int col) const;
    static bool isAppShortcut(const QKeyEvent *e);
    // Draws Powerline caps, block elements and box-drawing lines to fill the cell exactly.
    // Returns false for characters that should be drawn from the font.
    static bool drawBuiltinGlyph(QPainter *p, uint cp, const QRectF &r, const QColor &fg);
    void selectWord(Pos p);

    // A link in the output, in cells [from, to) that may run over several lines.
    struct Found {
        TermLinks::Link link;
        QString path;       // for a file: the one that exists
        Pos from{0, 0}, to{0, 0};
        bool valid = false;
    };
    Found linkAt(QPointF pt) const;
    bool linksActive(Qt::KeyboardModifiers mods) const;
    void updateLink(Qt::KeyboardModifiers mods);

    QPointer<TerminalSession> m_session;
    Found m_link;
    bool m_linkArmed = false;       // Ctrl is down: a click opens it
    bool m_linkPressed = false;
    QElapsedTimer m_linkOpened;     // a double click opens it once
    bool m_hovering = false;
    bool m_linkStale = true;        // what's under the pointer may have changed though it hasn't moved
    Pos m_linkCell{-1, -1};         // where m_link was looked for
    QPointF m_hoverPos;
    QTimer m_linkTimer;             // looks again after new output
    bool m_inSplit = false;
    QColor m_linkColor{"#7dcfff"};
    QFont m_font;
    qreal m_cw = 8, m_lh = 18, m_ascent = 12;
    static constexpr qreal kPad = 10;
    int m_scroll = 0;
    bool m_autoResize = true;
    bool m_selActive = false;
    bool m_selecting = false;
    Pos m_selA{0, 0}, m_selB{0, 0};
    QElapsedTimer m_clickTimer;
    int m_clickCount = 0;
    QPointF m_clickPos;
    bool m_cursorOn = true;
    QTimer m_blink;
    qreal m_baseFontSize = 10.5;
    qreal m_scrollSpeed = 1.0;
    qreal m_wheelRest = 0;   // part of a line not scrolled yet
    QColor m_cursorColor{"#7aa2f7"};
    QColor m_selectionColor{"#2e3c64"};
};
