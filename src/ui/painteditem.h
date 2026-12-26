#pragma once
#include <QQuickPaintedItem>
#include <QSGNode>

// A painted item that gives its picture back while it can't be seen. An editor's picture is as large as
// the window, and every open tab has an editor.
class PaintedItem : public QQuickPaintedItem {
public:
    using QQuickPaintedItem::QQuickPaintedItem;

protected:
    void itemChange(ItemChange change, const ItemChangeData &data) override
    {
        QQuickPaintedItem::itemChange(change, data);
        if (change == ItemVisibleHasChanged) update();
    }
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *data) override
    {
        if (isVisible()) return QQuickPaintedItem::updatePaintNode(old, data);
        delete old;
        return nullptr;
    }
};
