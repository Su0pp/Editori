#pragma once
#include <QStringList>

struct IndentStyle {
    bool spaces = true;
    int width = 4;
    bool found = false;   // false: the text has no indentation to go by
};
// Guesses a file's indentation from its text.
IndentStyle detectIndent(const QStringList &lines);
