#pragma once
#include <QString>
#include <QVector>

// Things in terminal output that can be opened: web addresses and file names, with an optional position.
namespace TermLinks {
struct Link {
    enum Kind { Url, File };
    Kind kind = File;
    int start = 0, length = 0;   // in the text
    QString target;              // the address, or the path as written
    int line = 0, col = 0;       // 1-based; 0 when not given
};

// What the text at `pos` could be, most likely first. A file only counts once it's known to exist,
// so the caller tries them in order.
QVector<Link> at(const QString &text, int pos);
}
