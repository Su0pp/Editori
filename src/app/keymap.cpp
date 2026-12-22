#include "keymap.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QSaveFile>
#include <QStandardPaths>

KeyMap::KeyMap(QObject *parent) : QObject(parent) { load(); }

QString KeyMap::filePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/Editori/shortcuts.json");
}

static QString normal(const QString &keys) { return QKeySequence(keys, QKeySequence::PortableText).toString(QKeySequence::PortableText); }

void KeyMap::load()
{
    QFile f(filePath());
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = o.begin(); it != o.end(); ++it) {
        if (!it.value().isArray()) continue;
        QStringList keys;
        for (const QJsonValue v : it.value().toArray()) {
            const QString k = normal(v.toString());
            if (!k.isEmpty() && objection(k).isEmpty()) keys << k;
        }
        m_mine.insert(it.key(), keys);
    }
}

void KeyMap::save()
{
    const QString path = filePath();
    // A file that couldn't be read isn't thrown away.
    QFile old(path);
    if (old.open(QIODevice::ReadOnly) && old.size() > 0 && !QJsonDocument::fromJson(old.readAll()).isObject()) {
        QFile::remove(path + QStringLiteral(".broken"));
        QFile::rename(path, path + QStringLiteral(".broken"));
    }
    QJsonObject o;
    for (auto it = m_mine.cbegin(); it != m_mine.cend(); ++it) o.insert(it.key(), QJsonArray::fromStringList(it.value()));
    const QByteArray data = QJsonDocument(o).toJson();
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit())
        emit failed(tr("Couldn't save your shortcuts, so they last only until you close Editori: %1").arg(f.errorString()));
}

void KeyMap::setCommands(const QVariantList &commands)
{
    m_commands.clear();
    for (const QVariant &v : commands) {
        const QVariantMap m = v.toMap();
        Command c{m.value(QStringLiteral("id")).toString(), m.value(QStringLiteral("title")).toString(), m.value(QStringLiteral("where")).toString(), {}};
        for (const QString &k : m.value(QStringLiteral("keys")).toStringList()) c.usual << normal(k);
        m_commands << c;
    }
    rebuild();
}

QStringList KeyMap::altered() const
{
    QStringList l;
    for (const Command &c : m_commands) if (keysOf(c) != c.usual) l << c.id;
    return l;
}

QString KeyMap::label(const QString &keys)
{
    QString s = keys;
    static const QPair<const char *, const char *> names[] = {{"Left", "←"}, {"Right", "→"}, {"Up", "↑"}, {"Down", "↓"}};
    QStringList parts = s.split(QLatin1Char('+'));
    for (QString &p : parts)
        for (const auto &n : names) if (p == QLatin1String(n.first)) p = QString::fromUtf8(n.second);
    return parts.join(QLatin1Char('+'));
}

void KeyMap::rebuild()
{
    m_keys.clear();
    m_labels.clear();
    m_hints.clear();
    for (const Command &c : std::as_const(m_commands)) {
        const QStringList keys = keysOf(c);
        QStringList shown;
        for (const QString &k : keys) shown << label(k);
        m_keys.insert(c.id, keys);
        m_labels.insert(c.id, shown.join(QStringLiteral(" / ")));
        m_hints.insert(c.id, shown.isEmpty() ? QString() : QStringLiteral(" (") + shown.first() + QLatin1Char(')'));
    }
    emit changed();
}

static bool isSymbol(int key) { return key > Qt::Key_Space && key < 0x01000000 && !QChar::isLetter(char32_t(key)); }

QString KeyMap::describe(int key, int modifiers)
{
    switch (key) {
    case 0: case Qt::Key_unknown: case Qt::Key_Control: case Qt::Key_Shift: case Qt::Key_Alt: case Qt::Key_Meta: case Qt::Key_AltGr:
    case Qt::Key_Super_L: case Qt::Key_Super_R: case Qt::Key_CapsLock: case Qt::Key_NumLock: case Qt::Key_Mode_switch: case Qt::Key_Multi_key:
        return {};
    case Qt::Key_Backtab: key = Qt::Key_Tab; break;
    default: break;
    }
    auto mods = Qt::KeyboardModifiers(modifiers) & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier);
    // Shift has gone into making the symbol ("%", not "5"), and that's how Qt looks for it.
    if (isSymbol(key)) mods &= ~Qt::ShiftModifier;
    return QKeySequence(int(mods) | key).toString(QKeySequence::PortableText);
}

QString KeyMap::objection(const QString &keys)
{
    const QKeySequence seq(keys, QKeySequence::PortableText);
    if (seq.count() != 1) return tr("Only one key press can be used, together with Ctrl, Alt, Shift or Super.");
    const int all = seq[0].toCombined();
    const int key = all & ~int(Qt::KeyboardModifierMask);
    const auto mods = Qt::KeyboardModifiers(all & int(Qt::KeyboardModifierMask));
    const bool function = key >= Qt::Key_F1 && key <= Qt::Key_F35;
    if (!function && !(mods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
        return tr("%1 is needed for writing. Use it with Ctrl, Alt or Super, or pick a function key.").arg(label(keys));
    // Handled where the text is, in every field and in the terminal
    const bool ctrl = mods == Qt::ControlModifier, ctrlShift = mods == (Qt::ControlModifier | Qt::ShiftModifier);
    if ((ctrl || ctrlShift) && (key == Qt::Key_C || key == Qt::Key_V)) return tr("%1 is for copying and pasting.").arg(keys);
    if (ctrl && key == Qt::Key_X) return tr("%1 is for cutting.").arg(keys);
    return {};
}

bool KeyMap::overlap(const QString &a, const QString &b)
{
    if (a == b) return true;
    const QString t = QStringLiteral("terminal");
    const auto elsewhere = [](const QString &w) { return w == QLatin1String("app") || w == QLatin1String("editor"); };
    return !((a == t && elsewhere(b)) || (b == t && elsewhere(a)));   // these are never both in reach
}

QStringList KeyMap::assign(const QString &id, const QStringList &wanted)
{
    const Command *me = nullptr;
    for (const Command &c : std::as_const(m_commands)) if (c.id == id) me = &c;
    if (!me) return {};
    QStringList keys;
    for (const QString &k : wanted) {
        const QString n = normal(k);
        if (!n.isEmpty() && objection(n).isEmpty() && !keys.contains(n)) keys << n;
    }
    QStringList from;
    const auto set = [this](const Command &c, const QStringList &k) {
        if (k == c.usual) m_mine.remove(c.id);
        else m_mine.insert(c.id, k);
    };
    for (const Command &c : std::as_const(m_commands)) {
        if (c.id == id || !overlap(c.where, me->where)) continue;
        QStringList theirs = keysOf(c);
        const int before = theirs.size();
        for (const QString &k : std::as_const(keys)) {
            if (!theirs.removeAll(k)) continue;
            // "Ctrl+Shift+5" is listed along with "Ctrl+%" because it's the same key press on many keyboards.
            const int all = QKeySequence(k, QKeySequence::PortableText)[0].toCombined(), mask = int(Qt::KeyboardModifierMask);
            if (isSymbol(all & ~mask)) theirs.removeIf([&](const QString &t) {
                const int other = QKeySequence(t, QKeySequence::PortableText)[0].toCombined();
                return isSymbol(other & ~mask) && (other & mask) == ((all & mask) | int(Qt::ShiftModifier));
            });
        }
        if (theirs.size() == before) continue;
        set(c, theirs);
        from << c.title;
    }
    set(*me, keys);
    rebuild();
    save();
    return from;
}

void KeyMap::reset(const QString &id)
{
    for (const Command &c : std::as_const(m_commands)) if (c.id == id) { assign(id, c.usual); return; }
}

void KeyMap::resetAll()
{
    m_mine.clear();
    rebuild();
    save();
}

#include "moc_keymap.cpp"
