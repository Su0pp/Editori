#pragma once
#include <QAbstractListModel>
#include <QSet>
#include <QVector>
#include "diagnostics.h"

// The problems panel: files, each followed by its problems.
class ProblemModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(bool active READ isActive WRITE setActive NOTIFY activeChanged)   // only kept up to date while it shows
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(bool showErrors READ showErrors WRITE setShowErrors NOTIFY filterChanged)
    Q_PROPERTY(bool showWarnings READ showWarnings WRITE setShowWarnings NOTIFY filterChanged)
    Q_PROPERTY(bool showInfo READ showInfo WRITE setShowInfo NOTIFY filterChanged)
    Q_PROPERTY(QString onlyPath READ onlyPath WRITE setOnlyPath NOTIFY filterChanged)   // empty for every file
    Q_PROPERTY(int shown READ shown NOTIFY countsChanged)   // problems that pass the filter
    Q_PROPERTY(int total READ total NOTIFY countsChanged)
public:
    struct Problem { QString path; Diagnostic d; };
    enum Role { KindRole = Qt::UserRole + 1, PathRole, NameRole, DirRole, SuffixRole, LineRole, ColRole, MessageRole,
                DetailRole, SeverityRole, CountRole, ExpandedRole };
    explicit ProblemModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}

    void setRoot(const QString &root);
    void setProblems(const QVector<Problem> &all);

    bool isActive() const { return m_active; }
    void setActive(bool on);
    QString filter() const { return m_filter; }
    void setFilter(const QString &f);
    bool showErrors() const { return m_show[0]; }
    bool showWarnings() const { return m_show[1]; }
    bool showInfo() const { return m_show[2]; }
    void setShowErrors(bool on) { show(0, on); }
    void setShowWarnings(bool on) { show(1, on); }
    void setShowInfo(bool on) { show(2, on); }
    QString onlyPath() const { return m_only; }
    void setOnlyPath(const QString &p);
    int shown() const { return m_shown; }
    int total() const { return m_all.size(); }

    Q_INVOKABLE void toggle(int row);         // folds or unfolds the file a row belongs to
    Q_INVOKABLE void setAllExpanded(bool on);
    Q_INVOKABLE int fileRow(int row) const;   // the file a row belongs to
    Q_INVOKABLE QVariantMap at(int row) const;

    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : m_rows.size(); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void activeChanged();
    void filterChanged();
    void countsChanged();

private:
    struct Row {
        bool file = false;
        bool expanded = true;
        int count = 0;
        int line = 0, col = 0, severity = 1;
        QString path, message, detail;
        bool operator==(const Row &o) const
        {
            return file == o.file && expanded == o.expanded && count == o.count && line == o.line && col == o.col
                   && severity == o.severity && path == o.path && message == o.message && detail == o.detail;
        }
    };
    void show(int i, bool on);
    void rebuild();
    QString relative(const QString &path) const;

    QString m_root, m_filter, m_only;
    bool m_show[3] = {true, true, true};
    bool m_active = false;
    int m_shown = 0;
    QVector<Problem> m_all;
    QVector<Row> m_rows;
    QSet<QString> m_folded;
};
