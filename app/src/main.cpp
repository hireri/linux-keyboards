#include <QApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QPalette>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QStyle>
#include <QStyleHints>
#include <QUrl>

#include "bridge.h"
#include "cli.h"
#include "theme_manager.h"

int main(int argc, char **argv) {
    if (g70::isCliInvocation(argc, argv)) {
        return g70::runCli(argc, argv);
    }

    // If qt6ct is configured on the system (e.g. Darkly + Matugen on Hyprland/Sway) and
    // QT_QPA_PLATFORMTHEME wasn't exported into this shell, enable it so Darkly loads.
    // Skip inside AppImage where bundled Qt cannot load host-compiled qt6ct plugins.
    if (!qEnvironmentVariableIsSet("APPIMAGE") &&
        qEnvironmentVariableIsEmpty("QT_QPA_PLATFORMTHEME") &&
        QFileInfo::exists(QDir::homePath() + QStringLiteral("/.config/qt6ct/qt6ct.conf"))) {
        qputenv("QT_QPA_PLATFORMTHEME", "qt6ct");
    }

    // Prepare QQC2 style (FluentWinUI3, Universal, org.kde.desktop, etc.) BEFORE QApplication
    // so platform themes don't lock QQuickStyle prematurely.
    ThemeManager::prepareStartupStyle(qEnvironmentVariable("G70_THEME"));

    // QApplication (not QGuiApplication) is required so QStyle plugins like Darkly load
    // and org.kde.desktop (qqc2-desktop-style) can render Qt Quick Controls with Darkly.
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Linux Keyboards"));
    app.setOrganizationName(QStringLiteral("linux-keyboards"));
    app.setApplicationVersion(QStringLiteral("0.1.0"));
    app.setDesktopFileName(QStringLiteral("org.linuxkeyboards.LinuxKeyboards"));
    app.setWindowIcon(QIcon(QStringLiteral(":/resources/icons/org.linuxkeyboards.LinuxKeyboards.svg")));

    // ThemeManager configures QQuickStyle (org.kde.desktop, FluentWinUI3, Universal, etc.),
    // QStyle, QPalette, and KDE_COLOR_SCHEME_PATH before QML loads.
    ThemeManager themeManager(qEnvironmentVariable("G70_THEME"));

    if (qEnvironmentVariableIsSet("G70_THEME_DEBUG")) {
        const QPalette p = QApplication::palette();
        qInfo().nospace() << "theme debug: platform=" << QGuiApplication::platformName()
                          << " qStyle=" << (QApplication::style() ? QApplication::style()->objectName() : QStringLiteral("none"))
                          << " qqcStyle=" << QQuickStyle::name()
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
                          << " colorScheme=" << int(QGuiApplication::styleHints()->colorScheme())
#endif
                          << " window=" << p.color(QPalette::Window).name()
                          << " windowText=" << p.color(QPalette::WindowText).name()
                          << " base=" << p.color(QPalette::Base).name()
                          << " button=" << p.color(QPalette::Button).name()
                          << " highlight=" << p.color(QPalette::Highlight).name();
    }

    Bridge bridge;
    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("galaxy70"), new LutProvider(&bridge));
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &themeManager);
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
    engine.rootContext()->setContextProperty(QStringLiteral("startupColors"), bridge.colors());
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) return 1;
    return app.exec();
}
