#include "prefs.h"
#include <QFontDatabase>
#include <QSettings>

static void store(const char *key, const QVariant &v) { QSettings().setValue(QStringLiteral("prefs/") + QLatin1String(key), v); }
static QVariant load(const char *key, const QVariant &fallback) { return QSettings().value(QStringLiteral("prefs/") + QLatin1String(key), fallback); }

Prefs::Prefs(QObject *parent) : QObject(parent)
{
    setColorMode(load("colorMode", m_colorMode).toString());
    setEditorFont(load("editorFont", m_editorFont).toString());
    setFontSize(load("fontSize", m_fontSize).toDouble());
    setLineSpacing(load("lineSpacing", m_lineSpacing).toDouble());
    setMinimap(load("minimap", m_minimap).toBool());
    setBlame(load("blame", m_blame).toBool());
    setScrollSpeed(load("scrollSpeed", m_scrollSpeed).toDouble());
    setIndent(load("indent", m_indent).toString());
    setAutoClose(load("autoClose", m_autoClose).toBool());
    setFormatOnSave(load("formatOnSave", m_formatOnSave).toBool());
    setSaveBeforeTask(load("saveBeforeTask", m_saveBeforeTask).toBool());
    setKeepUnsaved(load("keepUnsaved", m_keepUnsaved).toBool());
    setSnippets(load("snippets", m_snippets).toBool());
    setSwatches(load("swatches", m_swatches).toBool());
    setLanguageServers(load("languageServers", m_languageServers).toBool());
    setRestoreSession(load("restoreSession", m_restoreSession).toBool());
    setTerminalFontSize(load("terminalFontSize", m_terminalFontSize).toDouble());
    setTerminalShell(load("terminalShell", m_terminalShell).toString());
}

QStringList Prefs::monospaceFonts() const
{
    QStringList out;
    for (const QString &f : QFontDatabase::families())
        if (QFontDatabase::isFixedPitch(f) && !QFontDatabase::isPrivateFamily(f) && !f.contains(QLatin1String("Emoji"))) out << f;
    return out;
}

void Prefs::reset()
{
    setColorMode(QStringLiteral("wallpaper"));
    setEditorFont(QString());
    setFontSize(11.0);
    setLineSpacing(1.45);
    setMinimap(true);
    setBlame(true);
    setScrollSpeed(1.0);
    setIndent(QStringLiteral("auto"));
    setAutoClose(true);
    setFormatOnSave(false);
    setSaveBeforeTask(true);
    setKeepUnsaved(true);
    setSnippets(true);
    setSwatches(true);
    setLanguageServers(true);
    setRestoreSession(true);
    setTerminalFontSize(10.5);
    setTerminalShell(QString());
}

void Prefs::setColorMode(const QString &v)
{
    const QString next = v;
    if (next == m_colorMode) return;
    m_colorMode = next;
    store("colorMode", next);
    emit colorModeChanged();
}

void Prefs::setEditorFont(const QString &v)
{
    const QString next = v;
    if (next == m_editorFont) return;
    m_editorFont = next;
    store("editorFont", next);
    emit editorFontChanged();
}

void Prefs::setFontSize(double v)
{
    const double next = qBound(6.0, v, 40.0);
    if (next == m_fontSize) return;
    m_fontSize = next;
    store("fontSize", next);
    emit fontSizeChanged();
}

void Prefs::setLineSpacing(double v)
{
    const double next = qBound(1.0, v, 2.5);
    if (next == m_lineSpacing) return;
    m_lineSpacing = next;
    store("lineSpacing", next);
    emit lineSpacingChanged();
}

void Prefs::setBlame(bool v)
{
    if (v == m_blame) return;
    m_blame = v;
    store("blame", v);
    emit blameChanged();
}

void Prefs::setMinimap(bool v)
{
    const bool next = v;
    if (next == m_minimap) return;
    m_minimap = next;
    store("minimap", next);
    emit minimapChanged();
}

void Prefs::setScrollSpeed(double v)
{
    const double next = qBound(0.25, v, 5.0);
    if (next == m_scrollSpeed) return;
    m_scrollSpeed = next;
    store("scrollSpeed", next);
    emit scrollSpeedChanged();
}

void Prefs::setIndent(const QString &v)
{
    const QString next = v;
    if (next == m_indent) return;
    m_indent = next;
    store("indent", next);
    emit indentChanged();
}

void Prefs::setAutoClose(bool v)
{
    const bool next = v;
    if (next == m_autoClose) return;
    m_autoClose = next;
    store("autoClose", next);
    emit autoCloseChanged();
}

void Prefs::setSaveBeforeTask(bool v)
{
    if (v == m_saveBeforeTask) return;
    m_saveBeforeTask = v;
    store("saveBeforeTask", v);
    emit saveBeforeTaskChanged();
}

void Prefs::setKeepUnsaved(bool v)
{
    if (v == m_keepUnsaved) return;
    m_keepUnsaved = v;
    store("keepUnsaved", v);
    emit keepUnsavedChanged();
}

void Prefs::setSnippets(bool v)
{
    if (v == m_snippets) return;
    m_snippets = v;
    store("snippets", v);
    emit snippetsChanged();
}

void Prefs::setSwatches(bool v)
{
    if (v == m_swatches) return;
    m_swatches = v;
    store("swatches", v);
    emit swatchesChanged();
}

void Prefs::setFormatOnSave(bool v)
{
    const bool next = v;
    if (next == m_formatOnSave) return;
    m_formatOnSave = next;
    store("formatOnSave", next);
    emit formatOnSaveChanged();
}

void Prefs::setLanguageServers(bool v)
{
    const bool next = v;
    if (next == m_languageServers) return;
    m_languageServers = next;
    store("languageServers", next);
    emit languageServersChanged();
}

void Prefs::setRestoreSession(bool v)
{
    const bool next = v;
    if (next == m_restoreSession) return;
    m_restoreSession = next;
    store("restoreSession", next);
    emit restoreSessionChanged();
}

void Prefs::setTerminalFontSize(double v)
{
    const double next = qBound(6.0, v, 40.0);
    if (next == m_terminalFontSize) return;
    m_terminalFontSize = next;
    store("terminalFontSize", next);
    emit terminalFontSizeChanged();
}

void Prefs::setTerminalShell(const QString &v)
{
    const QString next = v;
    if (next == m_terminalShell) return;
    m_terminalShell = next;
    store("terminalShell", next);
    emit terminalShellChanged();
}

#include "moc_prefs.cpp"
