#include "colorliterals.h"
#include <QRegularExpression>
#include <QtMath>

namespace ColorLiterals {
namespace {
bool styles(const QString &l) { return l.contains(QLatin1String("CSS")) || l == QLatin1String("LESS") || l.startsWith(QLatin1String("Sass")) || l == QLatin1String("LessCSS"); }
bool qt(const QString &l) { return l == QLatin1String("QML") || l == QLatin1String("C++") || l == QLatin1String("ISO C++"); }

int channel(const QString &s)   // "26" or "10%"; not 0.5, which is some other kind of rgb()
{
    if (s.contains(QLatin1Char('.')) && !s.endsWith(QLatin1Char('%'))) return -1;
    bool ok = false;
    const double v = s.endsWith(QLatin1Char('%')) ? s.chopped(1).toDouble(&ok) * 2.55 : s.toDouble(&ok);
    return ok && v >= 0 && v <= 255.5 ? qMin(255, qRound(v)) : -1;
}
double fraction(const QString &s)   // "0.5" or "50%"; empty: 1
{
    if (s.isEmpty()) return 1;
    bool ok = false;
    const double v = s.endsWith(QLatin1Char('%')) ? s.chopped(1).toDouble(&ok) / 100 : s.toDouble(&ok);
    return ok && v >= 0 && v <= 1 ? v : -1;
}

// 3, 4, 6 or 8 digits
QColor fromHex(const QString &h, bool alphaFirst)
{
    QString s = h;
    if (s.size() <= 4) { s.clear(); for (const QChar c : h) s += QString(2, c); }
    const uint v = s.toUInt(nullptr, 16);
    if (s.size() == 6) return QColor::fromRgb(v);
    return alphaFirst ? QColor::fromRgba(v) : QColor(int(v >> 24), int(v >> 16 & 255), int(v >> 8 & 255), int(v & 255));
}

QString number(double v)   // no more digits than needed
{
    QString s = QString::number(v, 'f', 3);
    while (s.endsWith(QLatin1Char('0'))) s.chop(1);
    if (s.endsWith(QLatin1Char('.'))) s.chop(1);
    return s;
}
}

QVector<ColorLiteral> find(const QString &line, const QString &language)
{
    QVector<ColorLiteral> out;
    if (line.size() > 4000) return out;   // minified
    const bool css = styles(language), isQt = qt(language);
    const auto add = [&](const QRegularExpressionMatch &m, int group, ColorLiteral::Form form, const QColor &c, bool alphaFirst = false) {
        if (c.isValid()) out.append({int(m.capturedStart(group)), int(m.capturedLength(group)), c, form, alphaFirst});
    };

    if (line.contains(QLatin1Char('#'))) {
        static const QRegularExpression hex(QStringLiteral("(?<![\\w&#/])#([0-9A-Fa-f]{8}|[0-9A-Fa-f]{6}|[0-9A-Fa-f]{3,4})(?![\\w-])"));
        for (auto it = hex.globalMatch(line); it.hasNext();) {
            const auto m = it.next();
            const QString h = m.captured(1);
            const QChar before = m.capturedStart() > 0 ? line.at(m.capturedStart() - 1) : QChar();
            const bool quoted = before == QLatin1Char('"') || before == QLatin1Char('\'') || before == QLatin1Char('`');
            // The name of an element or a place on a page, not a colour.
            static const QRegularExpression place(QStringLiteral("(?:\\$\\(|querySelector(?:All)?\\(|closest\\(|matches\\(|href\\s*=|(?:to|src|target)\\s*=|url\\()\\s*[\"'`]?$"));
            if (h.size() < 8 && line.left(m.capturedStart()).contains(place)) continue;
            if (css) {
                // "#fade {" and "#add," choose elements; colours come in values.
                const QString rest = line.mid(m.capturedEnd()).trimmed();
                static const QRegularExpression starts(QStringLiteral("(?::\\s|[a-z-]:\\S|[(@$]|^\\s*$|\\d%?\\s*,)")), pseudo(QStringLiteral(":(?:hover|focus|active|not|is|where|first|last|nth|root|before|after)[^;{]*$"));
                const QString left = line.left(m.capturedStart());
                const bool value = left.contains(starts) && !left.contains(pseudo);
                if (!value && !left.trimmed().isEmpty() && !left.contains(QLatin1Char(':'))) continue;
                if (left.contains(pseudo) && !left.contains(QLatin1Char('{'))) continue;
                if (rest.startsWith(QLatin1Char('{')) || (!value && !rest.isEmpty() && QStringLiteral(".:>+~[#").contains(rest.at(0)))) continue;
                if (rest.contains(QLatin1Char('{')) && !rest.contains(QLatin1Char(';'))) continue;
            } else if (!quoted) {
                // Outside quotes, #123 is an issue and #123456 may be one too.
                static const QRegularExpression letter(QStringLiteral("[A-Fa-f]")), digit(QStringLiteral("\\d"));
                const bool assigned = line.left(m.capturedStart()).trimmed().endsWith(QLatin1Char('=')) || line.left(m.capturedStart()).trimmed().endsWith(QLatin1Char(':'));
                if (h.size() < 6 || (!assigned && !(h.contains(letter) && h.contains(digit)))) continue;
            }
            add(m, 0, ColorLiteral::Hex, fromHex(h, isQt), isQt);
        }
    }
    if (line.contains(QLatin1Char('('))) {
        static const QString num = QStringLiteral("([\\d.]+%?)"), sep = QStringLiteral("(?:\\s*,\\s*|\\s+)"), last = QStringLiteral("(?:\\s*[,/]\\s*([\\d.]+%?))?\\s*\\)");
        static const QRegularExpression rgb(QStringLiteral("(?<![\\w.])rgba?\\(\\s*") + num + sep + num + sep + num + last);
        static const QRegularExpression hsl(QStringLiteral("(?<![\\w.])hsla?\\(\\s*([\\d.]+)(?:deg)?") + sep + QStringLiteral("([\\d.]+)%") + sep + QStringLiteral("([\\d.]+)%") + last);
        static const QRegularExpression call(QStringLiteral("(?<![\\w.])(rgba|rgb)\\(\\s*([0-9A-Fa-f]{8}|[0-9A-Fa-f]{6})\\s*\\)"));
        static const QRegularExpression qtc(QStringLiteral("\\bQt\\.(rgba|hsla)\\(\\s*") + num + QStringLiteral("\\s*,\\s*") + num + QStringLiteral("\\s*,\\s*") + num + QStringLiteral("\\s*(?:,\\s*") + num + QStringLiteral(")?\\s*\\)"));
        static const QRegularExpression ints(QStringLiteral("\\b(?:QColor|qRgb|qRgba)\\(\\s*(\\d{1,3})\\s*,\\s*(\\d{1,3})\\s*,\\s*(\\d{1,3})\\s*(?:,\\s*(\\d{1,3})\\s*)?\\)"));
        for (auto it = rgb.globalMatch(line); it.hasNext();) {
            const auto m = it.next();
            const int r = channel(m.captured(1)), g = channel(m.captured(2)), b = channel(m.captured(3));
            const double a = fraction(m.captured(4));
            if (r >= 0 && g >= 0 && b >= 0 && a >= 0) add(m, 0, ColorLiteral::Rgb, QColor(r, g, b, qRound(a * 255)));
        }
        for (auto it = hsl.globalMatch(line); it.hasNext();) {
            const auto m = it.next();
            const double s = m.captured(2).toDouble() / 100, l = m.captured(3).toDouble() / 100, a = fraction(m.captured(4));
            if (s <= 1 && l <= 1 && a >= 0) add(m, 0, ColorLiteral::Hsl, QColor::fromHslF(float(std::fmod(m.captured(1).toDouble(), 360) / 360), float(s), float(l), float(a)));
        }
        if (!css) for (auto it = call.globalMatch(line); it.hasNext();) {   // Hyprland
            const auto m = it.next();
            if (m.capturedLength(2) == (m.captured(1) == QLatin1String("rgba") ? 8 : 6)) add(m, 0, ColorLiteral::HexCall, fromHex(m.captured(2), false));
        }
        if (isQt || language == QLatin1String("JavaScript")) {
            for (auto it = qtc.globalMatch(line); it.hasNext();) {
                const auto m = it.next();
                double v[4];
                bool ok = true;
                for (int i = 0; i < 4; ++i) { v[i] = m.captured(i + 2).isEmpty() ? 1 : m.captured(i + 2).toDouble(); ok = ok && v[i] >= 0 && v[i] <= 1; }
                if (!ok) continue;
                const bool rgba = m.captured(1) == QLatin1String("rgba");
                add(m, 0, rgba ? ColorLiteral::QtRgba : ColorLiteral::QtHsla,
                    rgba ? QColor::fromRgbF(float(v[0]), float(v[1]), float(v[2]), float(v[3])) : QColor::fromHslF(float(v[0]), float(v[1]), float(v[2]), float(v[3])));
            }
            for (auto it = ints.globalMatch(line); it.hasNext();) {
                const auto m = it.next();
                const int a = m.captured(4).isEmpty() ? 255 : m.captured(4).toInt();
                if (m.captured(1).toInt() < 256 && m.captured(2).toInt() < 256 && m.captured(3).toInt() < 256 && a < 256)
                    add(m, 0, ColorLiteral::QColorInts, QColor(m.captured(1).toInt(), m.captured(2).toInt(), m.captured(3).toInt(), a));
            }
        }
    }
    if (css && line.contains(QLatin1Char(':'))) {
        static const QRegularExpression value(QStringLiteral("(?:color|background|border[a-z-]*|outline|shadow|fill|stroke|--[\\w-]+)\\s*:([^;{}]*)"));
        static const QRegularExpression word(QStringLiteral("(?<![\\w#.$@-])([a-z]{3,20})(?![\\w(-])"));
        for (auto it = value.globalMatch(line); it.hasNext();) {
            const auto v = it.next();
            for (auto w = word.globalMatch(line, v.capturedStart(1)); w.hasNext();) {
                const auto m = w.next();
                if (m.capturedEnd() > v.capturedEnd(1)) break;
                // Not in url(images/gold.png) or "tan.png"
                const QString before = line.mid(v.capturedStart(1), m.capturedStart() - v.capturedStart(1));
                if (before.lastIndexOf(QLatin1String("url(")) > before.lastIndexOf(QLatin1Char(')')) || before.count(QLatin1Char('"')) % 2 || before.count(QLatin1Char('\'')) % 2) continue;
                if (m.captured(1) != QLatin1String("transparent") && QColor::isValidColorName(m.captured(1))) add(m, 1, ColorLiteral::Name, QColor(m.captured(1)));
            }
        }
    } else if (language == QLatin1String("QML") && line.contains(QLatin1String("olor"))) {
        static const QRegularExpression name(QStringLiteral("[cC]olor\\w*\\s*:.*?\"([a-z]{3,20})\""));
        const auto m = name.match(line);
        if (m.hasMatch() && m.captured(1) != QLatin1String("transparent") && QColor::isValidColorName(m.captured(1))) add(m, 1, ColorLiteral::Name, QColor(m.captured(1)));
    }
    std::sort(out.begin(), out.end(), [](const ColorLiteral &a, const ColorLiteral &b) { return a.start < b.start; });
    // One inside another ("rgb(#…)") counts once.
    for (int i = 1; i < out.size();) if (out.at(i).start < out.at(i - 1).start + out.at(i - 1).length) out.removeAt(i); else ++i;
    return out;
}

QString write(const QString &line, const ColorLiteral &was, const QColor &c)
{
    const QString old = line.mid(was.start, was.length);
    const bool alpha = c.alpha() < 255;
    const auto pair = [](int v) { return QStringLiteral("%1").arg(v, 2, 16, QLatin1Char('0')); };
    static const QRegularExpression upperCase(QStringLiteral("[A-F]"));
    const auto cased = [&](const QString &hex) { return old.contains(upperCase) ? hex.toUpper() : hex; };
    const QString rgb = pair(c.red()) + pair(c.green()) + pair(c.blue());
    // A colour that had its alpha written keeps it, even when it's solid.
    const auto hex = [&](bool withAlpha) {
        return QStringLiteral("#") + cased(!withAlpha ? rgb : was.alphaFirst ? pair(c.alpha()) + rgb : rgb + pair(c.alpha()));
    };
    const QString a = number(qRound(c.alphaF() * 100) / 100.0);
    const QString name = old.section(QLatin1Char('('), 0, 0);
    const bool commas = old.contains(QLatin1Char(','));
    switch (was.form) {
    case ColorLiteral::Hex: return hex(alpha || old.size() == 9 || old.size() == 5);
    case ColorLiteral::Name: return hex(alpha);
    case ColorLiteral::HexCall:
        return alpha || name == QLatin1String("rgba") ? QStringLiteral("rgba(") + cased(rgb + pair(c.alpha())) + QLatin1Char(')') : QStringLiteral("rgb(") + cased(rgb) + QLatin1Char(')');
    case ColorLiteral::Rgb: case ColorLiteral::Hsl: {
        const bool had = old.contains(QLatin1Char('/')) || old.count(QLatin1Char(',')) == 3;
        QStringList v;
        if (was.form == ColorLiteral::Rgb) v = {QString::number(c.red()), QString::number(c.green()), QString::number(c.blue())};
        else v = {QString::number(qMax(0, qRound(c.hslHueF() * 360))), QString::number(qRound(c.hslSaturationF() * 100)) + QLatin1Char('%'), QString::number(qRound(c.lightnessF() * 100)) + QLatin1Char('%')};
        QString f = name;
        if (commas && (alpha || had) && !f.endsWith(QLatin1Char('a'))) f += QLatin1Char('a');
        return f + QLatin1Char('(') + v.join(commas ? QStringLiteral(", ") : QStringLiteral(" "))
            + (alpha || had ? (commas ? QStringLiteral(", ") : QStringLiteral(" / ")) + a : QString()) + QLatin1Char(')');
    }
    case ColorLiteral::QtRgba:
        return QStringLiteral("Qt.rgba(%1, %2, %3, %4)").arg(number(c.redF()), number(c.greenF()), number(c.blueF()), a);
    case ColorLiteral::QtHsla:
        return QStringLiteral("Qt.hsla(%1, %2, %3, %4)").arg(number(qMax(0.f, c.hslHueF())), number(c.hslSaturationF()), number(c.lightnessF()), a);
    case ColorLiteral::QColorInts:
        if (name == QLatin1String("qRgb") && !alpha) return QStringLiteral("qRgb(%1, %2, %3)").arg(c.red()).arg(c.green()).arg(c.blue());
        if (name == QLatin1String("QColor") && !alpha && old.count(QLatin1Char(',')) < 3) return QStringLiteral("QColor(%1, %2, %3)").arg(c.red()).arg(c.green()).arg(c.blue());
        return QStringLiteral("%1(%2, %3, %4, %5)").arg(name == QLatin1String("QColor") ? name : QStringLiteral("qRgba")).arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
    }
    return old;
}
}
