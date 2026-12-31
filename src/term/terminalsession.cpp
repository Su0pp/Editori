#include "terminalsession.h"
#include "ptyprocess.h"
#include <QDir>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <vterm.h>

// ---------- libvterm glue ----------

VTermModifier toModsPublic(Qt::KeyboardModifiers m);
static TerminalSession *S(void *user) { return static_cast<TerminalSession *>(user); }

static int cbDamage(VTermRect, void *user) { S(user)->onDamage(); return 1; }
static int cbMoveCursor(VTermPos pos, VTermPos, int visible, void *user)
{
    S(user)->onCursorMoved(pos.row, pos.col, visible);
    return 1;
}
static int cbSetTermProp(VTermProp prop, VTermValue *val, void *user)
{
    switch (prop) {
    case VTERM_PROP_TITLE:
        S(user)->onTitle(QString::fromUtf8(val->string.str, int(val->string.len)), val->string.initial, val->string.final);
        break;
    case VTERM_PROP_CURSORVISIBLE: S(user)->onCursorVisible(val->boolean); break;
    case VTERM_PROP_ALTSCREEN: S(user)->onAltScreen(val->boolean); break;
    case VTERM_PROP_MOUSE: S(user)->onMouseMode(val->number); break;
    default: break;
    }
    return 1;
}
static int cbBell(void *user) { S(user)->onBell(); return 1; }
static int cbPushLine(int cols, const VTermScreenCell *cells, void *user) { S(user)->onPushLine(cols, cells); return 1; }
static int cbPopLine(int cols, VTermScreenCell *cells, void *user) { return S(user)->onPopLine(cols, cells) ? 1 : 0; }
static void cbOutput(const char *s, size_t len, void *user) { S(user)->onOutput(s, len); }

static const VTermScreenCallbacks kCallbacks = {
    cbDamage, nullptr /*moverect*/, cbMoveCursor, cbSetTermProp, cbBell, nullptr /*resize*/,
    cbPushLine, cbPopLine,
#if VTERM_VERSION_MAJOR > 0 || VTERM_VERSION_MINOR >= 3
    nullptr /*sb_clear*/,
#endif
};

// Tokyo Night terminal palette: 16 colours, foreground, background.
static QVector<QColor> &termColors()
{
    static QVector<QColor> p = {
        QColor("#15161e"), QColor("#f7768e"), QColor("#9ece6a"), QColor("#e0af68"),
        QColor("#7aa2f7"), QColor("#bb9af7"), QColor("#7dcfff"), QColor("#a9b1d6"),
        QColor("#414868"), QColor("#ff7a93"), QColor("#b9f27c"), QColor("#ff9e64"),
        QColor("#7da6ff"), QColor("#bb9af7"), QColor("#0db9d7"), QColor("#c0caf5"),
        QColor("#c0caf5"), QColor("#1a1b26"),
    };
    return p;
}
QColor TerminalSession::paletteColor(int i) { return termColors().at(qBound(0, i, 15)); }
QColor TerminalSession::defaultForeground() const { return termColors().at(16); }
QColor TerminalSession::defaultBackground() const { return termColors().at(17); }
void TerminalSession::setColors(const QVector<QColor> &c) { if (c.size() == 18) termColors() = c; }

static VTermColor toVTerm(const QColor &c)
{
    VTermColor v;
    vterm_color_rgb(&v, uint8_t(c.red()), uint8_t(c.green()), uint8_t(c.blue()));
    return v;
}

TerminalSession::TerminalSession(QObject *parent) : QObject(parent)
{
    m_vt = vterm_new(m_rows, m_cols);
    vterm_set_utf8(m_vt, 1);
    vterm_output_set_callback(m_vt, cbOutput, this);
    applyColors();
    vterm_state_set_bold_highbright(vterm_obtain_state(m_vt), 1);
    m_screen = vterm_obtain_screen(m_vt);
    vterm_screen_set_callbacks(m_screen, &kCallbacks, this);
    vterm_screen_enable_altscreen(m_screen, 1);
    vterm_screen_set_damage_merge(m_screen, VTERM_DAMAGE_SCROLL);
    vterm_screen_reset(m_screen, 1);

    m_pty = new Pty(this);
    connect(m_pty, &Pty::dataReceived, this, &TerminalSession::onData);
    connect(m_pty, &Pty::finished, this, [this](int code) {
        m_running = false;
        m_exitCode = code;
        if (m_isTask) taskEnded();
        emit runningChanged();
        emit finished();
    });
}

void TerminalSession::applyColors()
{
    VTermState *state = vterm_obtain_state(m_vt);
    for (int i = 0; i < 16; ++i) {
        VTermColor c = toVTerm(paletteColor(i));
        vterm_state_set_palette_color(state, i, &c);
    }
    VTermColor fg = toVTerm(defaultForeground()), bg = toVTerm(defaultBackground());
    vterm_state_set_default_colors(state, &fg, &bg);
    emit updated();
}

TerminalSession::~TerminalSession()
{
    m_pty->disconnect(this);
    m_pty->kill();
    vterm_free(m_vt);
}

bool TerminalSession::start(const QString &program, const QStringList &args, const QString &cwd, const QMap<QString, QString> &extraEnv)
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("TERM"), QStringLiteral("xterm-256color"));
    env.insert(QStringLiteral("COLORTERM"), QStringLiteral("truecolor"));
    env.insert(QStringLiteral("TERM_PROGRAM"), QStringLiteral("Editori"));
    env.remove(QStringLiteral("COLUMNS"));
    env.remove(QStringLiteral("LINES"));
    for (auto it = extraEnv.begin(); it != extraEnv.end(); ++it) env.insert(it.key(), it.value());
    if (!m_pty->start(program, args, cwd, m_cols, m_rows, env.toStringList())) return false;
    m_running = true;
    emit runningChanged();
    return true;
}

bool TerminalSession::startShell(const QString &cwd, const QString &command)
{
    const QString dir = QFileInfo(cwd).isDir() ? cwd : QDir::homePath();
    QStringList custom = QProcess::splitCommand(command);
    if (!custom.isEmpty()) {
        const QString wanted = custom.takeFirst();
        QString exe = QStandardPaths::findExecutable(wanted);
        // "/usr/bin/fish" from another system's settings: it may be somewhere else here
        if (exe.isEmpty()) exe = QStandardPaths::findExecutable(QFileInfo(wanted).fileName());
        if (!exe.isEmpty()) {   // otherwise fall back to the login shell
            m_title = QFileInfo(exe).fileName();
            emit titleChanged();
            return start(exe, custom, dir);
        }
    }
    QString shell = qEnvironmentVariable("SHELL");
    if (shell.isEmpty() || !QFileInfo(shell).isExecutable()) shell = QStringLiteral("/bin/sh");
    m_title = QFileInfo(shell).fileName();
    emit titleChanged();
    return start(shell, {QStringLiteral("-l")}, dir);
}

// ---------- tasks ----------

bool TerminalSession::startTask(const Task &task)
{
    if (m_running) return false;
    m_task = task;
    m_isTask = true;
    m_stopping = m_again = false;
    if (m_title != task.title) { m_title = task.title; emit titleChanged(); }
    QString shell = qEnvironmentVariable("SHELL");
    // Commands are written for an sh-like shell; fish and others read quotes and variables their own way.
    static const QStringList known = {QStringLiteral("sh"), QStringLiteral("bash"), QStringLiteral("zsh"),
                                      QStringLiteral("dash"), QStringLiteral("ksh")};
    if (!known.contains(QFileInfo(shell).fileName()) || !QFileInfo(shell).isExecutable()) {
        shell = QStandardPaths::findExecutable(QStringLiteral("bash"));
        if (shell.isEmpty()) shell = QStringLiteral("/bin/sh");
    }
    onTaskMessage(QStringLiteral("> ") + (task.shown.isEmpty() ? task.command : task.shown), "34");
    if (!QFileInfo(task.cwd).isDir()) {   // never run it somewhere else instead
        onTaskMessage(QStringLiteral("The folder %1 doesn't exist.").arg(task.cwd), "31");
        m_exitCode = -1;
        emit runningChanged();
        return false;
    }
    return start(shell, {QStringLiteral("-l"), QStringLiteral("-c"), task.command}, task.cwd, task.env);
}

void TerminalSession::restartTask()
{
    if (!m_isTask) return;
    if (!m_running) { startTask(m_task); return; }
    stopTask();
    m_again = true;
}

void TerminalSession::stopTask()
{
    if (!m_isTask || !m_running) return;
    m_stopping = true;
    m_again = false;
    m_pty->stop();
}

QString TerminalSession::taskState() const
{
    if (!m_isTask) return {};
    if (m_running) return QStringLiteral("running");
    if (m_stopping) return QStringLiteral("stopped");
    return m_exitCode == 0 ? QStringLiteral("ok") : QStringLiteral("failed");
}

// Writes a line of our own, in a terminal the program may have left in any state.
void TerminalSession::onTaskMessage(const QString &text, const char *color)
{
    onData("\x18");      // ends an escape sequence that was cut short
    if (m_altScreen) onData("\x1b[?1049l");   // only then: it also puts the cursor back where it was saved
    // Plain letters, no insert mode, lines wrap, and the whole screen scrolls (which moves the cursor).
    QPoint at = m_cursor;
    for (int y = m_rows - 1; y > at.y(); --y)   // below what's there, wherever the cursor was left
        if (!lineText(y).isEmpty()) { at = QPoint(1, y); break; }
    onData("\x1b(B\x0f\x1b[4l\x1b[?7h\x1b[?6l\x1b[r\x1b[" + QByteArray::number(at.y() + 1) + ';' + QByteArray::number(at.x() + 1) + 'H');
    onData("\x1b[?1000l\x1b[?1002l\x1b[?1003l\x1b[?2004l\x1b[?1l\x1b[?25h\x1b[0m");
    QString shown = text;
    for (QChar &c : shown) if (c.unicode() < 0x20 || (c.unicode() >= 0x7f && c.unicode() < 0xa0)) c = QLatin1Char(' ');
    onData((m_cursor.x() > 0 ? QByteArray("\r\n") : QByteArray()) + "\x1b[" + color + "m" + shown.toUtf8() + "\x1b[0m\r\n");
}

void TerminalSession::taskEnded()
{
    if (m_again) {
        QMetaObject::invokeMethod(this, [this] { if (m_again) startTask(m_task); }, Qt::QueuedConnection);
        return;
    }
    if (m_stopping) onTaskMessage(QStringLiteral("Stopped. Press Enter to close."), "33");
    else if (m_exitCode == 0) onTaskMessage(QStringLiteral("Done. Press Enter to close."), "32");
    else onTaskMessage(QStringLiteral("Failed with exit code %1. Press Enter to close.").arg(m_exitCode), "31");
}

// ---------- files named in the output ----------

QStringList TerminalSession::workingDirs() const
{
    QStringList dirs = m_pty->workingDirs();
    if (m_isTask && !dirs.contains(m_task.cwd)) dirs << m_task.cwd;
    return dirs;
}

QString TerminalSession::resolveFile(const QString &path, bool precise) const
{
    if (path.isEmpty() || path.contains(QChar(0))) return {};
    const auto file = [](const QString &p) {
        const QFileInfo fi(p);
        return fi.isFile() ? QDir::cleanPath(fi.absoluteFilePath()) : QString();
    };
    if (path.startsWith(QLatin1Char('/'))) return file(path);
    if (path.startsWith(QLatin1String("~/"))) return file(QDir::homePath() + path.mid(1));
    // git's a/ and b/ in front of names
    const bool prefixed = path.startsWith(QLatin1String("a/")) || path.startsWith(QLatin1String("b/"));
    for (const QString &dir : workingDirs()) {
        QString hit = file(dir + QLatin1Char('/') + path);
        if (hit.isEmpty() && prefixed) hit = file(dir + path.mid(1));
        if (!hit.isEmpty()) return hit;
    }
    QString hit = m_resolver ? m_resolver(path, precise) : QString();
    if (hit.isEmpty() && prefixed && m_resolver) hit = m_resolver(path.mid(2), precise);
    return hit;
}

void TerminalSession::terminate() { m_pty->kill(); }
qint64 TerminalSession::pid() const { return m_pty->pid(); }

void TerminalSession::mouseMove(int row, int col, Qt::KeyboardModifiers mods)
{
    vterm_mouse_move(m_vt, row, col, toModsPublic(mods));
}

void TerminalSession::mouseButton(int button, bool pressed, Qt::KeyboardModifiers mods)
{
    vterm_mouse_button(m_vt, button, pressed, toModsPublic(mods));
}

void TerminalSession::resize(int cols, int rows)
{
    cols = qMax(2, cols);
    rows = qMax(1, rows);
    if (cols == m_cols && rows == m_rows) return;
    m_cols = cols;
    m_rows = rows;
    vterm_set_size(m_vt, rows, cols);
    vterm_screen_flush_damage(m_screen);
    m_pty->resize(cols, rows);
    emit sizeChanged();
    emit updated();
}

void TerminalSession::onData(const QByteArray &data)
{
    vterm_input_write(m_vt, data.constData(), size_t(data.size()));
    vterm_screen_flush_damage(m_screen);
    emit updated();
}

void TerminalSession::onOutput(const char *bytes, size_t len)
{
    if (m_batchOutput) { m_outBuf.append(bytes, qsizetype(len)); return; }
    m_pty->write(QByteArray(bytes, int(len)));
}

void TerminalSession::onDamage() {}

void TerminalSession::onCursorMoved(int row, int col, bool visible)
{
    m_cursor = QPoint(col, row);
    m_cursorVisible = visible;
}

void TerminalSession::onTitle(const QString &fragment, bool initial, bool final)
{
    if (initial) m_titleBuf.clear();
    m_titleBuf += fragment;
    if (final && !m_isTask && m_titleBuf != m_title) {   // a task keeps its own name
        m_title = m_titleBuf;
        emit titleChanged();
    }
}

TerminalSession::Cell TerminalSession::convert(const VTermScreenCell &c) const
{
    Cell out;
    if (c.chars[0] == uint32_t(-1)) {
        out.width = 0;
    } else {
        for (int i = 0; i < VTERM_MAX_CHARS_PER_CELL && c.chars[i]; ++i)
            out.text += QString::fromUcs4(reinterpret_cast<const char32_t *>(&c.chars[i]), 1);
        out.width = c.width;
    }
    VTermColor fg = c.fg, bg = c.bg;
    out.defaultBg = VTERM_COLOR_IS_DEFAULT_BG(&bg);
    if (VTERM_COLOR_IS_DEFAULT_FG(&fg)) out.fg = defaultForeground();
    else { vterm_screen_convert_color_to_rgb(m_screen, &fg); out.fg = QColor(fg.rgb.red, fg.rgb.green, fg.rgb.blue); }
    if (out.defaultBg) out.bg = defaultBackground();
    else { vterm_screen_convert_color_to_rgb(m_screen, &bg); out.bg = QColor(bg.rgb.red, bg.rgb.green, bg.rgb.blue); }
    out.bold = c.attrs.bold;
    out.italic = c.attrs.italic;
    out.underline = c.attrs.underline;
    out.reverse = c.attrs.reverse;
    return out;
}

TerminalSession::Cell TerminalSession::cell(int row, int col) const
{
    if (row < 0) {
        const int idx = int(m_scrollback.size()) + row;
        if (idx < 0) return Cell{QString(), defaultForeground(), defaultBackground()};
        const QVector<VTermScreenCell> &line = m_scrollback.at(size_t(idx));
        if (col < line.size()) return convert(line.at(col));
        return Cell{QString(), defaultForeground(), defaultBackground()};
    }
    VTermScreenCell c;
    if (row >= m_rows || col >= m_cols || !vterm_screen_get_cell(m_screen, VTermPos{row, col}, &c))
        return Cell{QString(), defaultForeground(), defaultBackground()};
    return convert(c);
}

bool TerminalSession::cutOff(int row) const
{
    const int i = int(m_scrollback.size()) + row;
    return row < 0 && i >= 0 && m_scrollback.at(size_t(i)).size() > m_cols;
}

QString TerminalSession::lineText(int row) const
{
    QString s;
    for (int c = 0; c < m_cols; ++c) {
        const Cell cl = cell(row, c);
        if (cl.width == 0) continue;
        s += cl.text.isEmpty() ? QStringLiteral(" ") : cl.text;
    }
    while (s.endsWith(QLatin1Char(' '))) s.chop(1);
    return s;
}

void TerminalSession::onPushLine(int cols, const VTermScreenCell *cells)
{
    // Keep raw cells (cheap); drop trailing blank, default-background cells.
    int n = cols;
    while (n > 0 && cells[n - 1].chars[0] == 0 && VTERM_COLOR_IS_DEFAULT_BG(&cells[n - 1].bg) && !cells[n - 1].attrs.reverse) --n;
    m_scrollback.emplace_back(cells, cells + n);
    if (int(m_scrollback.size()) > kScrollback) m_scrollback.pop_front();
    emit scrollbackPushed(1);
}

bool TerminalSession::onPopLine(int cols, VTermScreenCell *cells)
{
    if (m_scrollback.empty()) return false;
    const QVector<VTermScreenCell> line = m_scrollback.back();
    m_scrollback.pop_back();
    for (int i = 0; i < cols; ++i) {
        if (i < line.size()) { cells[i] = line.at(i); continue; }
        VTermScreenCell &c = cells[i];
        c = VTermScreenCell{};
        c.width = 1;
        c.fg = toVTerm(defaultForeground());
        vterm_color_rgb(&c.bg, 0, 0, 0);
        c.bg.type |= VTERM_COLOR_DEFAULT_BG;
        c.fg.type |= VTERM_COLOR_DEFAULT_FG;
    }
    return true;
}

// ---------- input ----------

VTermModifier toModsPublic(Qt::KeyboardModifiers m);
static VTermModifier toMods(Qt::KeyboardModifiers m) { return toModsPublic(m); }
VTermModifier toModsPublic(Qt::KeyboardModifiers m)
{
    int v = VTERM_MOD_NONE;
    if (m & Qt::ShiftModifier) v |= VTERM_MOD_SHIFT;
    if (m & Qt::AltModifier) v |= VTERM_MOD_ALT;
    if (m & Qt::ControlModifier) v |= VTERM_MOD_CTRL;
    return VTermModifier(v);
}

void TerminalSession::sendText(const QString &text)
{
    m_batchOutput = true;
    for (char32_t c : text.toUcs4()) vterm_keyboard_unichar(m_vt, c, VTERM_MOD_NONE);
    m_batchOutput = false;
    m_pty->write(m_outBuf);
    m_outBuf.clear();
}

void TerminalSession::paste(const QString &text)
{
    QString t = text;
    t.replace(QLatin1String("\r\n"), QLatin1String("\r"));
    t.replace(QLatin1Char('\n'), QLatin1Char('\r'));
    m_batchOutput = true;
    vterm_keyboard_start_paste(m_vt);
    for (char32_t c : t.toUcs4()) vterm_keyboard_unichar(m_vt, c, VTERM_MOD_NONE);
    vterm_keyboard_end_paste(m_vt);
    m_batchOutput = false;
    m_pty->write(m_outBuf);
    m_outBuf.clear();
}

void TerminalSession::sendKey(int key, Qt::KeyboardModifiers qmods, const QString &text)
{
    if (m_isTask && !m_running) {
        if (!m_again && (key == Qt::Key_Return || key == Qt::Key_Enter)) emit closeRequested();
        return;
    }
    const VTermModifier mods = toMods(qmods);
    VTermKey vk = VTERM_KEY_NONE;
    switch (key) {
    case Qt::Key_Return: case Qt::Key_Enter: vk = VTERM_KEY_ENTER; break;
    case Qt::Key_Tab: vk = VTERM_KEY_TAB; break;
    case Qt::Key_Backtab: vterm_keyboard_key(m_vt, VTERM_KEY_TAB, VTermModifier(mods | VTERM_MOD_SHIFT)); return;
    case Qt::Key_Backspace: vk = VTERM_KEY_BACKSPACE; break;
    case Qt::Key_Escape: vk = VTERM_KEY_ESCAPE; break;
    case Qt::Key_Up: vk = VTERM_KEY_UP; break;
    case Qt::Key_Down: vk = VTERM_KEY_DOWN; break;
    case Qt::Key_Left: vk = VTERM_KEY_LEFT; break;
    case Qt::Key_Right: vk = VTERM_KEY_RIGHT; break;
    case Qt::Key_Insert: vk = VTERM_KEY_INS; break;
    case Qt::Key_Delete: vk = VTERM_KEY_DEL; break;
    case Qt::Key_Home: vk = VTERM_KEY_HOME; break;
    case Qt::Key_End: vk = VTERM_KEY_END; break;
    case Qt::Key_PageUp: vk = VTERM_KEY_PAGEUP; break;
    case Qt::Key_PageDown: vk = VTERM_KEY_PAGEDOWN; break;
    default:
        if (key >= Qt::Key_F1 && key <= Qt::Key_F12) vk = VTermKey(VTERM_KEY_FUNCTION(key - Qt::Key_F1 + 1));
        break;
    }
    if (vk != VTERM_KEY_NONE) { vterm_keyboard_key(m_vt, vk, mods); return; }

    if (qmods & Qt::ControlModifier) {
        // Control characters, as xterm sends them (Alt adds an ESC prefix).
        int ctl = -1;
        if (key >= Qt::Key_A && key <= Qt::Key_Z) ctl = key - Qt::Key_A + 1;
        else switch (key) {
        case Qt::Key_BracketLeft: ctl = 0x1b; break;
        case Qt::Key_Backslash: ctl = 0x1c; break;
        case Qt::Key_BracketRight: ctl = 0x1d; break;
        case Qt::Key_AsciiCircum: case Qt::Key_6: ctl = 0x1e; break;
        case Qt::Key_Underscore: case Qt::Key_Minus: case Qt::Key_Slash: ctl = 0x1f; break;
        case Qt::Key_At: case Qt::Key_2: case Qt::Key_Space: ctl = 0x00; break;
        case Qt::Key_Question: ctl = 0x7f; break;
        default: break;
        }
        if (ctl >= 0) {
            QByteArray bytes;
            if (qmods & Qt::AltModifier) bytes.append('\x1b');
            bytes.append(char(ctl));
            m_pty->write(bytes);
            return;
        }
    }
    const VTermModifier textMods = VTermModifier(mods & ~VTERM_MOD_SHIFT & ~VTERM_MOD_CTRL);
    for (char32_t c : text.toUcs4())
        if (c >= 0x20 && c != 0x7f) vterm_keyboard_unichar(m_vt, c, textMods);
}

#include "moc_terminalsession.cpp"
