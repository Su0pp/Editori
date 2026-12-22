#include "openfile.h"
#include "textsearch.h"
#include "document.h"
#include "highlighter.h"
#include "gitgutter.h"
#include "diffinfo.h"
#include "conflicts.h"
#include "diagnostics.h"
#include "indent.h"
#include <QDir>
#include <QFile>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QImageReader>
#include <QSaveFile>
#include <QStringDecoder>

static constexpr qint64 kMaxFileSize = 64 * 1024 * 1024;

OpenFile::OpenFile(QObject *parent)
    : QObject(parent), m_doc(new Document(this)), m_hl(new Highlighter(m_doc, this)), m_gutter(new GitGutter(this)),
      m_diagnostics(new Diagnostics(this)), m_conflicts(new Conflicts(m_doc, this))
{
    m_diagnostics->setDocument(m_doc);
    m_gutter->setDocumentObject(m_doc);
    connect(m_doc, &Document::modifiedChanged, this, &OpenFile::modifiedChanged);
    connect(m_doc, &Document::contentsChanged, this, [this] { ++m_revision; });
    connect(m_doc, &Document::indentChanged, this, &OpenFile::indentChanged);
    connect(m_hl, &Highlighter::definitionChanged, this, &OpenFile::languageChanged);
    connect(m_hl, &Highlighter::definitionChanged, this, [this] { if (!m_indentPref.isEmpty()) applyIndent(m_indentPref); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this](const QString &p) {
        if (p != m_path) return;
        const QString n = reloadFromDisk();
        if (!n.isEmpty()) emit diskNotice(n);
    });
}

OpenFile::~OpenFile() = default;

QObject *OpenFile::document() const { return m_doc; }
QObject *OpenFile::highlighter() const { return m_hl; }
QObject *OpenFile::gitGutterObject() const { return m_gutter; }
QObject *OpenFile::diagnosticsObject() const { return m_diagnostics; }
QObject *OpenFile::diffInfoObject() const { return m_diffInfo; }

void OpenFile::makeDiff(const QString &sourcePath, bool staged)
{
    m_isDiff = true;
    m_diffSource = sourcePath;
    m_diffStaged = staged;
    if (!m_diffInfo) m_diffInfo = new DiffInfo(this);
    m_untitledName = QFileInfo(sourcePath).fileName() + (staged ? QStringLiteral(" (staged)") : QStringLiteral(" (changes)"));
    m_hl->setDefinitionForFile(sourcePath);
    m_doc->setReadOnly(true);
    emit identityChanged();
}

void OpenFile::makeCommitDiff(const QString &sourcePath, const QString &commit, const QString &oldSpec, const QString &newSpec)
{
    m_oldSpec = oldSpec;
    m_newSpec = newSpec;
    makeDiff(sourcePath, false);
    m_untitledName = QFileInfo(sourcePath).fileName() + QStringLiteral(" (") + commit + QLatin1Char(')');
    emit identityChanged();
}

QObject *OpenFile::conflictsObject() const { return m_conflicts; }

QByteArray OpenFile::fileBytes() const
{
    if (!m_doc->isModified() && !m_lastSaved.isEmpty()) return m_lastSaved;   // mixed line endings and all
    QByteArray data = m_doc->text().toUtf8();
    if (m_bom) data.prepend("\xEF\xBB\xBF");
    return data;
}

void OpenFile::setDiff(const InlineDiff &diff)
{
    // Refreshes fire on every save and window focus; an unchanged diff must not reset the view.
    if (m_hasDiff && diff.lines == m_lastDiff.lines && diff.kinds == m_lastDiff.kinds
        && diff.oldNumbers == m_lastDiff.oldNumbers && diff.newNumbers == m_lastDiff.newNumbers)
        return;
    m_hasDiff = true;
    m_lastDiff = diff;
    m_doc->setReadOnly(false);
    m_doc->setText(diff.lines.join(QLatin1Char('\n')));
    m_doc->setReadOnly(true);
    m_diffInfo->set(diff);
}
bool OpenFile::isModified() const { return m_doc->isModified(); }
QString OpenFile::languageName() const { return m_hl->definitionName(); }
QString OpenFile::name() const { return isUntitled() ? m_untitledName : QFileInfo(m_path).fileName(); }
QString OpenFile::suffix() const { return QFileInfo(name()).suffix().toLower(); }
QString OpenFile::eolName() const
{
    return m_doc->buffer().eol() == QLatin1String("\r\n") ? QStringLiteral("CRLF") : QStringLiteral("LF");
}

QString OpenFile::indentName() const
{
    return (m_doc->insertSpaces() ? tr("Spaces: %1") : tr("Tabs: %1")).arg(m_doc->tabWidth());
}

void OpenFile::applyIndent(const QString &pref)
{
    m_indentPref = pref;
    if (m_indentChosen) return;
    const bool makefile = languageName() == QLatin1String("Makefile");   // tabs are part of its syntax
    if (makefile) { m_doc->setIndent(false, pref.toInt() ? pref.toInt() : 4); return; }
    if (pref == QLatin1String("tab")) { m_doc->setIndent(false, 4); return; }
    if (const int w = pref.toInt()) { m_doc->setIndent(true, w); return; }
    const IndentStyle s = detectIndent(m_doc->buffer().lines());
    const bool tabs = languageName() == QLatin1String("Go");   // gofmt's style
    if (s.found && !(tabs && s.spaces)) m_doc->setIndent(s.spaces, s.width);
    else m_doc->setIndent(!tabs, 4);
}

void OpenFile::chooseIndent(bool spaces, int width)
{
    m_indentChosen = true;
    m_doc->setIndent(spaces, width);
}

void OpenFile::setLanguage(const QString &name) { m_hl->setDefinitionByName(name); }

void OpenFile::watch()
{
    if (!m_watcher.files().isEmpty()) m_watcher.removePaths(m_watcher.files());
    if (!m_path.isEmpty() && QFileInfo::exists(m_path)) m_watcher.addPath(m_path);
}

bool OpenFile::decode(const QByteArray &data, const QString &name, QString *text, bool *bom, QString *error, bool anything)
{
    if (!anything && data.left(8192).contains('\0')) {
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

bool OpenFile::isImagePath(const QString &path)
{
    static const QSet<QByteArray> formats = [] {
        const QList<QByteArray> all = QImageReader::supportedImageFormats();
        QSet<QByteArray> s(all.begin(), all.end());
        for (const char *text : {"svg", "svgz", "xpm", "xbm", "pdf"}) s.remove(text);   // text (or not a picture)
        return s;
    }();
    return formats.contains(QFileInfo(path).suffix().toLower().toLatin1());
}

void OpenFile::relocate(const QString &path)
{
    const QString old = m_path;
    m_path = path;
    watch();
    if (QFileInfo(old).suffix() != QFileInfo(path).suffix() || languageName() == QLatin1String("Plain Text")) m_hl->setDefinitionForFile(path);
    emit identityChanged();
}

bool OpenFile::load(const QString &path, QString *error)
{
    const QString fileName = QFileInfo(path).fileName();
    if (isImagePath(path)) {
        if (!QFileInfo(path).isReadable()) { *error = tr("Couldn't open %1.").arg(fileName); return false; }
        m_isImage = true;
        m_path = path;
        m_doc->setReadOnly(true);
        watch();
        emit identityChanged();
        return true;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        *error = tr("Couldn't open %1: %2").arg(fileName, f.errorString());
        return false;
    }
    if (f.size() > kMaxFileSize) {
        *error = tr("%1 is larger than 64 MB, so Editori won't open it.").arg(fileName);
        return false;
    }
    const QByteArray data = f.readAll();
    QString text;
    bool bom = false;
    if (!decode(data, fileName, &text, &bom, error)) return false;
    m_path = path;
    m_bom = bom;
    m_lastSaved = data;
    m_savedHash.clear();
    m_stale = false;
    m_hl->setDefinitionForFile(path);
    m_doc->setText(text);
    m_conflicts->refresh();
    watch();
    emit identityChanged();
    emit modifiedChanged();
    return true;
}

bool OpenFile::save(QString *error)
{
    if (m_isImage) return true;
    if (m_path.isEmpty()) { *error = tr("This file has no name yet."); return false; }
    const QByteArray data = fileBytes();
    QDir().mkpath(QFileInfo(m_path).path());   // its folder may have been deleted meanwhile
    QSaveFile f(m_path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) {
        *error = tr("Couldn't save %1: %2").arg(name(), f.errorString());
        return false;
    }
    m_lastSaved = data;
    m_savedHash.clear();
    m_stale = false;
    m_doc->markSaved();
    watch();
    emit modifiedChanged();
    emit saved();
    return true;
}

bool OpenFile::saveAs(const QString &path, QString *error)
{
    const QString old = m_path;
    m_path = path;
    if (!save(error)) { m_path = old; return false; }
    if (old.isEmpty() || QFileInfo(old).suffix() != QFileInfo(path).suffix())
        m_hl->setDefinitionForFile(path);
    emit identityChanged();
    return true;
}

QByteArray OpenFile::savedHash() const
{
    if (m_savedHash.isEmpty()) m_savedHash = QCryptographicHash::hash(m_lastSaved, QCryptographicHash::Sha1).toHex();
    return m_savedHash;
}

bool OpenFile::restoreUnsaved(const QByteArray &bytes, bool stale)
{
    QString text, error;
    bool bom = false;
    if (!decode(bytes, name(), &text, &bom, &error, true)) return false;
    text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    // As one edit of the lines that differ, so that undoing it gives the file as it is on disk.
    const QStringList now = text.split(QLatin1Char('\n'));
    const int n = m_doc->lineCount();
    int top = 0, bottom = 0;
    while (top < n && top < now.size() && m_doc->line(top) == now.at(top)) ++top;
    if (top == n && n == now.size()) return true;   // nothing to restore
    while (bottom < n - top && bottom < now.size() - top && m_doc->line(n - 1 - bottom) == now.at(now.size() - 1 - bottom)) ++bottom;
    QStringList middle = now.mid(top, now.size() - top - bottom);
    TextRange r;
    if (n - top - bottom > 0 && !middle.isEmpty()) {
        r.a = {top, 0};
        r.b = {n - 1 - bottom, int(m_doc->line(n - 1 - bottom).size())};
        m_doc->replaceRanges({r}, {middle.join(QLatin1Char('\n'))});
    } else if (bottom > 0) {   // whole lines came or went above some that stay
        r.a = {top, 0};
        r.b = {n - bottom, 0};
        m_doc->replaceRanges({r}, {middle.isEmpty() ? QString() : middle.join(QLatin1Char('\n')) + QLatin1Char('\n')});
    } else {                   // the same at the end
        r.a = {top - 1, int(m_doc->line(top - 1).size())};
        r.b = m_doc->buffer().endPos();
        m_doc->replaceRanges({r}, {middle.isEmpty() ? QString() : QLatin1Char('\n') + middle.join(QLatin1Char('\n'))});
    }
    m_doc->setCursor({0, 0});
    m_stale = stale;
    return true;
}

bool OpenFile::recover(const QString &path, const QByteArray &bytes)
{
    QString text, error;
    bool bom = false;
    if (!decode(bytes, path, &text, &bom, &error, true)) return false;
    m_path = path;
    m_bom = bom;
    m_stale = !path.isEmpty();
    if (!path.isEmpty()) m_hl->setDefinitionForFile(path);
    m_doc->setText(text);
    m_doc->markUnsaved();
    m_conflicts->refresh();
    watch();
    emit identityChanged();
    return true;
}

bool OpenFile::differsOnDisk() const
{
    if (m_path.isEmpty() || m_isImage) return false;
    if (m_stale) return true;
    QFile f(m_path);
    return !f.open(QIODevice::ReadOnly) || f.size() != m_lastSaved.size() || f.readAll() != m_lastSaved;
}

QString OpenFile::reloadFromDisk()
{
    QFile f(m_path);
    if (m_path.isEmpty()) return {};
    if (!f.exists()) return tr("%1 was deleted on disk.").arg(name());
    watch();  // an atomic replace drops the watch
    if (m_isImage) { ++m_imageRevision; emit imageChanged(); return {}; }
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QByteArray data = f.readAll();
    if (data == m_lastSaved) return {};
    if (m_doc->isModified()) return tr("%1 changed on disk. Saving will overwrite those changes.").arg(name());
    QString text, error;
    bool bom = false;
    if (!decode(data, name(), &text, &bom, &error))
        return tr("%1 changed on disk and can't be reloaded: %2").arg(name(), error);
    const TextPos keep = m_doc->primary().pos;
    m_bom = bom;
    m_lastSaved = data;
    m_savedHash.clear();
    m_stale = false;
    m_doc->setText(text);
    if (!m_indentPref.isEmpty()) applyIndent(m_indentPref);
    m_doc->setCursor(keep);
    return {};
}

#include "moc_openfile.cpp"
