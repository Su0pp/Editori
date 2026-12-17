#pragma once
#include <QAbstractListModel>
#include <QHash>
#include <QSet>
#include <atomic>
#include <functional>
#include <memory>
#include "textsearch.h"

class OpenFile;

// Project-wide search: scans the folder's files off the UI thread and exposes results as a
// flat list of file headers and match rows (collapsible per file).
class ProjectSearch : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(bool searching READ isSearching NOTIFY stateChanged)
    Q_PROPERTY(int fileCount READ fileCount NOTIFY stateChanged)
    Q_PROPERTY(int matchCount READ matchCount NOTIFY stateChanged)
    Q_PROPERTY(bool limited READ isLimited NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
public:
    enum Roles { KindRole = Qt::UserRole + 1, PathRole, RelRole, NameRole, DirRole, LineRole, ColRole,
                 LengthRole, PreviewRole, MatchCountRole, ExpandedRole, SuffixRole };
    static constexpr int kMaxMatches = 20000;
    static constexpr qint64 kMaxFileSize = 8 * 1024 * 1024;

    struct LineMatch { int line; int col; int length; QString preview; };
    struct FileResult { QString path; QString rel; QVector<LineMatch> matches; };

    explicit ProjectSearch(QObject *parent = nullptr);
    ~ProjectSearch() override;

    void setRoot(const QString &root);
    // Open files: their (possibly unsaved) text is searched instead of the disk copy.
    void setOpenFiles(std::function<QVector<OpenFile *>()> provider) { m_openFiles = std::move(provider); }

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool isSearching() const { return m_searching; }
    int fileCount() const { return m_results.size(); }
    int matchCount() const { return m_matchTotal; }
    bool isLimited() const { return m_limited; }
    QString error() const { return m_error; }

    Q_INVOKABLE void search(const QString &pattern, bool caseSensitive, bool wholeWord, bool regex,
                            const QString &include, const QString &exclude);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clear();
    Q_INVOKABLE void toggle(int row);
    Q_INVOKABLE int replaceAll(const QString &replacement);

    static bool globMatches(const QStringList &globs, const QString &rel);
    static QString previewHtml(const QString &line, int col, int length);

signals:
    void stateChanged();

private:
    struct Row { int file; int match; };  // match == -1 for a file header
    void rebuildRows();
    void appendResults(int generation, const QVector<FileResult> &batch, bool limited);
    void finish(int generation);
    OpenFile *openFileFor(const QString &path) const;

    QString m_root;
    std::function<QVector<OpenFile *>()> m_openFiles;
    QVector<FileResult> m_results;
    QVector<Row> m_rows;
    QSet<int> m_collapsed;
    int m_matchTotal = 0;
    bool m_limited = false;
    bool m_searching = false;
    QString m_error;
    SearchQuery m_query;
    QString m_include, m_exclude;
    int m_generation = 0;
    std::shared_ptr<std::atomic<int>> m_liveGeneration;
};
