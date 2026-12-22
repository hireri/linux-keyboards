// Renders the QML UI and saves screenshots (dev tool, not shipped).
#include <QApplication>
#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QPalette>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStyle>
#include <QStyleHints>
#include <QTimer>
#include <QUrl>
#include <cstdio>

#include "bridge.h"
#include "theme_manager.h"

static void save(QQuickWindow *w, const char *name) {
    const QImage img = w->grabWindow();
    const QString path = QStringLiteral("ui-shot-%1%2.png").arg(QString::fromLatin1(qgetenv("G70_TAG")), QLatin1String(name));
    img.save(path);
    std::printf("saved %s (%dx%d)\n", qPrintable(path), img.width(), img.height());
}

int main(int argc, char **argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORMTHEME") &&
        QFileInfo::exists(QDir::homePath() + QStringLiteral("/.config/qt6ct/qt6ct.conf"))) {
        qputenv("QT_QPA_PLATFORMTHEME", "qt6ct");
    }
    ThemeManager::prepareStartupStyle(qEnvironmentVariable("G70_THEME"));
    QApplication app(argc, argv);
    ThemeManager themeManager(qEnvironmentVariable("G70_THEME"));
    std::printf("style=%s qqc=%s\n",
                qPrintable(QApplication::style() ? QApplication::style()->objectName() : QStringLiteral("none")),
                qPrintable(QQuickStyle::name()));

    Bridge bridge;
    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("galaxy70"), new LutProvider(&bridge));
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &themeManager);
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
    engine.rootContext()->setContextProperty(QStringLiteral("startupColors"), bridge.colors());
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) return 1;
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QTimer::singleShot(700, [win] { save(win, "keys"); });
    QTimer::singleShot(900, [&] {
        // Paint a nice spread of colours so we can inspect glow & neighbor blending
        bridge.setColor(2, QStringLiteral("#ffffff"));   // F2 white
        bridge.setColor(3, QStringLiteral("#0a84ff"));   // F3 blue
        bridge.setColor(4, QStringLiteral("#ff3b30"));   // F4 red
        bridge.setColor(32, QStringLiteral("#00c7be"));  // W teal
        bridge.setColor(46, QStringLiteral("#bf5af2"));  // A purple
        bridge.setColor(47, QStringLiteral("#ff2d92"));  // S pink
        bridge.setColor(48, QStringLiteral("#ffcc00"));  // D gold
        bridge.setColor(77, QStringLiteral("#34c759"));  // Space green
    });
    QTimer::singleShot(1350, [win] { save(win, "painted"); });
    QTimer::singleShot(1550, [win] {
        win->setProperty("tab", 1);
        win->setProperty("effectId", 6); // Colourful rainbow preview
    });
    QTimer::singleShot(2100, [win, &app] { save(win, "effects"); app.quit(); });
    QTimer::singleShot(8000, &app, &QCoreApplication::quit);
    return app.exec();
}
