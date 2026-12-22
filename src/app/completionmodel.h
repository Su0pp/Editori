#pragma once
#include <QAbstractListModel>
#include <QJsonValue>
#include <QPointer>
#include "lsptypes.h"

class OpenFile;

// The suggestions for one spot in a document, filtered by what's typed since.
class CompletionModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(bool active READ isActive NOTIFY activeChanged)
    Q_PROPERTY(QObject *file READ fileObject NOTIFY activeChanged)
    Q_PROPERTY(int count READ count NOTIFY filtered)
    Q_PROPERTY(int line READ line NOTIFY activeChanged)
    Q_PROPERTY(int column READ column NOTIFY activeChanged)
public:
    enum Role { LabelRole = Qt::UserRole + 1, HtmlRole, DetailRole, KindRole, DeprecatedRole };
    struct Item {
        QString label, detail, filter, sort, insert, kind;
        QString snippet;          // a snippet's body; `insert` is only its prefix then
        bool deprecated = false;
        bool hasEdit = false;
        Lsp::Edit edit;
        QVector<Lsp::Edit> extra;
        QJsonObject raw;
    };
    explicit CompletionModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}

    // `at` is where the request was made, `cursor` where the caret is now.
    void show(OpenFile *file, const QJsonValue &result, TextPos at, TextPos cursor, const QVector<Item> &snippets = {});
    // Follows the caret: narrows the list, or closes it when the caret leaves the word.
    void cursorMoved(TextPos cursor);
    Q_INVOKABLE void close();

    bool isActive() const { return m_active; }
    bool isIncomplete() const { return m_incomplete; }
    OpenFile *file() const { return m_file; }
    QObject *fileObject() const;
    int line() const { return m_start.line; }
    int column() const { return m_start.col; }
    int count() const { return m_rows.size(); }
    const Item *item(int row) const { return row >= 0 && row < m_rows.size() ? &m_items.at(m_rows.at(row).index) : nullptr; }
    // The edits that insert an item at the caret; the first one is the item itself.
    QVector<Lsp::Edit> editsFor(int row) const;

    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : m_rows.size(); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void activeChanged();
    void filtered();   // the list changed: select the first row

private:
    struct Row { int index; int rank; QVector<int> hits; };
    void filter();
    QString lineText() const;

    QPointer<OpenFile> m_file;
    QVector<Item> m_items;
    QVector<Row> m_rows;
    TextPos m_start;      // start of the word being completed
    TextPos m_at;
    TextPos m_cursor;
    bool m_active = false;
    bool m_incomplete = false;
};
