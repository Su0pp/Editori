#include "completionmodel.h"
#include "tokyotheme.h"
#include "document.h"
#include "openfile.h"
#include <algorithm>

static QString kindName(int k)
{
    static const char *names[] = {"", "text", "method", "function", "constructor", "field", "variable", "class", "interface",
        "module", "property", "unit", "value", "enum", "keyword", "snippet", "color", "file", "reference", "folder",
        "constant", "constant", "struct", "event", "operator", "type"};
    return k > 0 && k <= 25 ? QString::fromLatin1(names[k]) : QString();
}

QObject *CompletionModel::fileObject() const { return m_file; }

QString CompletionModel::lineText() const
{
    return m_file && m_start.line < m_file->doc()->lineCount() ? m_file->doc()->line(m_start.line) : QString();
}

void CompletionModel::show(OpenFile *file, const QJsonValue &result, TextPos at, TextPos cursor, const QVector<Item> &snippets)
{
    m_file = file;
    m_at = at;
    m_cursor = cursor;
    m_items.clear();
    m_incomplete = result[QLatin1String("isIncomplete")].toBool();
    const QString line = file->doc()->line(at.line);
    int start = qMin(at.col, int(line.size()));
    while (start > 0 && Document::isWordChar(line.at(start - 1))) --start;
    const QJsonArray arr = result.isArray() ? result.toArray() : result[QLatin1String("items")].toArray();
    m_items.reserve(arr.size());
    for (const QJsonValue &v : arr) {
        Item it;
        it.raw = v.toObject();
        it.label = v[QLatin1String("label")].toString().trimmed();
        if (it.label.isEmpty()) continue;
        it.detail = v[QLatin1String("detail")].toString().simplified();
        it.filter = v[QLatin1String("filterText")].toString(it.label);
        it.sort = v[QLatin1String("sortText")].toString(it.label);
        it.insert = v[QLatin1String("insertText")].toString(it.label);
        it.kind = kindName(v[QLatin1String("kind")].toInt());
        it.deprecated = v[QLatin1String("deprecated")].toBool() || v[QLatin1String("tags")].toArray().contains(QJsonValue(1));
        const QJsonValue te = v[QLatin1String("textEdit")];
        if (te.isObject()) {
            const QJsonValue r = te[QLatin1String("range")].isObject() ? te[QLatin1String("range")] : te[QLatin1String("insert")];
            it.edit = {Lsp::parsePosition(r[QLatin1String("start")]), Lsp::parsePosition(r[QLatin1String("end")]), te[QLatin1String("newText")].toString()};
            it.hasEdit = it.edit.a.line == at.line && it.edit.b.line == at.line && it.edit.a <= at;
            it.insert = it.edit.text;
        }
        if (v[QLatin1String("insertTextFormat")].toInt() == 2) it.insert = Lsp::plainFromSnippet(it.insert);
        it.insert.replace(QLatin1String("\r\n"), QLatin1String("\n"));
        it.extra = Lsp::parseEdits(v[QLatin1String("additionalTextEdits")]);
        m_items << it;
    }
    if (!m_items.isEmpty() && m_items.first().hasEdit) start = m_items.first().edit.a.col;
    m_items += snippets;
    m_start = {at.line, start};
    m_active = true;
    filter();
    if (m_rows.isEmpty()) { close(); return; }
    emit activeChanged();
}

void CompletionModel::cursorMoved(TextPos cursor)
{
    if (!m_active) return;
    const QString line = lineText();
    bool keep = m_file && cursor.line == m_start.line && cursor.col > m_start.col && cursor.col <= line.size();
    for (int i = m_cursor.col; keep && i < cursor.col; ++i) keep = Document::isWordChar(line.at(i));
    // Text after the caret's word start may only grow or shrink by typing, not by jumping around.
    if (!keep) { close(); return; }
    m_cursor = cursor;
    filter();
    if (m_rows.isEmpty()) close();
}

void CompletionModel::close()
{
    if (!m_active) return;
    m_active = false;
    beginResetModel();
    m_items.clear();
    m_rows.clear();
    endResetModel();
    emit activeChanged();
}

void CompletionModel::filter()
{
    const QString q = lineText().mid(m_start.col, m_cursor.col - m_start.col);
    QVector<Row> rows;
    for (int i = 0; i < m_items.size(); ++i) {
        const QString &f = m_items.at(i).filter;
        Row r{i, 0, {}};
        if (!q.isEmpty()) {
            const int at = f.indexOf(q, 0, Qt::CaseInsensitive);
            if (at >= 0) {
                r.rank = f == q ? 0 : at > 0 ? 3 : f.startsWith(q) ? 1 : 2;
            } else {   // letters in order
                int k = 0;
                for (int j = 0; j < f.size() && k < q.size(); ++j)
                    if (f.at(j).toCaseFolded() == q.at(k).toCaseFolded()) ++k;
                if (k < q.size()) continue;
                r.rank = 4;
            }
        }
        rows << r;
    }
    std::stable_sort(rows.begin(), rows.end(), [this](const Row &a, const Row &b) {
        if (a.rank != b.rank) return a.rank < b.rank;
        const Item &x = m_items.at(a.index), &y = m_items.at(b.index);
        return x.sort != y.sort ? x.sort < y.sort : x.label < y.label;
    });
    if (rows.size() > 300) rows.resize(300);
    // Nothing left to suggest once the only match is typed out.
    if (rows.size() == 1 && m_items.at(rows.first().index).insert == q && m_items.at(rows.first().index).snippet.isEmpty() && m_items.at(rows.first().index).extra.isEmpty()) rows.clear();
    for (Row &r : rows) {
        const QString &l = m_items.at(r.index).label;
        const int at = l.indexOf(q, 0, Qt::CaseInsensitive);
        if (at >= 0) { for (int k = 0; k < q.size(); ++k) r.hits << at + k; continue; }
        for (int j = 0, k = 0; j < l.size() && k < q.size(); ++j)
            if (l.at(j).toCaseFolded() == q.at(k).toCaseFolded()) { r.hits << j; ++k; }
    }
    beginResetModel();
    m_rows = rows;
    endResetModel();
    emit filtered();
}

QVector<Lsp::Edit> CompletionModel::editsFor(int row) const
{
    const Item *it = item(row);
    if (!it) return {};
    Lsp::Edit main{m_start, m_cursor, it->insert};
    if (it->hasEdit) {
        main.a = it->edit.a;
        // Whatever the server wanted replaced after the caret has moved along with it.
        main.b = {m_cursor.line, m_cursor.col + qMax(0, it->edit.b.col - m_at.col)};
    }
    QVector<Lsp::Edit> out{main};
    out += it->extra;
    return out;
}

QVariant CompletionModel::data(const QModelIndex &i, int role) const
{
    const Item *it = i.isValid() ? item(i.row()) : nullptr;
    if (!it) return {};
    switch (role) {
    case LabelRole: return it->label;
    case HtmlRole: {
        QString html;
        const auto &hits = m_rows.at(i.row()).hits;
        for (int k = 0; k < it->label.size(); ++k) {
            const QString ch = QString(it->label.at(k)).toHtmlEscaped();
            html += hits.contains(k) ? TokyoTheme::accentTag() + ch + QStringLiteral("</b></font>") : ch;
        }
        return html;
    }
    case DetailRole: return it->detail;
    case KindRole: return it->kind;
    case DeprecatedRole: return it->deprecated;
    default: return {};
    }
}

QHash<int, QByteArray> CompletionModel::roleNames() const
{
    return {{LabelRole, "label"}, {HtmlRole, "html"}, {DetailRole, "detail"}, {KindRole, "kind"}, {DeprecatedRole, "deprecated"}};
}

#include "moc_completionmodel.cpp"
