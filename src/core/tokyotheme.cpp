#include "tokyotheme.h"

using TS = KSyntaxHighlighting::Theme::TextStyle;

namespace TokyoTheme {

struct Named { const char *name; const char *hex; };

static const Named kRoles[RoleCount] = {
    {"text", "#c0caf5"},             // Normal
    {"synKeyword", "#9d7cd8"},
    {"synControlFlow", "#bb9af7"},
    {"synFunction", "#7aa2f7"},
    {"text", "#c0caf5"},             // Variable
    {"synOperator", "#89ddff"},
    {"synBuiltIn", "#2ac3de"},
    {"synExtension", "#7dcfff"},
    {"synPreprocessor", "#7dcfff"},
    {"synAttribute", "#9d7cd8"},     // type modifiers like const/static
    {"synString", "#9ece6a"},
    {"synSpecialString", "#b4f9f8"},
    {"synChar", "#9ece6a"},
    {"synSpecialChar", "#89ddff"},
    {"synImport", "#7dcfff"},
    {"synDataType", "#2ac3de"},
    {"synNumber", "#ff9e64"},
    {"synConstant", "#ff9e64"},
    {"textFaint", "#565f89"},        // Comment
    {"docComment", "#5a638c"},       // Documentation
    {"synCommentVar", "#7aa2f7"},
    {"synAnnotation", "#e0af68"},
    {"synInformation", "#0db9d7"},
    {"yellow", "#e0af68"},           // Warning
    {"red", "#f7768e"},              // Alert
    {"red", "#f7768e"},              // Error
    {"synOthers", "#73daca"},
};
static const Named kUi[UiCount] = {
    {"blue", "#7aa2f7"}, {"green", "#9ece6a"}, {"red", "#f7768e"}, {"yellow", "#e0af68"}, {"orange", "#ff9e64"},
    {"textMuted", "#737aa2"}, {"textFaint", "#565f89"}, {"outline", "#3b4261"}, {"surfaceHighest", "#292e42"}, {"text", "#c0caf5"},
};

static QVector<QColor> &table()
{
    static QVector<QColor> t = [] {
        QVector<QColor> v;
        for (const Named &n : kRoles) v << QColor(QLatin1String(n.hex));
        for (const Named &n : kUi) v << QColor(QLatin1String(n.hex));
        return v;
    }();
    return t;
}

QColor color(Role r) { return table().at(qBound(0, int(r), RoleCount - 1)); }
QColor ui(Ui c) { return table().at(RoleCount + qBound(0, int(c), UiCount - 1)); }

void setColors(const QVariantMap &colors)
{
    auto pick = [&colors](const Named &n) {
        const QColor c = colors.value(QLatin1String(n.name)).value<QColor>();
        return c.isValid() ? c : QColor(QLatin1String(n.hex));
    };
    QVector<QColor> next;
    for (const Named &n : kRoles) next << pick(n);
    for (const Named &n : kUi) next << pick(n);
    if (next == table()) return;
    table() = next;
    emit notifier()->changed();
}

Notifier *notifier()
{
    static Notifier n;
    return &n;
}

Role roleFor(TS s)
{
    switch (s) {
    case TS::Keyword: return Keyword;
    case TS::ControlFlow: return ControlFlow;
    case TS::Function: return Function;
    case TS::Variable: return Variable;
    case TS::Operator: return Operator;
    case TS::BuiltIn: return BuiltIn;
    case TS::Extension: return Extension;
    case TS::Preprocessor: return Preprocessor;
    case TS::Attribute: return Attribute;
    case TS::String: case TS::VerbatimString: return String;
    case TS::SpecialString: return SpecialString;
    case TS::Char: return Char;
    case TS::SpecialChar: return SpecialChar;
    case TS::Import: return Import;
    case TS::DataType: return DataType;
    case TS::DecVal: case TS::BaseN: case TS::Float: return Number;
    case TS::Constant: return Constant;
    case TS::Comment: case TS::RegionMarker: return Comment;
    case TS::Documentation: return Documentation;
    case TS::CommentVar: return CommentVar;
    case TS::Annotation: return Annotation;
    case TS::Information: return Information;
    case TS::Warning: return Warning;
    case TS::Alert: return Alert;
    case TS::Error: return Error;
    case TS::Others: return Others;
    default: return Normal;
    }
}

QTextCharFormat format(Role r)
{
    QTextCharFormat f;
    f.setForeground(color(r));
    f.setProperty(RoleProperty, int(r));
    if (r == Comment || r == Documentation) f.setFontItalic(true);
    if (r == ControlFlow) f.setFontItalic(true);
    return f;
}

}

#include "moc_tokyotheme.cpp"
