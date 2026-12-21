#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include "diagnostics.h"
#include "textbuffer.h"

class Document;

// Pure helpers between LSP's JSON and Editori's types. LSP columns are UTF-16 units,
// the same as QString indices.
namespace Lsp {

struct Edit { TextPos a, b; QString text; };
struct Location { QString path; TextPos a, b; };
struct FileEdits { QString path; int version = -1; QVector<Edit> edits; };

QString uriFromPath(const QString &path);
QString pathFromUri(const QString &uri);   // empty for anything that isn't a local file

QJsonObject position(TextPos p);
QJsonObject range(TextPos a, TextPos b);
TextPos parsePosition(const QJsonValue &v);
QVector<Edit> parseEdits(const QJsonValue &v);
QVector<Location> parseLocations(const QJsonValue &v);
// ok = false when the edit wants something unsupported (creating or deleting files...).
QVector<FileEdits> parseWorkspaceEdit(const QJsonValue &v, bool *ok);
QVector<Diagnostic> parseDiagnostics(const QJsonArray &a);
QString hoverMarkdown(const QJsonValue &contents);
QString plainFromSnippet(const QString &snippet);

// Clamps, sorts and merges edits. False if two edits overlap.
bool normalizeEdits(const TextBuffer &buf, QVector<Edit> &edits);
// True if every edit is in range and replaces exactly `word`, or inserts right beside it.
// Guards renames in files the server may have an outdated copy of.
bool replacesOnly(const TextBuffer &buf, const QVector<Edit> &edits, const QString &word);
// Splits big replacements (formatters often resend the whole file) into the parts that
// really differ, so carets and problems stay where they are. Expects normalized edits.
QVector<Edit> refined(const TextBuffer &buf, const QVector<Edit> &edits);
// Indent width and whether it's spaces, guessed from the text (4 spaces if it has no indents).
QPair<int, bool> detectIndent(const QStringList &lines);
// Applies edits as one undo step. False (and no change) if they are invalid.
bool applyEdits(Document *doc, QVector<Edit> edits);

// didChange payload turning `old` into `now`; empty if nothing changed.
QJsonArray contentChanges(const QStringList &old, const QStringList &now, bool incremental);

struct ServerSpec { QString name; QStringList command; };
QString languageIdForPath(const QString &path);
QVector<ServerSpec> serversFor(const QString &languageId);   // best first
}
