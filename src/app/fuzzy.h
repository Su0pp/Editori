#pragma once
#include <QStringView>
#include <QVector>

struct FuzzyMatch {
    bool ok = false;
    int score = 0;
    QVector<int> positions;  // indexes into the matched path
};

// VS Code-style fuzzy match of `query` against a relative path. Matches inside the
// file name score higher than matches spread over directories.
FuzzyMatch fuzzyMatch(QStringView query, QStringView path);
