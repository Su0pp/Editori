#pragma once
#include <QObject>
#include <QFileSystemWatcher>

class Document;
class GitGutter;
class DiffInfo;
#include "diffinfo.h"
class Highlighter;
class Diagnostics;

// One file (or untitled buffer) open in the editor, shared by every tab showing it.
class OpenFile : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString path READ path NOTIFY identityChanged)
    Q_PROPERTY(QString name READ name NOTIFY identityChanged)
    Q_PROPERTY(QString suffix READ suffix NOTIFY identityChanged)
    Q_PROPERTY(bool isUntitled READ isUntitled NOTIFY identityChanged)
    Q_PROPERTY(QObject *document READ document CONSTANT)
    Q_PROPERTY(QObject *highlighter READ highlighter CONSTANT)
    Q_PROPERTY(bool modified READ isModified NOTIFY modifiedChanged)
    Q_PROPERTY(QString languageName READ languageName NOTIFY languageChanged)
    Q_PROPERTY(QString eolName READ eolName NOTIFY identityChanged)
    Q_PROPERTY(QObject *gitGutter READ gitGutterObject CONSTANT)
    Q_PROPERTY(QObject *diagnostics READ diagnosticsObject CONSTANT)
    Q_PROPERTY(bool isDiff READ isDiff NOTIFY identityChanged)
    Q_PROPERTY(QObject *diffInfo READ diffInfoObject CONSTANT)

public:
    explicit OpenFile(QObject *parent = nullptr);
    ~OpenFile() override;

    QString path() const { return m_path; }
    QString name() const;
    QString suffix() const;
    bool isUntitled() const { return m_path.isEmpty(); }
    void setUntitledName(const QString &n) { m_untitledName = n; emit identityChanged(); }
    QString untitledName() const { return m_untitledName; }
    QObject *document() const;
    QObject *highlighter() const;
    Document *doc() const { return m_doc; }
    Highlighter *hl() const { return m_hl; }
    GitGutter *gutter() const { return m_gutter; }
    QObject *gitGutterObject() const;
    Diagnostics *diagnostics() const { return m_diagnostics; }
    QObject *diagnosticsObject() const;
    // Diff tabs: read-only documents showing an inline diff of diffSource().
    bool isDiff() const { return m_isDiff; }
    QString diffSource() const { return m_diffSource; }
    bool diffStaged() const { return m_diffStaged; }
    QObject *diffInfoObject() const;
    void makeDiff(const QString &sourcePath, bool staged);
    void setDiff(const InlineDiff &diff);
    bool isModified() const;
    QString languageName() const;
    QString eolName() const;

    bool load(const QString &path, QString *error);
    bool save(QString *error);
    bool saveAs(const QString &path, QString *error);
    // Re-reads the file after an outside change; returns a notice to show, or empty.
    QString reloadFromDisk();
    Q_INVOKABLE void setLanguage(const QString &name);

    static bool decode(const QByteArray &data, const QString &name, QString *text, bool *bom, QString *error);

signals:
    void identityChanged();
    void modifiedChanged();
    void languageChanged();
    void diskNotice(const QString &notice);
    void saved();

private:
    InlineDiff m_lastDiff;
    bool m_hasDiff = false;
    void watch();

    Document *m_doc;
    Highlighter *m_hl;
    GitGutter *m_gutter;
    Diagnostics *m_diagnostics;
    DiffInfo *m_diffInfo = nullptr;
    bool m_isDiff = false;
    QString m_diffSource;
    bool m_diffStaged = false;
    QString m_path;
    QString m_untitledName;
    bool m_bom = false;
    QByteArray m_lastSaved;
    QFileSystemWatcher m_watcher;
};
