#include "tokyotheme.h"

using TS = KSyntaxHighlighting::Theme::TextStyle;

namespace TokyoTheme {

QColor color(Role r)
{
    static const QColor table[RoleCount] = {
        QColor("#c0caf5"), // Normal
        QColor("#9d7cd8"), // Keyword
        QColor("#bb9af7"), // ControlFlow
        QColor("#7aa2f7"), // Function
        QColor("#c0caf5"), // Variable
        QColor("#89ddff"), // Operator
        QColor("#2ac3de"), // BuiltIn
        QColor("#7dcfff"), // Extension
        QColor("#7dcfff"), // Preprocessor
        QColor("#9d7cd8"), // Attribute (type modifiers like const/static)
        QColor("#9ece6a"), // String
        QColor("#b4f9f8"), // SpecialString
        QColor("#9ece6a"), // Char
        QColor("#89ddff"), // SpecialChar
        QColor("#7dcfff"), // Import
        QColor("#2ac3de"), // DataType
        QColor("#ff9e64"), // Number
        QColor("#ff9e64"), // Constant
        QColor("#565f89"), // Comment
        QColor("#5a638c"), // Documentation
        QColor("#7aa2f7"), // CommentVar
        QColor("#e0af68"), // Annotation
        QColor("#0db9d7"), // Information
        QColor("#e0af68"), // Warning
        QColor("#f7768e"), // Alert
        QColor("#f7768e"), // Error
        QColor("#73daca"), // Others
    };
    return table[qBound(0, int(r), RoleCount - 1)];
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
    if (r == Comment || r == Documentation) f.setFontItalic(true);
    if (r == ControlFlow) f.setFontItalic(true);
    return f;
}

}
