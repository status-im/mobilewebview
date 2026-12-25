#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QtWebEngineCore>
#include <QtWebEngineQuick>

// WalletStand <folder of Stand.qml> <folder for pictures>
int main(int argc, char *argv[])
{
    QtWebEngineQuick::initialize();
    QGuiApplication app(argc, argv);
    app.setApplicationVersion(QStringLiteral("2.39.0"));
    qInfo() << "Qt" << qVersion() << "WebEngine" << qWebEngineVersion() << "Chromium" << qWebEngineChromiumVersion();

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("standPictures"), app.arguments().at(2));
    engine.load(QUrl::fromLocalFile(app.arguments().at(1) + QStringLiteral("/Stand.qml")));
    return engine.rootObjects().isEmpty() ? 1 : app.exec();
}
