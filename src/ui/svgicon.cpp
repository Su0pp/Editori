#include "svgicon.h"
#include <QPainter>
#include <QSvgRenderer>

SvgIcon::SvgIcon(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    setImplicitSize(18, 18);
}

void SvgIcon::setPath(const QString &p) { if (p == m_path) return; m_path = p; emit changed(); update(); }
void SvgIcon::setColor(const QColor &c) { if (c == m_color) return; m_color = c; emit changed(); update(); }

void SvgIcon::paint(QPainter *p)
{
    if (m_path.isEmpty()) return;
    const QString svg = QStringLiteral(
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'>"
        "<path fill='%1' fill-opacity='%2' fill-rule='evenodd' d='%3'/></svg>")
        .arg(m_color.name(QColor::HexRgb)).arg(m_color.alphaF()).arg(m_path);
    QSvgRenderer r(svg.toUtf8());
    p->setRenderHint(QPainter::Antialiasing);
    r.render(p, QRectF(0, 0, width(), height()));
}

#include "moc_svgicon.cpp"
