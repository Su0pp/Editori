#pragma once
#include <QObject>
#include <QStringList>
#include <QVariantList>

// Lists the files of the open folder in the background and answers fuzzy queries.
class FileIndex : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ isReady NOTIFY readyChanged)
    Q_PROPERTY(int count READ count NOTIFY readyChanged)
public:
    static constexpr int kMaxFiles = 100000;
    struct Result { QString rel; int score; QVector<int> positions; };

    explicit FileIndex(QObject *parent = nullptr);
    void setRoot(const QString &root);
    bool isReady() const { return m_ready; }
    int count() const { return m_files.size(); }
    QStringList files() const { return m_files; }

    Q_INVOKABLE void refresh();
    // Async: emits results(query, list) where each entry has path, rel, nameHtml, dirHtml.
    Q_INVOKABLE void search(const QString &query, int limit = 60);
    Q_INVOKABLE void noteOpened(const QString &absPath);

    static QVector<Result> rank(const QStringList &files, const QString &query, int limit);
    static QStringList scan(const QString &root);

signals:
    void readyChanged();
    void results(const QString &query, const QVariantList &items);

private:
    void finishScan(int generation, const QStringList &files);
    QVariantList toVariant(const QVector<Result> &r) const;

    QString m_root;
    QStringList m_files;
    QStringList m_recent;  // relative paths, most recent first
    bool m_ready = false;
    int m_scanGen = 0;
    int m_searchGen = 0;
    qint64 m_scannedAt = 0;
};
