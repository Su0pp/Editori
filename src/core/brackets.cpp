#include "brackets.h"
#include "document.h"
#include "highlighter.h"
#include "tokyotheme.h"

// For each character of a line: is it inside a string, character literal or comment?
static QVector<bool> quotedChars(const QVector<QTextLayout::FormatRange> &ranges, int length)
{
    using namespace TokyoTheme;
    QVector<bool> out(length, false);
    for (const auto &r : ranges) {
        switch (Role(r.format.intProperty(RoleProperty))) {
        case String: case SpecialString: case Char: case SpecialChar: case Comment: case Documentation: case CommentVar:
            for (int i = r.start; i < qMin(length, r.start + r.length); ++i) out[i] = true;
            break;
        default: break;
        }
    }
    return out;
}

static BracketPair from(Document *doc, Highlighter *hl, TextPos at)
{
    static const QString opens = QStringLiteral("([{"), closes = QStringLiteral(")]}");
    const QString &line = doc->line(at.line);
    if (at.col < 0 || at.col >= line.size() || at.col >= Highlighter::kMaxHighlightChars) return {};
    const QChar c = line.at(at.col);
    const int oi = opens.indexOf(c), ci = closes.indexOf(c);
    if (oi < 0 && ci < 0) return {};
    const bool forward = oi >= 0;
    const QChar partner = forward ? closes.at(oi) : opens.at(ci);
    auto formats = [hl](int l) { return hl ? hl->formats(l) : QVector<QTextLayout::FormatRange>(); };
    if (hl && !hl->ready(at.line)) { BracketPair w; w.waitingFor = at.line; return w; }
    const bool inQuote = quotedChars(formats(at.line), int(line.size())).value(at.col);
    int depth = 0, budget = kMaxBracketChars;
    for (int n = 0, l = at.line; l >= 0 && l < doc->lineCount() && n < kMaxBracketLines; ++n, l += forward ? 1 : -1) {
        if (inQuote && l != at.line) break;
        const QString &t = doc->line(l);
        if ((budget -= qMin(int(t.size()), Highlighter::kMaxHighlightChars)) < 0) break;
        if (t.indexOf(c) < 0 && t.indexOf(partner) < 0) continue;   // most lines: no need to look at their colours
        if (hl && !hl->ready(l)) { BracketPair w; w.waitingFor = l; return w; }
        const int len = qMin(int(t.size()), Highlighter::kMaxHighlightChars);
        const QVector<bool> quoted = quotedChars(formats(l), len);
        for (int i = l == at.line ? at.col : forward ? 0 : len - 1; i >= 0 && i < len; i += forward ? 1 : -1) {
            const QChar x = t.at(i);
            if ((x != c && x != partner) || quoted.at(i) != inQuote) continue;
            depth += x == c ? 1 : -1;
            if (depth == 0) return forward ? BracketPair{at, {l, i}, true} : BracketPair{{l, i}, at, true};
        }
    }
    return {};
}

BracketPair findBrackets(Document *doc, Highlighter *hl, TextPos caret)
{
    if (!doc || caret.line < 0 || caret.line >= doc->lineCount()) return {};
    const BracketPair after = from(doc, hl, caret);
    return after.ok || after.waitingFor >= 0 || caret.col == 0 ? after : from(doc, hl, {caret.line, caret.col - 1});
}
