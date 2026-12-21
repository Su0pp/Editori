#include <QGuiApplication>
#include <QQmlApplicationEngine>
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

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setOrganizationName(QStringLiteral("Editori"));
    QGuiApplication::setApplicationName(QStringLiteral("Editori"));
    QGuiApplication::setDesktopFileName(QStringLiteral("editori"));
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/data/editori.svg")));
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    qmlRegisterType<CodeView>("Editori.Core", 1, 0, "CodeView");
    qmlRegisterType<SvgIcon>("Editori.Core", 1, 0, "SvgIcon");
    qmlRegisterType<FindController>("Editori.Core", 1, 0, "FindController");
    qmlRegisterType<TerminalView>("Editori.Core", 1, 0, "TerminalView");
    auto *workspace = new Workspace(&app);
    qmlRegisterSingletonInstance("Editori.Core", 1, 0, "Workspace", workspace);

    const QStringList args = app.arguments();
    if (args.size() > 1) workspace->openFromCommandLine(args.at(1));
    else if (!workspace->lastFolder().isEmpty()) workspace->openFolder(workspace->lastFolder());

    QQmlApplicationEngine engine;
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
