#pragma once
#include <QHash>
#include <QString>
#include <QVector>

// Markdown (GitHub's kind) to HTML that QTextDocument can show.
namespace Markdown {
struct Image {
    QString source;          // as written
    QString alt;
    int width = 0, height = 0;   // as given; 0: not
    int percent = 0;         // of the page's width, if that's how the width was given
};
struct Code { int line = 0; QString language; };   // line: 0-based, of its first line of text
struct Result {
    QString html;            // pictures are <img src="md:N">, N an index in images
    QVector<Image> images;
    QVector<Code> codes;     // in order
};
// Blocks start with <a name="@N">, N being their 0-based line; headings also with <a name="slug">.
Result toHtml(const QString &text);
// The name GitHub gives a heading, for #links.
QString slug(const QString &heading);
}
