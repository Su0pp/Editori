#pragma once
#include <QColor>
#include <QObject>
#include <QTextCharFormat>
#include <QVariantMap>
#include <KSyntaxHighlighting/Theme>

// Tokyo Night syntax colours, keyed by our own token roles, plus the few interface colours
// that are painted from C++. setColors() turns them towards the wallpaper.
namespace TokyoTheme {
enum Role { Normal, Keyword, ControlFlow, Function, Variable, Operator, BuiltIn, Extension,
            Preprocessor, Attribute, String, SpecialString, Char, SpecialChar, Import,
            DataType, Number, Constant, Comment, Documentation, CommentVar, Annotation,
            Information, Warning, Alert, Error, Others, RoleCount };
QColor color(Role r);
Role roleFor(KSyntaxHighlighting::Theme::TextStyle style);
// The role is kept in the format too, so a cached format can be recoloured.
QTextCharFormat format(Role r);
constexpr int RoleProperty = QTextFormat::UserProperty + 1;

enum Ui { Blue, Green, Red, Yellow, Orange, Muted, Faint, Outline, SurfaceHigh, Fg, UiCount };
QColor ui(Ui c);
inline QString accentTag() { return QStringLiteral("<font color=\"%1\"><b>").arg(ui(Blue).name()); }

// Colours by the names ColorScheme uses; missing ones keep Tokyo Night's value.
void setColors(const QVariantMap &colors);

class Notifier : public QObject {
    Q_OBJECT
signals:
    void changed();
};
Notifier *notifier();
}
