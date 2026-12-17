#include "workspace.h"
#include "document.h"
#include "highlighter.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QStringDecoder>
#include <QUrl>

static constexpr qint64 kMaxFileSize = 64 * 1024 * 1024;

Workspace::Workspace(QObject *parent)
    : QObject(parent), m_tree(new FileTreeModel(this)), m_doc(new Document(this)), m_hl(new Highlighter(m_doc, this))
{
    connect(m_doc, &Document::modifiedChanged, this, &Workspace::modifiedChanged);
    connect(m_tree, &FileTreeModel::rootPathChanged, this, &Workspace::rootChanged);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &Workspace::onFileChangedOnDisk);
}

Workspace::~Workspace() = default;

QObject *Workspace::document() const { return m_doc; }
QObject *Workspace::highlighter() const { return m_hl; }
bool Workspace::isModified() const { return m_doc->isModified(); }
QString Workspace::languageName() const { return m_hl->definitionName(); }
QString Workspace::eolName() const { return m_doc->buffer().eol() == QLatin1String("\r\n") ? QStringLiteral("CRLF") : QStringLiteral("LF"); }
QString Workspace::rootName() const { return rootPath().isEmpty() ? QString() : QFileInfo(rootPath()).fileName(); }
QString Workspace::currentName() const { return m_path.isEmpty() ? QString() : QFileInfo(m_path).fileName(); }

QString Workspace::relativePath() const
{
    if (m_path.isEmpty()) return {};
    if (!rootPath().isEmpty() && m_path.startsWith(rootPath() + QLatin1Char('/')))
        return QDir(rootPath()).relativeFilePath(m_path);
    return m_path;
}

QString Workspace::toLocalPath(const QString &pathOrUrl)
{
    if (pathOrUrl.startsWith(QLatin1String("file:"))) return QUrl(pathOrUrl).toLocalFile();
    return QDir::cleanPath(QFileInfo(pathOrUrl).absoluteFilePath());
}

void Workspace::setNotice(const QString &n)
{
    if (n == m_notice) return;
    m_notice = n;
    emit noticeChanged();
}

void Workspace::clearNotice() { setNotice(QString()); }

void Workspace::openFolder(const QString &pathOrUrl)
{
    const QString path = toLocalPath(pathOrUrl);
    if (!QFileInfo(path).isDir()) { setNotice(tr("Couldn't open folder %1").arg(path)); return; }
    m_tree->setRootPath(path);
    QSettings().setValue(QStringLiteral("lastFolder"), path);
}

QString Workspace::lastFolder() const
{
    const QString p = QSettings().value(QStringLiteral("lastFolder")).toString();
    return QFileInfo(p).isDir() ? p : QString();
}

void Workspace::openFromCommandLine(const QString &arg)
{
    const QString path = toLocalPath(arg);
    const QFileInfo fi(path);
    if (fi.isDir()) { openFolder(path); return; }
    if (rootPath().isEmpty() || !path.startsWith(rootPath() + QLatin1Char('/')))
        openFolder(fi.absolutePath());
    openFile(path);
}

bool Workspace::openFile(const QString &pathOrUrl)
{
    const QString path = toLocalPath(pathOrUrl);
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        setNotice(tr("Couldn't open %1: %2").arg(QFileInfo(path).fileName(), f.errorString()));
        return false;
    }
    if (f.size() > kMaxFileSize) {
        setNotice(tr("%1 is larger than 64 MB, so Editori won't open it.").arg(QFileInfo(path).fileName()));
        return false;
    }
    const QByteArray data = f.readAll();
    QString text, error;
    bool bom = false;
    if (!decode(data, QFileInfo(path).fileName(), &text, &bom, &error)) {
        setNotice(error);
        return false;
    }
    m_bom = bom;

    if (!m_path.isEmpty()) m_watcher.removePath(m_path);
    m_path = path;
    m_lastSaved = data;
    m_watcher.addPath(m_path);
    m_hl->setDefinitionForFile(path);
    m_doc->setText(text);
    clearNotice();
    emit fileChanged();
    emit modifiedChanged();
    return true;
}

bool Workspace::decode(const QByteArray &data, const QString &name, QString *text, bool *bom, QString *error)
{
    if (data.left(8192).contains('\0')) {
        *error = tr("%1 looks like a binary file, so Editori won't open it as text.").arg(name);
        return false;
    }
    QStringDecoder dec(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    *text = dec.decode(data);
    if (dec.hasError()) {
        *error = tr("%1 isn't UTF-8 text, so Editori won't open it.").arg(name);
        return false;
    }
    // QStringDecoder drops a leading BOM itself, so detect it on the raw bytes.
    *bom = data.startsWith("\xEF\xBB\xBF");
    if (text->startsWith(QChar(0xFEFF))) text->remove(0, 1);
    return true;
}

bool Workspace::save()
{
    if (m_path.isEmpty()) return false;
    QByteArray data = m_doc->text().toUtf8();
    if (m_bom) data.prepend("\xEF\xBB\xBF");
    QSaveFile f(m_path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) {
        setNotice(tr("Couldn't save %1: %2").arg(currentName(), f.errorString()));
        return false;
    }
    m_lastSaved = data;
    m_doc->markSaved();
    if (!m_watcher.files().contains(m_path)) m_watcher.addPath(m_path);
    emit modifiedChanged();
    return true;
}

void Workspace::closeFile()
{
    if (!m_path.isEmpty()) m_watcher.removePath(m_path);
    m_path.clear();
    m_hl->setDefinitionForFile(QString());
    m_doc->setText(QString());
    emit fileChanged();
    emit modifiedChanged();
}

void Workspace::onFileChangedOnDisk(const QString &path)
{
    if (path == m_path) reloadFromDisk();
}

void Workspace::reloadFromDisk()
{
    const QString path = m_path;
    QFile f(path);
    if (!f.exists()) { setNotice(tr("%1 was deleted on disk.").arg(currentName())); return; }
    if (!m_watcher.files().contains(path)) m_watcher.addPath(path);  // atomic replace drops the watch
    if (!f.open(QIODevice::ReadOnly)) return;
    const QByteArray data = f.readAll();
    if (data == m_lastSaved) return;
    if (m_doc->isModified()) {
        setNotice(tr("%1 changed on disk. Saving will overwrite those changes.").arg(currentName()));
        return;
    }
    QString text, error;
    bool bom = false;
    if (!decode(data, currentName(), &text, &bom, &error)) {
        setNotice(tr("%1 changed on disk and can't be reloaded: %2").arg(currentName(), error));
        return;
    }
    const TextPos keep = m_doc->primary().pos;
    m_bom = bom;
    m_lastSaved = data;
    m_doc->setText(text);
    m_doc->setCursor(keep);
}

#include "moc_workspace.cpp"
