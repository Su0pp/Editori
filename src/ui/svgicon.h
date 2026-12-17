#pragma once
#include <QQuickPaintedItem>
#include <QColor>

// Draws a single SVG path (24x24 viewBox) in one colour, antialiased.
class SvgIcon : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY changed)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY changed)
public:
    explicit SvgIcon(QQuickItem *parent = nullptr);
    QString path() const { return m_path; }
    void setPath(const QString &p);
    QColor color() const { return m_color; }
    void setColor(const QColor &c);
    void paint(QPainter *p) override;
signals:
    void changed();
private:
    QString m_path;
    QColor m_color{"#c0caf5"};
};
