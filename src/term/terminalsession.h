#pragma once
#include <QColor>
#include <QObject>
#include <QPoint>
#include <QVector>
#include <deque>
#include <vterm.h>

class Pty;

// One shell running in a pseudo-terminal, emulated by libvterm, with its own scrollback.
class TerminalSession : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(bool running READ isRunning NOTIFY runningChanged)
    Q_PROPERTY(int exitCode READ exitCode NOTIFY runningChanged)
    Q_PROPERTY(int rows READ rows NOTIFY sizeChanged)
    Q_PROPERTY(int cols READ cols NOTIFY sizeChanged)
public:
    struct Cell {
        QString text;      // empty for blank cells and the right half of wide characters
        QColor fg, bg;
        bool bold = false, italic = false, underline = false, reverse = false, defaultBg = true;
        int width = 1;     // 2 for wide characters, 0 for their right half
    };
    static constexpr int kScrollback = 10000;

    explicit TerminalSession(QObject *parent = nullptr);
    ~TerminalSession() override;

    bool start(const QString &program, const QStringList &args, const QString &cwd);
    bool startShell(const QString &cwd, const QString &command = {});
    void resize(int cols, int rows);
    int rows() const { return m_rows; }
    int cols() const { return m_cols; }

    Cell cell(int row, int col) const;  // row < 0 reads scrollback (-1 = newest)
    QString lineText(int row) const;
    int scrollbackLines() const { return int(m_scrollback.size()); }
    QPoint cursor() const { return m_cursor; }  // x = col, y = row
    bool cursorVisible() const { return m_cursorVisible; }
    bool altScreen() const { return m_altScreen; }
    QString title() const { return m_title; }
    bool isRunning() const { return m_running; }
    int exitCode() const { return m_exitCode; }
    qint64 pid() const;
    // Mouse reporting requested by the running program (vim, htop, ...).
    bool mouseReporting() const { return m_mouseMode != 0; }
    void mouseMove(int row, int col, Qt::KeyboardModifiers mods);
    void mouseButton(int button, bool pressed, Qt::KeyboardModifiers mods);  // 1 left, 2 middle, 3 right, 4/5 wheel

    Q_INVOKABLE void sendText(const QString &text);
    void sendKey(int qtKey, Qt::KeyboardModifiers mods, const QString &text);
    Q_INVOKABLE void paste(const QString &text);
    Q_INVOKABLE void terminate();

    static QColor paletteColor(int index);
    // 16 palette colours, foreground, background: for every session after applyColors().
    static void setColors(const QVector<QColor> &colors);
    void applyColors();
    QColor defaultForeground() const;
    QColor defaultBackground() const;

    // libvterm callbacks
    void onDamage();
    void onCursorMoved(int row, int col, bool visible);
    void onTitle(const QString &fragment, bool initial, bool final);
    void onCursorVisible(bool v) { m_cursorVisible = v; }
    void onAltScreen(bool on) { m_altScreen = on; }
    void onMouseMode(int mode) { m_mouseMode = mode; }
    void onPushLine(int cols, const VTermScreenCell *cells);
    bool onPopLine(int cols, VTermScreenCell *cells);
    void onOutput(const char *bytes, size_t len);
    void onBell() { emit bell(); }

signals:
    void updated();
    void titleChanged();
    void runningChanged();
    void sizeChanged();
    void finished();
    void bell();
    void scrollbackPushed(int lines);

private:
    Cell convert(const VTermScreenCell &c) const;
    void onData(const QByteArray &data);

    VTerm *m_vt = nullptr;
    VTermScreen *m_screen = nullptr;
    Pty *m_pty = nullptr;
    int m_rows = 24, m_cols = 80;
    std::deque<QVector<VTermScreenCell>> m_scrollback;  // raw cells, trailing blanks trimmed; converted on read
    QPoint m_cursor;
    bool m_cursorVisible = true;
    bool m_altScreen = false;
    int m_mouseMode = 0;
    bool m_batchOutput = false;   // collect libvterm output while encoding a paste/text, write once
    QByteArray m_outBuf;
    QString m_title;
    QString m_titleBuf;
    bool m_running = false;
    int m_exitCode = 0;
};
