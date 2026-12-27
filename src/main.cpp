// mk170 — Native Linux configurator for Evision MK170 RGB Keyboard (320f:505b).

#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>

#include "backend.h"
#include "cli.h"
#include "theme.h"
#include "translator.h"
#include "trayicon.h"

int main(int argc, char *argv[]) {
    if (const int cliCode = mk170::maybeRunCli(argc, argv); cliCode >= 0)
        return cliCode;

    bool startInTray = false;
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], "--tray") == 0)
            startInTray = true;
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName("mk170");
    app.setApplicationVersion("0.2.0");

    app.setDesktopFileName("mk170");
    app.setWindowIcon(QIcon::fromTheme("mk170", QIcon(":/mk170.svg")));

    QQuickStyle::setStyle("Material");

    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    Backend backend;

    TrayIcon tray;
    const bool trayReady = tray.registerInTray();
    auto updateQuitOnLastWindowClosed = [&app, &backend, &tray, startInTray] {
        const bool keepAliveInTray = tray.isRegistered() && backend.closeToTray();
        const bool waitingForTray = startInTray && !tray.isRegistered();
        app.setQuitOnLastWindowClosed(!keepAliveInTray && !waitingForTray);
    };
    updateQuitOnLastWindowClosed();

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("trayAvailable", trayReady);
    engine.rootContext()->setContextProperty("startInTray", startInTray);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    auto *mainWindow = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (mainWindow && startInTray)
        mainWindow->hide();

    QObject::connect(&tray, &TrayIcon::registrationChanged, &app,
                     [&engine, updateQuitOnLastWindowClosed](bool registered) {
                         engine.rootContext()->setContextProperty("trayAvailable", registered);
                         updateQuitOnLastWindowClosed();
                     });

    QObject::connect(&tray, &TrayIcon::toggleWindowRequested, &app, [mainWindow] {
        if (!mainWindow)
            return;
        if (mainWindow->isVisible()) {
            mainWindow->hide();
        } else {
            mainWindow->show();
            mainWindow->raise();
            mainWindow->requestActivate();
        }
    });
    QObject::connect(&tray, &TrayIcon::toggleScreensaverRequested, &backend, &Backend::toggleScreensaverPreview);
    QObject::connect(&tray, &TrayIcon::quitRequested, &app, [&app, mainWindow] {
        if (mainWindow)
            mainWindow->setProperty("quitting", true);
        app.quit();
    });
    QObject::connect(&backend, &Backend::companionChanged, &app, updateQuitOnLastWindowClosed);

    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) {
                window->grabWindow().save(shot);
                window->setProperty("quitting", true);
            }
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
