#pragma once
#include <QObject>
#include <QFileSystemWatcher>
#include "filetreemodel.h"

class Document;
class Highlighter;

// The open folder plus the (single, for stage 1) open file.
class Workspace : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString rootPath READ rootPath NOTIFY rootChanged)
    Q_PROPERTY(QString rootName READ rootName NOTIFY rootChanged)
    Q_PROPERTY(QObject *fileTree READ fileTree CONSTANT)
    Q_PROPERTY(QObject *document READ document CONSTANT)
    Q_PROPERTY(QObject *highlighter READ highlighter CONSTANT)
    Q_PROPERTY(QString currentPath READ currentPath NOTIFY fileChanged)
    Q_PROPERTY(QString currentName READ currentName NOTIFY fileChanged)
    Q_PROPERTY(QString relativePath READ relativePath NOTIFY fileChanged)
    Q_PROPERTY(bool hasFile READ hasFile NOTIFY fileChanged)
    Q_PROPERTY(bool modified READ isModified NOTIFY modifiedChanged)
    Q_PROPERTY(QString languageName READ languageName NOTIFY fileChanged)
    Q_PROPERTY(QString eolName READ eolName NOTIFY fileChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)

public:
    explicit Workspace(QObject *parent = nullptr);
    ~Workspace() override;

    QString rootPath() const { return m_tree->rootPath(); }
    QString rootName() const;
    QObject *fileTree() const { return m_tree; }
    QObject *document() const;
    QObject *highlighter() const;
    Document *doc() const { return m_doc; }
    QString currentPath() const { return m_path; }
    QString currentName() const;
    QString relativePath() const;
    bool hasFile() const { return !m_path.isEmpty(); }
    bool isModified() const;
    QString languageName() const;
    QString eolName() const;
    QString notice() const { return m_notice; }

    Q_INVOKABLE void openFolder(const QString &pathOrUrl);
    Q_INVOKABLE bool openFile(const QString &pathOrUrl);
    Q_INVOKABLE void openFromCommandLine(const QString &arg);
    Q_INVOKABLE bool save();
    Q_INVOKABLE void closeFile();
    Q_INVOKABLE void clearNotice();
    Q_INVOKABLE QString lastFolder() const;
    void reloadFromDisk();

signals:
    void rootChanged();
    void fileChanged();
    void modifiedChanged();
    void noticeChanged();

private:
    void setNotice(const QString &n);
    void onFileChangedOnDisk(const QString &path);
    static QString toLocalPath(const QString &pathOrUrl);
    // Validates and decodes file bytes; on failure returns false and sets error.
    static bool decode(const QByteArray &data, const QString &name, QString *text, bool *bom, QString *error);

    FileTreeModel *m_tree;
    Document *m_doc;
    Highlighter *m_hl;
    QString m_path;
    QString m_notice;
    bool m_bom = false;
    QByteArray m_lastSaved;
    QFileSystemWatcher m_watcher;
};
