#pragma once
#include <QImage>
#include <QPointer>
#include "painteditem.h"

class CodeView;

// The whole file at a glance beside a CodeView: coloured dashes for the code, plus marks for
// git changes, problems and search matches. Click or drag to scroll.
class MiniMap : public PaintedItem {
    Q_OBJECT
    Q_PROPERTY(QObject *view READ viewObject WRITE setViewObject NOTIFY viewChanged)
    Q_PROPERTY(QColor sliderColor MEMBER m_sliderColor NOTIFY colorsChanged)
public:
    static constexpr qreal kLine = 3;    // height of a line of code
    static constexpr qreal kChar = 1.1;  // width of a character

    explicit MiniMap(QQuickItem *parent = nullptr);
    QObject *viewObject() const;
    void setViewObject(QObject *o);
    void paint(QPainter *p) override;

    // How far the map itself is scrolled, when the file is taller than it.
    qreal offset() const;
    QRectF slider() const;   // the part that's on screen

signals:
    void viewChanged();
    void colorsChanged();

protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void hoverEnterEvent(QHoverEvent *e) override;
    void hoverLeaveEvent(QHoverEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;

    void itemChange(ItemChange change, const ItemChangeData &data) override;

private:
    void rewatch();
    void redraw() { m_stale = true; update(); }
    void drawLines(QPainter *p, int first, int last, qreal off);
    QImage m_strip;           // the lines from m_stripFirst on, drawn once: scrolling only moves them
    int m_stripFirst = 0, m_stripLast = -1;
    bool m_stale = true;
    QPointer<CodeView> m_view;
    QList<QMetaObject::Connection> m_watch;
    QColor m_sliderColor{"#3b4261"};
    qreal m_grab = 0;
    bool m_dragging = false;
    bool m_hover = false;
};
