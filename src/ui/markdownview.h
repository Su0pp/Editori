#pragma once
#include <QHash>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFrame>
#include <QTimer>
#include <QVariantMap>
#include <memory>
#include "markdown.h"

class QTextTable;
class Document;

// A Markdown document the way it reads. Follows the text of a Document as it's written.
class MarkdownView : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QObject *document READ documentObject WRITE setDocumentObject NOTIFY documentChanged)
    Q_PROPERTY(bool active READ isActive WRITE setActive NOTIFY activeChanged)   // off: no work is done
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY folderChanged)  // what relative links start from
    Q_PROPERTY(QString root READ root WRITE setRoot NOTIFY folderChanged)        // and those starting with "/"
    Q_PROPERTY(qreal fontSize READ fontSize WRITE setFontSize NOTIFY styleChanged)   // pixels
    Q_PROPERTY(QString fontFamily MEMBER m_family WRITE setFontFamily NOTIFY styleChanged)
    Q_PROPERTY(QString codeFamily MEMBER m_codeFamily WRITE setCodeFamily NOTIFY styleChanged)
    // text, dim, heading, link, code (behind it), line, selection, accent
    Q_PROPERTY(QVariantMap colors MEMBER m_colors WRITE setColors NOTIFY styleChanged)
    Q_PROPERTY(qreal scrollSpeed MEMBER m_scrollSpeed)
    Q_PROPERTY(qreal contentY READ contentY WRITE scrollByHand NOTIFY contentYChanged)
    Q_PROPERTY(qreal contentHeight READ contentHeight NOTIFY contentHeightChanged)
    Q_PROPERTY(qreal contentX READ zero CONSTANT)
    Q_PROPERTY(QString hoveredLink READ hoveredLink NOTIFY hoveredLinkChanged)
    Q_PROPERTY(QPointF hoverPoint READ hoverPoint NOTIFY hoveredLinkChanged)
public:
    explicit MarkdownView(QQuickItem *parent = nullptr);
    ~MarkdownView() override;

    QObject *documentObject() const;
    void setDocumentObject(QObject *o);
    bool isActive() const { return m_active; }
    void setActive(bool on);
    QString folder() const { return m_folder; }
    void setFolder(const QString &f);
    QString root() const { return m_root; }
    void setRoot(const QString &r);
    qreal fontSize() const { return m_fontSize; }
    void setFontSize(qreal s);
    void setFontFamily(const QString &f);
    void setCodeFamily(const QString &f);
    void setColors(const QVariantMap &c);
    qreal contentY() const { return m_y; }
    void setContentY(qreal y);
    void scrollByHand(qreal y);   // also says so, for the editor to come along
    qreal contentHeight() const;
    qreal zero() const { return 0; }
    QString hoveredLink() const { return m_hovered; }
    QPointF hoverPoint() const { return m_hoverPt; }

    // Shows the place where a line of the text ends up (0-based, with a fraction for in between).
    Q_INVOKABLE void showLine(qreal line);
    // The line that's at the top now.
    Q_INVOKABLE qreal topLine() const;
    Q_INVOKABLE bool showHeading(const QString &slug);
    Q_INVOKABLE void copy() const;
    QString selectedText() const;
    QString plainText() const { return m_doc ? m_doc->toPlainText() : QString(); }
    // Where some text is, in this item. For tests.
    QRectF rectOf(const QString &text) const;
    // What a link in the text leads to: {kind: url|file|heading|missing, target, line}
    Q_INVOKABLE QVariantMap resolve(const QString &link) const;
    void refreshNow();

    void paint(QPainter *p) override;

signals:
    void documentChanged();
    void activeChanged();
    void folderChanged();
    void styleChanged();
    void contentYChanged();
    void contentHeightChanged();
    void hoveredLinkChanged();
    void scrolledByHand(qreal topLine);
    void linkActivated(const QString &link);

protected:
    void geometryChange(const QRectF &n, const QRectF &o) override;
    void wheelEvent(QWheelEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void hoverMoveEvent(QHoverEvent *e) override;
    void hoverLeaveEvent(QHoverEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;

private:
    struct Place { qreal line, y; };
    struct Picture { QImage image; QSizeF size; };
    void later();                 // refresh, once the typing pauses
    void restyle();
    void layOut();                // to the item's width
    struct Spot { int pos; int image; qreal width; };
    void placePictures();
    void findPictures(QTextFrame::iterator it, qreal width, QVector<Spot> *out);
    QVector<qreal> columnWidths(QTextTable *table, qreal width);
    Picture picture(const Markdown::Image &i, qreal width);
    void colourCode();
    QPointF origin() const;       // of the document, in this item
    qreal pageWidth() const;
    QString localPath(const QString &link) const;
    QColor colour(const char *name) const { return m_colors.value(QLatin1String(name)).value<QColor>(); }

    QPointer<Document> m_text;
    bool m_active = false, m_dirty = true;
    QString m_folder, m_root;
    qreal m_fontSize = 15;
    QString m_family, m_codeFamily;
    QVariantMap m_colors;
    qreal m_scrollSpeed = 1;
    qreal m_y = 0;
    QTimer m_timer;
    int m_lastTook = 0;           // ms
    Markdown::Result m_result;
    std::unique_ptr<QTextDocument> m_doc;
    QVector<int> m_codeStarts;    // block numbers: first of each block of code, in order
    QVector<Place> m_places;      // by line
    QHash<QString, int> m_headings;   // slug -> block number
    QHash<QString, Picture> m_pictures;   // as placed
    QHash<QString, Picture> m_read;       // as in their files
    QTextCursor m_selection;
    QPointF m_pressPt, m_hoverPt;
    bool m_selecting = false, m_moved = false;
    QString m_hovered;
};
