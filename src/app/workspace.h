#pragma once
#include <QHash>
#include <QLockFile>
#include <QObject>
#include <QPoint>
#include <QTimer>
#include <memory>
#include <QVariant>
#include <QVector>
#include "filetreemodel.h"
#include "tasks.h"
#include "snippets.h"

class EditorGroup;
class GroupListModel;
class FileIndex;
class OpenFile;
class ProjectSearch;
class TerminalList;
class GitRepo;
class GitRepos;
class GitBlame;
class GitLog;
class LanguageService;
class Prefs;
class ColorScheme;
class FilePicker;
class GitClone;

// The open folder, the open files and the editor groups (up to 3, side by side).
class Workspace : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString rootPath READ rootPath NOTIFY rootChanged)
    Q_PROPERTY(QString rootName READ rootName NOTIFY rootChanged)
    Q_PROPERTY(QObject *fileTree READ fileTree CONSTANT)
    Q_PROPERTY(QObject *fileIndex READ fileIndex CONSTANT)
    Q_PROPERTY(QObject *projectSearch READ projectSearch CONSTANT)
    Q_PROPERTY(QObject *terminals READ terminals CONSTANT)
    Q_PROPERTY(QObject *git READ git NOTIFY gitChanged)     // the selected repository
    Q_PROPERTY(QObject *repos READ repos CONSTANT)
    Q_PROPERTY(QObject *blame READ blame CONSTANT)
    Q_PROPERTY(QObject *gitLog READ gitLog CONSTANT)
    Q_PROPERTY(QObject *picker READ picker CONSTANT)
    Q_PROPERTY(QObject *cloner READ cloner CONSTANT)
    // The folders opened last, without the one that's open: [{path, name, where}].
    Q_PROPERTY(QVariantList recentFolders READ recentFolders NOTIFY recentFoldersChanged)
    Q_PROPERTY(QObject *lang READ lang CONSTANT)
    Q_PROPERTY(QVariantList groups READ groupsVariant NOTIFY groupsChanged)
    Q_PROPERTY(int groupCount READ groupCount NOTIFY groupsChanged)
    Q_PROPERTY(QObject *groupsModel READ groupsModel CONSTANT)
    Q_PROPERTY(int activeGroupIndex READ activeGroupIndex WRITE setActiveGroupIndex NOTIFY activeChanged)
    Q_PROPERTY(QObject *activeGroup READ activeGroupObject NOTIFY activeChanged)
    Q_PROPERTY(QObject *currentFile READ currentFileObject NOTIFY activeChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)

public:
    static constexpr int kMaxGroups = 3;
    explicit Workspace(QObject *parent = nullptr);
    ~Workspace() override;

    QString rootPath() const { return m_tree->rootPath(); }
    QString rootName() const;
    QObject *fileTree() const { return m_tree; }
    QObject *fileIndex() const;
    QObject *projectSearch() const;
    QObject *terminals() const;
    QObject *git() const;
    QObject *repos() const;
    QObject *blame() const;
    QObject *gitLog() const;
    QObject *lang() const;
    QObject *picker() const;
    QObject *cloner() const;
    QVariantList recentFolders() const;
    Prefs *prefs() const { return m_prefs; }
    ColorScheme *colorScheme() const { return m_colors; }
    LanguageService *languageService() const { return m_lang; }
    Q_INVOKABLE int newTerminal();
    int groupCount() const { return m_groups.size(); }
    EditorGroup *group(int i) const { return m_groups.value(i); }
    QVariantList groupsVariant() const;
    QObject *groupsModel() const;
    int activeGroupIndex() const { return m_active; }
    void setActiveGroupIndex(int i);
    EditorGroup *activeGroup() const { return m_groups.value(m_active); }
    QObject *activeGroupObject() const;
    OpenFile *currentFile() const;
    QObject *currentFileObject() const;
    QString notice() const { return m_notice; }

    Q_INVOKABLE void openFolder(const QString &pathOrUrl, bool remember = true);   // among the recent ones
    Q_INVOKABLE void openFromCommandLine(const QString &arg);
    // Where to put the caret in the file opened that way: line in x, column in y, from 1; 0 = nowhere
    void setStartPlace(int line, int column) { m_startPlace = QPoint(line, column); }
    Q_INVOKABLE QPoint startPlace() const { return m_startPlace; }
    Q_INVOKABLE QString lastFolder() const;
    Q_INVOKABLE bool openFile(const QString &pathOrUrl, bool preview = false, int group = -1);
    Q_INVOKABLE void newFile();
    // Opens (or refreshes) a read-only inline diff of a file: working tree vs index, or index vs HEAD.
    Q_INVOKABLE bool openDiff(const QString &path, bool staged);
    // What one file changed in a commit. `rel` and `orig` are its names then, in that repository.
    Q_INVOKABLE bool openCommitDiff(QObject *repo, const QString &oid, const QString &rel, const QString &orig);
    // Part of a change, as it is shown right now: rows [from, to] of a diff tab, or lines of an open file.
    // `whole` takes every change those lines touch completely. Invalid (with a notice) if there's nothing to take.
    Q_INVOKABLE QVariant pickPart(QObject *file, int from, int to, bool whole);
    // action: "stage", "unstage" or "discard". Refused if the file is no longer what it was when picked.
    Q_INVOKABLE void changePart(const QString &action, const QVariant &part);
    // Takes one side of a conflicted file, dropping unsaved edits in its tab.
    Q_INVOKABLE void takeSide(QObject *repo, const QString &rel, bool ours);
    // Stages a file whose conflicts are settled (saving it first). False if it still holds conflict markers.
    Q_INVOKABLE bool markResolved(const QString &path, bool anyway);
    Q_INVOKABLE bool tabNeedsPrompt(int group, int index) const;
    Q_INVOKABLE void closeTab(int group, int index);
    Q_INVOKABLE void pinTab(int group, int index);
    Q_INVOKABLE void activateTab(int group, int index);
    Q_INVOKABLE void cycleTab(int direction);
    Q_INVOKABLE void splitRight();
    Q_INVOKABLE void moveTab(int direction);
    Q_INVOKABLE void focusGroup(int index);
    Q_INVOKABLE bool saveFile(QObject *file);
    // Ctrl+S: formats first if the setting is on. The save may finish a moment later.
    Q_INVOKABLE void saveFormatted(QObject *file);
    Q_INVOKABLE bool saveFileAs(QObject *file, const QString &pathOrUrl);
    Q_INVOKABLE bool saveAll();
    Q_INVOKABLE QVariantList modifiedFiles() const;
    Q_INVOKABLE QStringList languages() const;
    Q_INVOKABLE QString relativePath(const QString &path) const;
    Q_INVOKABLE void clearNotice();
    // The window came to the front: pick up what changed outside Editori.
    Q_INVOKABLE void refreshFromDisk();
    // ----- tasks -----
    // What can be run here: [{id, name, command, where, problem}], the ones used last first. `line`: the caret's, 1-based.
    Q_INVOKABLE QVariantList tasks(int line);
    // Saves (if the setting is on) and runs one of them in the terminal. False, with a notice, if it can't.
    Q_INVOKABLE bool runTask(const QString &id);
    // The one that ran last here, if it's still offered.
    Q_INVOKABLE QString lastTask(int line);
    Q_INVOKABLE QStringList recentTasks() const { return m_recentTasks; }
    Q_INVOKABLE void setRecentTasks(const QStringList &ids) { m_recentTasks = ids.mid(0, 20); }
    // Opens the folder's own list, writing an example first if there's none.
    Q_INVOKABLE bool editTasks();

    // ----- snippets -----
    // The ones for the current file: [{name, prefix, detail}]; insertSnippet() takes a place in this list.
    Q_INVOKABLE QVariantList snippetList();
    Q_INVOKABLE bool insertSnippet(int index);
    // Opens the user's own snippets for the current file's language, or for all, starting them if needed.
    Q_INVOKABLE bool editSnippets(bool allLanguages);
    // Keeps the selected lines as a snippet of the user's own.
    Q_INVOKABLE bool saveSnippet(const QString &prefix);

    // Fuzzy-filters display strings; returns [{index, html}] best first.
    Q_INVOKABLE QVariantList fuzzyFilter(const QStringList &items, const QString &query) const;
    Q_INVOKABLE void setNotice(const QString &n);

    // ----- files on disk -----
    // All of these show a notice and return false/empty when they can't, and never overwrite.
    // `name` may contain folders ("a/b.txt"), which are created. Returns the new path.
    Q_INVOKABLE QString createEntry(const QString &dir, const QString &name, bool folder);
    Q_INVOKABLE QString renameEntry(const QString &path, const QString &newName);
    Q_INVOKABLE QString moveEntry(const QString &path, const QString &toDir);
    Q_INVOKABLE bool trashEntry(const QString &path);
    // Open files with unsaved edits at or under a path.
    Q_INVOKABLE int unsavedUnder(const QString &path) const;
    Q_INVOKABLE void showInFileManager(const QString &path);
    Q_INVOKABLE void copyText(const QString &text);

    // ----- sessions: which files a folder had open, and where you were in them -----
    // `views` is [[{line, col, y} per tab] per group]; `ui` is whatever the window wants back.
    // `ticking`: it's only the regular save, which goes easy on very large files.
    // Returns whether all unsaved work is stored with it, to come back next time. `keepUnsaved` off forgets it.
    Q_INVOKABLE bool saveSession(const QVariantList &views, const QVariantMap &ui, bool keepUnsaved = true, bool ticking = false);
    // Reopens the folder's tabs. False if there was nothing to restore.
    Q_INVOKABLE bool restoreSession();
    Q_INVOKABLE QVariantMap sessionUi() const { return m_sessionUi; }
    // Where a restored tab was; each answer is given once.
    Q_INVOKABLE QVariantMap takeView(int group, QObject *file);
    // Opens another folder: closes the saved tabs (unsaved ones stay) and restores that folder's.
    // `unsavedKept`: saveSession() just stored the unsaved ones, so their tabs go too and return with their folder.
    Q_INVOKABLE void switchFolder(const QString &pathOrUrl, bool unsavedKept = false);

signals:
    void rootChanged();
    void groupsChanged();
    void activeChanged();
    void noticeChanged();
    void gitChanged();
    void sessionRestored();
    void recentFoldersChanged();

private:
    EditorGroup *createGroup(int at);
    void dropGroup(int i);  // removes an (empty) group from the list
    int refCount(OpenFile *f) const;
    void release(OpenFile *f);
    OpenFile *fileForPath(const QString &path, QString *error);
    int nextUntitledNumber() const;
    void updateGutter(OpenFile *f);
    void refreshDiff(OpenFile *f);
    void watchFile(OpenFile *f);
    static QString toLocalPath(const QString &pathOrUrl);

    QString findNamedFile(const QString &path, bool precise) const;   // for names in terminal output
    Snippets *m_snippets;
    QVector<Snippets::Entry> m_listed;   // snippets, as last listed
    QVector<Tasks::Task> m_tasks;       // as last listed
    QStringList m_recentTasks;          // ids, last used first
    void adopt(OpenFile *f);   // an open file's connections and settings
    static QString tabKey(const OpenFile *f);
    QString freeUntitledName(const QString &wanted) const;
    QString storeUnsaved(OpenFile *f, bool ticking);   // the name it's kept under, or empty if that failed
    OpenFile *restoreUnsaved(const QJsonObject &tab, QStringList *changed, QHash<QString, OpenFile *> *done);
    void takeSessionLock();
    bool m_sessionLoaded = false;   // what was stored for this folder has been looked at, so it may be replaced
    bool m_lockedOut = false;       // another window has this folder's session
    struct Kept { int revision; QString name; qint64 size; qint64 time; };
    QHash<OpenFile *, Kept> m_kept;
    std::unique_ptr<QLockFile> m_sessionLock;   // held by the one window that saves this folder's session
    QString sessionFile() const;
    QString relocate(const QString &from, const QString &to);
    void closeEverywhere(OpenFile *f);
    // True (with a notice) if a tab other than those under `except` still stands for this path.
    bool heldByTab(const QString &path, const QString &except = {});
    void diskChanged();
    FilePicker *m_picker;
    GitClone *m_cloner;
    static QStringList storedFolders();
    QTimer m_trim;   // gives memory back to the system some time after files were closed

    Prefs *m_prefs;
    ColorScheme *m_colors;
    QVariantMap m_sessionUi;
    QHash<QString, QVariantMap> m_views;   // "group|path" -> where a restored tab was
    QByteArray m_lastSession;
    QPoint m_startPlace;
    bool m_sessionActive = false;   // false when only a file was opened: its folder's session is left alone
    FileTreeModel *m_tree;
    FileIndex *m_index;
    ProjectSearch *m_search;
    TerminalList *m_terminals;
    GitRepos *m_repos;
    GitBlame *m_blame;
    GitLog *m_gitLog;
    LanguageService *m_lang;
    QVector<EditorGroup *> m_groups;
    GroupListModel *m_groupModel;
    QVector<OpenFile *> m_files;
    int m_active = 0;
    QString m_notice;
};
