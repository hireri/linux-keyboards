#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QElapsedTimer>
#include <QTimer>
#include <cstdio>
#include "bridge.h"
int main(int argc, char **argv) {
    QElapsedTimer t; t.start();
    QGuiApplication app(argc, argv);
    Bridge bridge;
    qint64 tBridge = t.elapsed();
    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("galaxy70"), new LutProvider(&bridge));
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
    engine.rootContext()->setContextProperty(QStringLiteral("startupColors"), bridge.colors());
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    qint64 tLoad = t.elapsed();
    auto *w = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    QObject::connect(w, &QQuickWindow::frameSwapped, [&] {
        static bool once = false;
        if (!once) { once = true; std::printf("bridge %lld ms, engine.load %lld ms, first frame %lld ms\n", (long long)tBridge, (long long)tLoad, (long long)t.elapsed()); QTimer::singleShot(200, &app, &QCoreApplication::quit); }
    });
    QTimer::singleShot(5000, &app, &QCoreApplication::quit);
    return app.exec();
}
