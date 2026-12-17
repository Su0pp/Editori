#pragma once
#include <QColor>
#include <QTextCharFormat>
#include <KSyntaxHighlighting/Theme>

// Tokyo Night syntax colours, keyed by our own token roles.
namespace TokyoTheme {
enum Role { Normal, Keyword, ControlFlow, Function, Variable, Operator, BuiltIn, Extension,
            Preprocessor, Attribute, String, SpecialString, Char, SpecialChar, Import,
            DataType, Number, Constant, Comment, Documentation, CommentVar, Annotation,
            Information, Warning, Alert, Error, Others, RoleCount };
QColor color(Role r);
Role roleFor(KSyntaxHighlighting::Theme::TextStyle style);
QTextCharFormat format(Role r);
}
