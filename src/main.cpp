// SPDX-License-Identifier: MIT
#include "app/appcontroller.h"
#include "app/backend.h"
#include "app/firmwarecontroller.h"
#include "app/librarycontroller.h"
#include "app/projectcontroller.h"
#include "app/simulationcontroller.h"
#include "app/themecontroller.h"
#ifdef SWMCU_ENABLE_3D
#include "scene/wiregeometry.h"
#endif

#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QVariantMap>
#include <qqml.h>

using namespace swmcu::app;

namespace {

void registerFonts()
{
    const QStringList fonts = {
        QStringLiteral(":/resources/fonts/SpaceGrotesk.ttf"),
        QStringLiteral(":/resources/fonts/JetBrainsMono.ttf"),
        QStringLiteral(":/resources/fonts/MaterialSymbolsRounded.ttf"),
    };
    for (const QString& path : fonts) {
        if (QFontDatabase::addApplicationFont(path) < 0)
            qWarning("swmcu: failed to register font %s", qPrintable(path));
    }
}

} // namespace

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("swmcu"));
    QCoreApplication::setOrganizationDomain(QStringLiteral("swmcu.org"));
    QCoreApplication::setApplicationName(QStringLiteral("swmcu"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1.0.0"));
    QGuiApplication::setDesktopFileName(QStringLiteral("org.swmcu.swmcu"));
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/resources/icons/swmcu-256.png")));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("swmcu - cross-platform MCU and electronics simulator"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption screenshotOption(QStringLiteral("screenshot"),
                                        QStringLiteral("Render the main window to a PNG file and exit."),
                                        QStringLiteral("file"));
    QCommandLineOption pageOption(QStringLiteral("page"),
                                  QStringLiteral("Initial page: workbench, firmware, monitor, library, settings, help."),
                                  QStringLiteral("name"), QStringLiteral("workbench"));
    QCommandLineOption widthOption(QStringLiteral("width"), QStringLiteral("Initial window width."),
                                   QStringLiteral("pixels"));
    QCommandLineOption heightOption(QStringLiteral("height"), QStringLiteral("Initial window height."),
                                    QStringLiteral("pixels"));
    QCommandLineOption themeOption(QStringLiteral("theme"),
                                   QStringLiteral("Theme override for this run: auto, dark, light."),
                                   QStringLiteral("mode"));
    QCommandLineOption languageOption(QStringLiteral("lang"),
                                      QStringLiteral("Language override for this run, e.g. en, de, zh_CN."),
                                      QStringLiteral("code"));
    QCommandLineOption exampleOption(QStringLiteral("example"),
                                     QStringLiteral("Load a bundled example project at startup."),
                                     QStringLiteral("id"));
    parser.addOption(screenshotOption);
    parser.addOption(pageOption);
    parser.addOption(widthOption);
    parser.addOption(heightOption);
    parser.addOption(themeOption);
    parser.addOption(languageOption);
    parser.addOption(exampleOption);
    parser.process(app);

    const QString screenshotPath = parser.value(screenshotOption);
    const bool screenshotMode = parser.isSet(screenshotOption);

    registerFonts();
    QQuickStyle::setStyle(QStringLiteral("Basic"));
#ifdef SWMCU_ENABLE_3D
    qmlRegisterType<swmcu::scene::WireGeometry>("Swmcu.Scene", 1, 0, "WireGeometry");
#endif

    ThemeController theme;
    AppController appController;
    LibraryController library;
    ProjectController project;
    FirmwareController firmware;
    SimulationController simulation;
    AppBackend backend(&appController, &project, &firmware, &simulation);

    if (parser.isSet(themeOption))
        theme.setMode(parser.value(themeOption));
    if (parser.isSet(languageOption))
        appController.setLanguage(parser.value(languageOption));

    QVariantMap startup;
    startup.insert(QStringLiteral("page"), parser.value(pageOption));
    startup.insert(QStringLiteral("width"), parser.value(widthOption).toInt());
    startup.insert(QStringLiteral("height"), parser.value(heightOption).toInt());
    startup.insert(QStringLiteral("screenshot"), screenshotMode);
    startup.insert(QStringLiteral("example"), parser.value(exampleOption));

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("App"), &appController);
    engine.rootContext()->setContextProperty(QStringLiteral("Theme"), &theme);
    engine.rootContext()->setContextProperty(QStringLiteral("Library"), &library);
    engine.rootContext()->setContextProperty(QStringLiteral("Editor"), &project);
    engine.rootContext()->setContextProperty(QStringLiteral("Firmware"), &firmware);
    engine.rootContext()->setContextProperty(QStringLiteral("Sim"), &simulation);
    engine.rootContext()->setContextProperty(QStringLiteral("Startup"), startup);

    QObject::connect(&appController, &AppController::languageChanged, &engine, [&engine]() { engine.retranslate(); });

    backend.start(parser.value(exampleOption));

    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Swmcu/qml/Main.qml")));
    if (engine.rootObjects().isEmpty())
        return 1;

    if (screenshotMode) {
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst());
        if (!window) {
            qWarning("swmcu: screenshot mode requires a QQuickWindow root object");
            return 1;
        }
        QTimer::singleShot(3200, &app, [&app, window, screenshotPath]() {
            const QImage image = window->grabWindow();
            const QFileInfo info(screenshotPath);
            if (!info.absolutePath().isEmpty())
                QDir().mkpath(info.absolutePath());
            if (!image.isNull() && image.save(screenshotPath)) {
                qInfo("swmcu: screenshot saved to %s (%dx%d)", qPrintable(screenshotPath), image.width(),
                      image.height());
                app.exit(0);
            } else {
                qWarning("swmcu: failed to save screenshot to %s", qPrintable(screenshotPath));
                app.exit(1);
            }
        });
    }

    return app.exec();
}
