#include <QtTest/QtTest>

#include <QScopeGuard>
#include <QSignalSpy>
#include <QVariant>

#include "../src/darwin/userscripts.h"

#if defined(Q_OS_MACOS) || defined(Q_OS_IOS)

class UserScriptsManagerTest : public QObject
{
    Q_OBJECT

private slots:
    void installBridgeAndEvaluateAndPost();
    void messageReachesOnlyItsRecipient_data();
    void messageReachesOnlyItsRecipient();
    void nullWebViewBranches();
};

void UserScriptsManagerTest::installBridgeAndEvaluateAndPost()
{
    WKWebViewConfiguration *cfg = [[WKWebViewConfiguration alloc] init];
    WKWebView *webView = [[WKWebView alloc] initWithFrame:CGRectZero configuration:cfg];

    UserScriptsManager manager(webView, nullptr);

    // Before install: should hit "bridge not installed" branch and return.
    manager.postMessageToJavaScript(QStringLiteral("{\"pre\":\"install\"}"));

    const QList<UserScriptInfo> userScripts = {
        UserScriptInfo(QStringLiteral(":/missing/script.js"), false),
        UserScriptInfo(QStringLiteral(":/CustomWebView/js/bootstrap_page.js"), true),
    };

    const bool ok = manager.installMessageBridge(
        QStringLiteral("qt"),
        QStringList{QStringLiteral("*")},
        QStringLiteral("invoke"),
        QStringLiteral(":/missing/qwebchannel.js"),
        userScripts);
    QVERIFY(ok);
    QVERIFY(manager.isBridgeInstalled());
    QCOMPARE(manager.bridgeNamespace(), QStringLiteral("qt"));

    // Cover updateAllowedOrigins/removeAllUserScripts helpers.
    manager.updateAllowedOrigins({QStringLiteral("https://example.com")});
    manager.removeAllUserScripts();

    QEventLoop loop;
    QVariant evalResult;
    QString evalError;
    manager.evaluateJavaScript(QStringLiteral("1 + 1"), [&](id result, NSError *error) {
        if (error) {
            evalError = QString::fromNSString(error.localizedDescription);
        } else if (result) {
            if ([result isKindOfClass:[NSNumber class]]) {
                evalResult = [(NSNumber *)result intValue];
            } else if ([result isKindOfClass:[NSString class]]) {
                evalResult = QString::fromNSString((NSString *)result);
            }
        }
        loop.quit();
    });

    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    timeout.start(5000);
    loop.exec();

    QVERIFY2(evalError.isEmpty(), qPrintable(evalError));
    QCOMPARE(evalResult.toInt(), 2);

    manager.postMessageToJavaScript(QStringLiteral("{\"kind\":\"fromQt\"}"));

    [webView release];
    [cfg release];
}

void UserScriptsManagerTest::messageReachesOnlyItsRecipient_data()
{
    QTest::addColumn<QString>("page");
    QTest::addColumn<QString>("recipient");
    QTest::addColumn<QString>("got");

    const QString page = QStringLiteral("https://listed.example/");
    const QString madeByIt = QStringLiteral("blob:https://listed.example/9c4a");
    const QString listed = QStringLiteral("https://listed.example");
    const QString other = QStringLiteral("https://other.example");
    QTest::newRow("any page") << page << QString() << QStringLiteral("hello");
    QTest::newRow("this page") << page << listed << QStringLiteral("hello");
    QTest::newRow("another page") << page << other << QStringLiteral("nothing");
    QTest::newRow("a file") << page << QStringLiteral("file://") << QStringLiteral("nothing");
    QTest::newRow("the page that made this one") << madeByIt << listed << QStringLiteral("hello");
    QTest::newRow("a page that did not make this one") << madeByIt << other << QStringLiteral("nothing");
}

void UserScriptsManagerTest::messageReachesOnlyItsRecipient()
{
    QFETCH(QString, page);
    QFETCH(QString, recipient);
    QFETCH(QString, got);

    WKWebView *webView = [[WKWebView alloc] initWithFrame:CGRectZero];
    const auto release = qScopeGuard([webView]() { [webView release]; });
    UserScriptsManager manager(webView, nullptr);
    QVERIFY(manager.installMessageBridge(QStringLiteral("qt"), {QStringLiteral("*")}, QStringLiteral("key")));
    const auto shown = [&manager]() {
        QString value;
        bool answered = false;
        manager.evaluateJavaScript(QStringLiteral("document.documentElement.dataset.got"),
                                   [&](id result, NSError *) {
            value = QString::fromNSString((NSString *)result);
            answered = true;
        });
        return QTest::qWaitFor([&answered]() { return answered; }) ? value : QString();
    };

    [webView loadHTMLString:@"<script>const shown = document.documentElement.dataset; shown.got = 'nothing';"
                             "qt.webChannelTransport.onmessage = event => shown.got = event.data;</script>"
                    baseURL:[NSURL URLWithString:page.toNSString()]];
    QTRY_COMPARE_WITH_TIMEOUT(shown(), QStringLiteral("nothing"), 10000);

    manager.postMessageToJavaScript(QStringLiteral("hello"), recipient);
    QCOMPARE(shown(), got);
}

void UserScriptsManagerTest::nullWebViewBranches()
{
    UserScriptsManager manager(nullptr, nullptr);

    const bool installed = manager.installMessageBridge(
        QStringLiteral("qt"),
        QStringList{QStringLiteral("*")},
        QStringLiteral("invoke"));
    QVERIFY(!installed);

    manager.removeAllUserScripts();
    manager.updateAllowedOrigins({QStringLiteral("https://example.com")});

    bool completionCalled = false;
    manager.evaluateJavaScript(QStringLiteral("42"), [&](id result, NSError *error) {
        Q_UNUSED(result);
        completionCalled = true;
        QVERIFY(error != nil);
    });
    QVERIFY(completionCalled);
}

QTEST_MAIN(UserScriptsManagerTest)
#include "tst_userscripts_manager.moc"

#endif
