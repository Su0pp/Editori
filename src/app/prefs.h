#pragma once
#include <QObject>
#include <QStringList>

// Everything on the settings page. Changes apply at once and are saved to
// ~/.config/Editori/Editori.conf.
class Prefs : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString colorMode READ colorMode WRITE setColorMode NOTIFY colorModeChanged)
    Q_PROPERTY(QString editorFont READ editorFont WRITE setEditorFont NOTIFY editorFontChanged)
    Q_PROPERTY(double fontSize READ fontSize WRITE setFontSize NOTIFY fontSizeChanged)
    Q_PROPERTY(double lineSpacing READ lineSpacing WRITE setLineSpacing NOTIFY lineSpacingChanged)
    Q_PROPERTY(bool minimap READ minimap WRITE setMinimap NOTIFY minimapChanged)
    Q_PROPERTY(bool blame READ blame WRITE setBlame NOTIFY blameChanged)
    Q_PROPERTY(double scrollSpeed READ scrollSpeed WRITE setScrollSpeed NOTIFY scrollSpeedChanged)
    Q_PROPERTY(QString indent READ indent WRITE setIndent NOTIFY indentChanged)
    Q_PROPERTY(bool autoClose READ autoClose WRITE setAutoClose NOTIFY autoCloseChanged)
    Q_PROPERTY(bool formatOnSave READ formatOnSave WRITE setFormatOnSave NOTIFY formatOnSaveChanged)
    Q_PROPERTY(bool saveBeforeTask READ saveBeforeTask WRITE setSaveBeforeTask NOTIFY saveBeforeTaskChanged)
    Q_PROPERTY(bool languageServers READ languageServers WRITE setLanguageServers NOTIFY languageServersChanged)
    Q_PROPERTY(bool restoreSession READ restoreSession WRITE setRestoreSession NOTIFY restoreSessionChanged)
    Q_PROPERTY(bool keepUnsaved READ keepUnsaved WRITE setKeepUnsaved NOTIFY keepUnsavedChanged)
    Q_PROPERTY(bool snippets READ snippets WRITE setSnippets NOTIFY snippetsChanged)
    Q_PROPERTY(bool swatches READ swatches WRITE setSwatches NOTIFY swatchesChanged)
    Q_PROPERTY(double terminalFontSize READ terminalFontSize WRITE setTerminalFontSize NOTIFY terminalFontSizeChanged)
    Q_PROPERTY(QString terminalShell READ terminalShell WRITE setTerminalShell NOTIFY terminalShellChanged)
public:
    explicit Prefs(QObject *parent = nullptr);
    Q_INVOKABLE void reset();
    Q_INVOKABLE QStringList monospaceFonts() const;

    QString colorMode() const { return m_colorMode; }
    void setColorMode(const QString &v);
    QString editorFont() const { return m_editorFont; }
    void setEditorFont(const QString &v);
    double fontSize() const { return m_fontSize; }
    void setFontSize(double v);
    double lineSpacing() const { return m_lineSpacing; }
    void setLineSpacing(double v);
    bool minimap() const { return m_minimap; }
    void setMinimap(bool v);
    bool blame() const { return m_blame; }
    void setBlame(bool v);
    double scrollSpeed() const { return m_scrollSpeed; }
    void setScrollSpeed(double v);
    QString indent() const { return m_indent; }
    void setIndent(const QString &v);
    bool autoClose() const { return m_autoClose; }
    void setAutoClose(bool v);
    bool formatOnSave() const { return m_formatOnSave; }
    void setFormatOnSave(bool v);
    bool saveBeforeTask() const { return m_saveBeforeTask; }
    void setSaveBeforeTask(bool v);
    bool languageServers() const { return m_languageServers; }
    void setLanguageServers(bool v);
    bool restoreSession() const { return m_restoreSession; }
    void setRestoreSession(bool v);
    bool keepUnsaved() const { return m_keepUnsaved; }
    void setKeepUnsaved(bool v);
    bool snippets() const { return m_snippets; }
    void setSnippets(bool v);
    bool swatches() const { return m_swatches; }
    void setSwatches(bool v);
    double terminalFontSize() const { return m_terminalFontSize; }
    void setTerminalFontSize(double v);
    QString terminalShell() const { return m_terminalShell; }
    void setTerminalShell(const QString &v);

signals:
    void colorModeChanged();
    void editorFontChanged();
    void fontSizeChanged();
    void lineSpacingChanged();
    void minimapChanged();
    void blameChanged();
    void scrollSpeedChanged();
    void indentChanged();
    void autoCloseChanged();
    void formatOnSaveChanged();
    void saveBeforeTaskChanged();
    void languageServersChanged();
    void restoreSessionChanged();
    void keepUnsavedChanged();
    void snippetsChanged();
    void swatchesChanged();
    void terminalFontSizeChanged();
    void terminalShellChanged();

private:
    QString m_colorMode = QStringLiteral("wallpaper");
    QString m_editorFont = QString();
    double m_fontSize = 11.0;
    double m_lineSpacing = 1.45;
    bool m_minimap = true;
    bool m_blame = true;
    double m_scrollSpeed = 1.0;
    QString m_indent = QStringLiteral("auto");
    bool m_autoClose = true;
    bool m_formatOnSave = false;
    bool m_saveBeforeTask = true;
    bool m_languageServers = true;
    bool m_restoreSession = true;
    bool m_keepUnsaved = true;
    bool m_snippets = true;
    bool m_swatches = true;
    double m_terminalFontSize = 10.5;
    QString m_terminalShell = QString();
};
