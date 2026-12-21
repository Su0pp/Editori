#pragma once
#include "textbuffer.h"

class Document;
class Highlighter;

struct BracketPair {
    TextPos open, close;
    bool ok = false;
    int waitingFor = -1;   // the search needs this line highlighted first: ask again then
};

// The pair whose bracket touches the caret (the one after it wins, then the one before).
// Brackets in strings and comments only pair with others in the same line's string or comment.
// Gives up after kMaxBracketLines or kMaxBracketChars, so it stays instant in huge files.
BracketPair findBrackets(Document *doc, Highlighter *hl, TextPos caret);
constexpr int kMaxBracketLines = 3000;
constexpr int kMaxBracketChars = 600000;
