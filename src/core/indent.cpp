#include "indent.h"

IndentStyle detectIndent(const QStringList &lines)
{
    int tabs = 0, spaces = 0, previous = 0;
    int steps[9] = {};
    for (int i = 0; i < lines.size() && i < 5000; ++i) {
        const QString &l = lines.at(i);
        int ws = 0;
        while (ws < l.size() && l.at(ws) == QLatin1Char(' ')) ++ws;
        if (ws == l.size()) continue;
        if (l.at(0) == QLatin1Char('\t')) { ++tabs; previous = 0; continue; }
        // " * text" lines of a block comment are one off from the code around them.
        if (ws % 2 == 1 && l.at(ws) == QLatin1Char('*')) continue;
        if (ws > 0) ++spaces;
        const int step = qAbs(ws - previous);
        if (step >= 2 && step <= 8) ++steps[step];
        previous = ws;
    }
    if (tabs > spaces) return {false, 4, true};
    int best = 0, most = 0;
    for (int w : {4, 2, 3, 8}) if (steps[w] > most) { best = w; most = steps[w]; }
    if (!best) return {};
    return {true, best, true};
}
