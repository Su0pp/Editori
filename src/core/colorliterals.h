#pragma once
#include <QColor>
#include <QString>
#include <QVector>

// Colours written in code: "#7aa2f7", rgb(…), hsl(…), Qt.rgba(…), QColor(…), Hyprland's rgba(7aa2f7ee) and,
// where they mean a colour, names.
struct ColorLiteral {
    enum Form { Hex, HexCall, Rgb, Hsl, QtRgba, QtHsla, QColorInts, Name };
    int start = 0, length = 0;
    QColor color;
    Form form = Hex;
    bool alphaFirst = false;   // Qt's #aarrggbb
    bool squareAfter = false;  // for whoever draws it: there's no room before
};
namespace ColorLiterals {
// `language`: the highlighter's name for it ("CSS", "QML", …).
QVector<ColorLiteral> find(const QString &line, const QString &language);
// Another colour, written the way this one was.
QString write(const QString &line, const ColorLiteral &was, const QColor &color);
}
