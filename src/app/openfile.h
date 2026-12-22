#pragma once
#include <QObject>
#include <QFileSystemWatcher>

class Document;
class GitGutter;
class DiffInfo;
#include "diffinfo.h"
class Highlighter;
class Diagnostics;
class Conflicts;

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
    Q_PROPERTY(QString indentName READ indentName NOTIFY indentChanged)   // "Spaces: 4"
    Q_PROPERTY(QObject *gitGutter READ gitGutterObject CONSTANT)
    Q_PROPERTY(QObject *diagnostics READ diagnosticsObject CONSTANT)
    Q_PROPERTY(bool isDiff READ isDiff NOTIFY identityChanged)
    Q_PROPERTY(QString diffKind READ diffKind NOTIFY identityChanged)   // "working", "staged", "commit" or ""
    Q_PROPERTY(QObject *conflicts READ conflictsObject CONSTANT)
    Q_PROPERTY(bool isImage READ isImage NOTIFY identityChanged)
    Q_PROPERTY(int imageRevision READ imageRevision NOTIFY imageChanged)   // bumped when the picture changes on disk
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
    // What a file changed in one commit: two fixed revisions, as for `git show`.
    void makeCommitDiff(const QString &sourcePath, const QString &commit, const QString &oldSpec, const QString &newSpec);
    QString diffKind() const { return !m_isDiff ? QString() : !m_newSpec.isEmpty() ? QStringLiteral("commit") : m_diffStaged ? QStringLiteral("staged") : QStringLiteral("working"); }
    QString oldSpec() const { return m_oldSpec; }
    QString newSpec() const { return m_newSpec; }
    // The two sides the shown diff was made from.
    void setDiffSides(const QStringList &a, const QStringList &b) { m_sideA = a; m_sideB = b; }
    const QStringList &diffOld() const { return m_sideA; }
    const QStringList &diffNew() const { return m_sideB; }
    Conflicts *conflicts() const { return m_conflicts; }
    QObject *conflictsObject() const;
    QByteArray fileBytes() const;   // what is in the file, or what saving would write if it has been edited
    void setDiff(const InlineDiff &diff);
    // Left over from another folder: not part of this one's session.
    bool isGuest() const { return m_guest; }
    void setGuest(bool g) { m_guest = g; }
    // Pictures are shown, not edited: the document stays empty and is never written anywhere.
    bool isImage() const { return m_isImage; }
    int imageRevision() const { return m_imageRevision; }
    static bool isImagePath(const QString &path);
    // The file was renamed or moved on disk; the text and its undo history stay.
    void relocate(const QString &path);
    bool isModified() const;
    QString languageName() const;
    QString eolName() const;
    QString indentName() const;
    // `pref` is the setting: "auto" (go by the file), "2", "4", "8" or "tab".
    void applyIndent(const QString &pref);
    // Chosen by hand for this file; the setting no longer applies to it.
    Q_INVOKABLE void chooseIndent(bool spaces, int width);

    bool load(const QString &path, QString *error);
    bool save(QString *error);
    bool saveAs(const QString &path, QString *error);
    // Re-reads the file after an outside change; returns a notice to show, or empty.
    // Someone else changed or deleted the file since it was read or saved here.
    bool differsOnDisk() const;
    // Unsaved text kept from an earlier run goes on top of what load() read. `stale`: the file changed since.
    bool restoreUnsaved(const QByteArray &bytes, bool stale);
    // The same without a file to read: `path` may be gone (saving brings it back), or empty.
    bool recover(const QString &path, const QByteArray &bytes);
    bool isStale() const { return m_stale; }
    QByteArray savedHash() const;   // of the file as it was last read or written here
    int revision() const { return m_revision; }   // goes up with every change of the text
    QString reloadFromDisk();
    Q_INVOKABLE void setLanguage(const QString &name);

    // `anything`: text of our own, which may hold characters that otherwise mean a binary file.
    static bool decode(const QByteArray &data, const QString &name, QString *text, bool *bom, QString *error, bool anything = false);

signals:
    void identityChanged();
    void modifiedChanged();
    void languageChanged();
    void indentChanged();
    void imageChanged();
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
    QString m_diffSource, m_oldSpec, m_newSpec;
    QStringList m_sideA, m_sideB;
    Conflicts *m_conflicts;
    bool m_diffStaged = false;
    QString m_path;
    QString m_untitledName;
    bool m_bom = false;
    bool m_indentChosen = false;
    bool m_guest = false;
    bool m_isImage = false;
    int m_imageRevision = 0;
    QString m_indentPref;   // empty until applyIndent() is first called
    QByteArray m_lastSaved;
    mutable QByteArray m_savedHash;   // of it, once asked for
    bool m_stale = false;
    int m_revision = 0;
    QFileSystemWatcher m_watcher;
};
