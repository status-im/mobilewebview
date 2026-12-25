#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QFile>
#include <QUrl>
#include <QWebChannel>
#include <qqml.h>

#include "MobileWebView/mobilewebviewbackend.h"
#include "MobileWebView/mobilewebviewcapabilities.h"
#include "MobileWebView/mobilewebviewdownload.h"
#include "agentcontrol.h"
#include "downloadtestsupport.h"
#include "openedfileintake.h"
#include "samplefiles.h"
#include "testsite.h"
#include "viewjournal.h"

static QString loadTextResource(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    return QString::fromUtf8(file.readAll());
}

int main(int argc, char *argv[])
{
    // The controls look the same everywhere: the styles of a platform do not take ours.
    if (!qEnvironmentVariableIsSet("QT_QUICK_CONTROLS_STYLE"))
        qputenv("QT_QUICK_CONTROLS_STYLE", "Basic");

    QGuiApplication app(argc, argv);
    qmlRegisterType<MobileWebViewBackend>("MobileWebView", 1, 0, "MobileWebViewBackend");
    // Capabilities are process facts, so QML reads them off a singleton and
    // never needs a MobileWebViewBackend to ask.
    qmlRegisterSingletonType<MobileWebViewCapabilities>(
        "MobileWebView", 1, 0, "MobileWebViewCapabilities",
        [](QQmlEngine *, QJSEngine *) -> QObject * { return new MobileWebViewCapabilities; });
    qmlRegisterUncreatableType<MobileWebViewDownload>(
        "MobileWebView", 1, 0, "MobileWebViewDownload",
        QStringLiteral("Created by MobileWebViewBackend via downloadRequested"));
    qmlRegisterUncreatableType<QWebChannel>("QtWebChannel", 1, 0, "QWebChannel",
                                            "QWebChannel is provided via WebChannel QML type");

    DownloadTestSupport downloadTestSupport;
    OpenedFileIntake openedFileIntake;
    TestSite testSite;
    SampleFiles sampleFiles;
    ViewJournal viewJournal;
    AgentControl agentControl(testSite, viewJournal);

    QQmlApplicationEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    engine.rootContext()->setContextProperty(
        QStringLiteral("_storageTestPageHtml"),
        loadTextResource(QStringLiteral(":/MobileWebViewTest/web/storage_profile_test.html")));
    engine.rootContext()->setContextProperty(
        QStringLiteral("_webChannelTestPageHtml"),
        loadTextResource(QStringLiteral(":/MobileWebViewTest/web/test_webchannel.html")));
    engine.rootContext()->setContextProperty(
        QStringLiteral("_downloadTest"), &downloadTestSupport);
    engine.rootContext()->setContextProperty(
        QStringLiteral("_openedFile"), &openedFileIntake);
    engine.rootContext()->setContextProperty(QStringLiteral("_site"), &testSite);
    engine.rootContext()->setContextProperty(QStringLiteral("_journal"), &viewJournal);
    engine.rootContext()->setContextProperty(QStringLiteral("_samples"), &sampleFiles);
    engine.rootContext()->setContextProperty(
        QStringLiteral("_agentPort"), 0);

    engine.load(QUrl(QStringLiteral("qrc:/MobileWebViewTest/qml/main.qml")));

    if (engine.rootObjects().isEmpty()) {
        return -1;
    }

    QObject *root = engine.rootObjects().constFirst();
    agentControl.setRootWindow(root);
    if (agentControl.start()) {
        engine.rootContext()->setContextProperty(
            QStringLiteral("_agentPort"), static_cast<int>(agentControl.port()));
        root->setProperty("agentPort", static_cast<int>(agentControl.port()));
    }

    return app.exec();
}
