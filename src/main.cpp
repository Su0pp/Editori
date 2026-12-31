#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QRegularExpression>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QFont>
#include <QIcon>
#include "codeview.h"
#include "svgicon.h"
#include "workspace.h"
#include "textsearch.h"
#include "terminalview.h"
#include "minimap.h"
#include "markdownview.h"
#include "prefs.h"
#include "keymap.h"
#include "colorscheme.h"
#include <QFileInfo>
#include <QFontDatabase>
#include <cstdio>

// Folders given when building, with a ':' between them; most systems need none.
static QStringList builtInPaths(const char *paths) { return QString::fromUtf8(paths).split(QLatin1Char(':'), Qt::SkipEmptyParts); }

int main(int argc, char *argv[])
{
    if (argc == 2 && !qstrcmp(argv[1], "--version")) {   // needs no screen
        std::puts("editori " EDITORI_VERSION);
        return 0;
    }
    const QStringList plugins = builtInPaths(EDITORI_QT_PLUGINS);
    for (const QString &path : plugins) QCoreApplication::addLibraryPath(path);
    QGuiApplication app(argc, argv);
    QGuiApplication::setOrganizationName(QStringLiteral("Editori"));
    QGuiApplication::setApplicationName(QStringLiteral("Editori"));
    QGuiApplication::setApplicationVersion(QStringLiteral(EDITORI_VERSION));
    QGuiApplication::setDesktopFileName(QStringLiteral("editori"));
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/data/editori.svg")));
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    qmlRegisterType<CodeView>("Editori.Core", 1, 0, "CodeView");
    qmlRegisterType<SvgIcon>("Editori.Core", 1, 0, "SvgIcon");
    qmlRegisterType<FindController>("Editori.Core", 1, 0, "FindController");
    qmlRegisterType<TerminalView>("Editori.Core", 1, 0, "TerminalView");
    qmlRegisterType<MiniMap>("Editori.Core", 1, 0, "MiniMap");
    qmlRegisterType<MarkdownView>("Editori.Core", 1, 0, "MarkdownView");
    auto *workspace = new Workspace(&app);
    qmlRegisterSingletonInstance("Editori.Core", 1, 0, "Prefs", workspace->prefs());
    qmlRegisterSingletonInstance("Editori.Core", 1, 0, "ColorScheme", workspace->colorScheme());
    qmlRegisterSingletonInstance("Editori.Core", 1, 0, "KeyMap", new KeyMap(workspace));
    qmlRegisterSingletonInstance("Editori.Core", 1, 0, "Workspace", workspace);

    QStringList args = app.arguments();
    // --line 42 or --line 42:7, before or after the file
    int line = 0, column = 0;
    if (const qsizetype at = args.indexOf(QStringLiteral("--line")); at > 0) {
        args.removeAt(at);
        static const QRegularExpression place(QStringLiteral("^(\\d+)(?::(\\d+))?$"));
        if (const auto m = place.match(args.value(at)); m.hasMatch()) {
            line = m.captured(1).toInt();
            column = m.captured(2).toInt();
            args.removeAt(at);
        }
    }
    if (args.size() > 1) {
        workspace->openFromCommandLine(args.at(1));
        if (QFileInfo(args.at(1)).isDir()) workspace->restoreSession();   // a file on its own opens alone
        else workspace->setStartPlace(line, column);
    } else if (!workspace->lastFolder().isEmpty()) {
        workspace->openFolder(workspace->lastFolder());
        workspace->restoreSession();
    }

    QQmlApplicationEngine engine;
    const QStringList modules = builtInPaths(EDITORI_QML_MODULES);
    for (const QString &path : modules) engine.addImportPath(path);
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) return 1;

    // Developer aid: EDITORI_SCREENSHOT=out.png saves a window capture and quits.
    const QString shot = qEnvironmentVariable("EDITORI_SCREENSHOT");
    if (!shot.isEmpty()) {
        auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QTimer::singleShot(qEnvironmentVariableIntValue("EDITORI_SCREENSHOT_DELAY") + 800, win, [win, shot] {
            win->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }
    return app.exec();
}
