#include "enginetest.h"

using namespace EngineTesting;

namespace {

QStringList historyUrls(const MobileWebViewBackend &backend)
{
    QStringList urls;
    const QVariantList items = backend.historyItems();
    for (const QVariant &item : items)
        urls.append(item.toMap().value(QStringLiteral("url")).toString());
    return urls;
}

int pageWidth(MobileWebViewBackend &backend)
{
    return runJs(backend, QStringLiteral("document.body.offsetWidth")).toInt();
}

} // namespace

class NavigationTest : public EngineTest
{
    Q_OBJECT

private slots:
    void loadReportsItsStates();
    void failedLoadIsNotLoaded();
    void closedServer();
    void stopEndsALoad();
    void stopAtOnceKeepsThePage();
    void navigationWithoutAPageKeepsTheLastOne_data();
    void navigationWithoutAPageKeepsTheLastOne();
    void pageGoesOnLoadingAfterADownload();
    void stepWithinALoadingPageLetsItLoad();
    void stepsOfTheOldPageDoNotEndALoad_data();
    void stepsOfTheOldPageDoNotEndALoad();
    void addressOnShowIsLoadedAgain_data();
    void addressOnShowIsLoadedAgain();
    void addressMayBeLoadedAgainWhileItLoads();
    void urlFollowsTheNavigationsOfThePage();
    void urlIsWhereARedirectLed();
    void urlFollowsPushState();
    void titleFollowsThePage();
    void faviconIsTheOneThePageNames();
    void faviconFallsBackToTheSiteIcon();
    void backAndForwardFollowTheHistory();
    void clearHistoryLeavesOnlyTheCurrentPage();
    void zoomFactorScalesThePage();
    void zoomFactorStaysForTheNextPage();
    void newWindowIsLeftToTheHost();
};

void NavigationTest::loadReportsItsStates()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "<title>First</title>");

    QList<bool> loading;
    connect(&backend, &MobileWebViewBackend::loadingChanged, &backend,
            [&]() { loading.append(backend.loading()); });
    QVERIFY(loadUrl(backend, server.url("/")));

    QCOMPARE(loading, QList<bool>({true, false}));
    QCOMPARE(backend.url(), server.url("/"));
    QTRY_COMPARE(backend.loadProgress(), 100);
    QTRY_COMPARE(backend.title(), QStringLiteral("First"));
}

void NavigationTest::failedLoadIsNotLoaded()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "hello");
    QVERIFY(loadUrl(backend, server.url("/")));
    // Not on this server: an engine may still have a connection to it.
    const QUrl gone = PageServer().url("/");

    QSignalSpy loadingSpy(&backend, &MobileWebViewBackend::loadingChanged);
    QVERIFY(!loadUrl(backend, gone));
    QCOMPARE(loadingSpy.count(), 2);
    QVERIFY(!backend.loading());
}

// Only for the trials.
void NavigationTest::closedServer()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "hello");
    QVERIFY(loadUrl(backend, server.url("/")));
    const QUrl gone = server.url("/gone");
    server.close();
    const bool loaded = loadUrl(backend, gone);
    qInfo() << "ENDS loaded" << loaded << "requests to the closed server" << server.requestCount("/gone");
    QVERIFY(!loaded);
}

void NavigationTest::stopEndsALoad()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    QTcpServer silent;
    QVERIFY(silent.listen(QHostAddress::LocalHost));

    backend.loadUrl(QUrl(QStringLiteral("http://127.0.0.1:%1/").arg(silent.serverPort())));
    QTRY_VERIFY_WITH_TIMEOUT(backend.loading(), kTimeoutMs);
    backend.stop();
    QTRY_VERIFY_WITH_TIMEOUT(!backend.loading(), kTimeoutMs);
    QVERIFY(!backend.loaded());
}

void NavigationTest::stopAtOnceKeepsThePage()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "<title>First</title>");
    server.setPage("/next", "<title>Next</title>");
    QVERIFY(loadUrl(backend, server.url("/")));

    // The load has to wait for the bridge.
    QVERIFY(backend.installMessageBridge(QStringLiteral("qt"), {QStringLiteral("*")}, QStringLiteral("key")));
    backend.loadUrl(server.url("/next"));
    backend.stop();
    QTRY_VERIFY_WITH_TIMEOUT(!backend.loading(), kTimeoutMs);
    QTest::qWait(300);
    QVERIFY(!backend.loading());
    QVERIFY(backend.loaded());
    QCOMPARE(backend.url(), server.url("/"));
    QCOMPARE(backend.title(), QStringLiteral("First"));
}

void NavigationTest::navigationWithoutAPageKeepsTheLastOne_data()
{
    QTest::addColumn<bool>("byPage");
    QTest::newRow("page") << true;
    QTest::newRow("host") << false;
}

void NavigationTest::navigationWithoutAPageKeepsTheLastOne()
{
    QFETCH(bool, byPage);
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "<title>First</title>");
    server.setPage("/empty", QByteArray(), QByteArray(), "204 No Content");
    server.setPage("/file", "content", "Content-Disposition: attachment\r\n");
    server.hold("/late");
    QVERIFY(loadUrl(backend, server.url("/")));

    for (const char *path : {"/empty", "/file", "/late"}) {
        load(backend, [&]() {
            if (byPage)
                backend.runJavaScript(QStringLiteral("location.href = '%1'").arg(QLatin1String(path)));
            else
                backend.loadUrl(server.url(path));
            if (path == QByteArray("/late") && QTest::qWaitFor([&]() { return server.requestCount(path) == 1; }, kTimeoutMs))
                backend.stop();
        });
        QCOMPARE(server.requestCount(path), 1);
        QCOMPARE(backend.url(), server.url("/"));
        QCOMPARE(backend.title(), QStringLiteral("First"));
        QVERIFY(backend.loaded());
    }
}

void NavigationTest::pageGoesOnLoadingAfterADownload()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "<title>First</title><img src=/late>");
    server.hold("/late");
    server.setPage("/file", "content", "Content-Disposition: attachment\r\n");
    QSignalSpy downloads(&backend, &MobileWebViewBackend::downloadRequested);

    backend.loadUrl(server.url("/"));
    QTRY_COMPARE_WITH_TIMEOUT(server.requestCount("/late"), 1, kTimeoutMs);
    backend.runJavaScript(QStringLiteral("location.href = '/file'"));
    QTRY_COMPARE_WITH_TIMEOUT(downloads.size(), 1, kTimeoutMs);
    QTest::qWait(300);
    QVERIFY(backend.loading());

    server.setPage("/late", QByteArray());
    QTRY_VERIFY_WITH_TIMEOUT(backend.loaded() && !backend.loading(), kTimeoutMs);
    QCOMPARE(backend.url(), server.url("/"));
    QCOMPARE(backend.title(), QStringLiteral("First"));
}

void NavigationTest::stepWithinALoadingPageLetsItLoad()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "<title>First</title><img src=/late>");
    server.hold("/late");
    backend.loadUrl(server.url("/"));
    QTRY_COMPARE_WITH_TIMEOUT(server.requestCount("/late"), 1, kTimeoutMs);

    backend.loadUrl(server.url("/#part"));
    QTRY_COMPARE_WITH_TIMEOUT(runJs(backend, QStringLiteral("location.hash")), QStringLiteral("#part"), kTimeoutMs);
    server.setPage("/late", QByteArray());
    QTRY_VERIFY_WITH_TIMEOUT(backend.loaded() && !backend.loading(), kTimeoutMs);
    QCOMPARE(backend.url(), server.url("/#part"));
    QCOMPARE(server.requestCount("/"), 1);
}

void NavigationTest::stepsOfTheOldPageDoNotEndALoad_data()
{
    QTest::addColumn<QByteArray>("next");
    QTest::newRow("page") << QByteArray("/next");
    QTest::newRow("part of a page") << QByteArray("/next#part");
}

void NavigationTest::stepsOfTheOldPageDoNotEndALoad()
{
    QFETCH(QByteArray, next);
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "<script>let n = 0; setInterval(() => history.replaceState(null, '', '/?' + ++n), 5)</script>");
    server.hold("/next");
    QVERIFY(loadUrl(backend, server.url("/")));

    backend.loadUrl(server.url(next));
    QTRY_COMPARE_WITH_TIMEOUT(server.requestCount("/next"), 1, kTimeoutMs);
    QTRY_VERIFY(backend.loading());
    for (int i = 0; i < 30; ++i) {
        QTest::qWait(10);
        QVERIFY(backend.loading());
        QCOMPARE(backend.url(), server.url(next));
    }
    server.setPage("/next", "next");
    QTRY_VERIFY_WITH_TIMEOUT(backend.loaded() && !backend.loading(), kTimeoutMs);
    QCOMPARE(backend.url(), server.url(next));
}

void NavigationTest::addressOnShowIsLoadedAgain_data()
{
    QTest::addColumn<QByteArray>("path");
    QTest::newRow("page") << QByteArray("/");
    QTest::newRow("part of a page") << QByteArray("/#part");
}

void NavigationTest::addressOnShowIsLoadedAgain()
{
    QFETCH(QByteArray, path);
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "page");
    QVERIFY(loadUrl(backend, server.url(path)));

    QVERIFY(loadUrl(backend, server.url(path)));
    QCOMPARE(server.requestCount("/"), 2);
    QCOMPARE(backend.url(), server.url(path));
}

void NavigationTest::addressMayBeLoadedAgainWhileItLoads()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "page");
    server.hold("/next");
    QVERIFY(loadUrl(backend, server.url("/")));

    backend.loadUrl(server.url("/next"));
    QTRY_COMPARE_WITH_TIMEOUT(server.requestCount("/next"), 1, kTimeoutMs);
    backend.loadUrl(server.url("/next"));
    QTest::qWait(300);
    server.setPage("/next", "<title>Next</title>");
    QTRY_VERIFY_WITH_TIMEOUT(backend.loaded() && !backend.loading(), kTimeoutMs);
    QCOMPARE(backend.url(), server.url("/next"));
    QCOMPARE(backend.title(), QStringLiteral("Next"));
}

void NavigationTest::urlIsWhereARedirectLed()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "page");
    server.setPage("/moved", QByteArray(), "Location: " + server.url("/").toEncoded() + "\r\n", "302 Found");
    QVERIFY(loadUrl(backend, server.url("/")));

    // Back to the page on show, so its address does not change.
    QVERIFY(loadUrl(backend, server.url("/moved", QStringLiteral("localhost"))));
    QCOMPARE(backend.url(), server.url("/"));
}

void NavigationTest::urlFollowsTheNavigationsOfThePage()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/1", "one");
    server.setPage("/2", "two");
    QVERIFY(loadUrl(backend, server.url("/1")));

    QVERIFY(load(backend, [&]() { backend.runJavaScript(QStringLiteral("location.href = '/2'")); }));
    QCOMPARE(backend.url(), server.url("/2"));
}

void NavigationTest::urlFollowsPushState()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/1", "one");
    QVERIFY(loadUrl(backend, server.url("/1")));

    backend.runJavaScript(QStringLiteral("history.pushState({}, '', '/2')"));
    QTRY_COMPARE(backend.url(), server.url("/2"));
    QTRY_VERIFY(backend.canGoBack());
}

void NavigationTest::titleFollowsThePage()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "<title>First</title>");
    QVERIFY(loadUrl(backend, server.url("/")));
    QTRY_COMPARE(backend.title(), QStringLiteral("First"));

    backend.runJavaScript(QStringLiteral("document.title = 'Second'"));
    QTRY_COMPARE(backend.title(), QStringLiteral("Second"));
}

void NavigationTest::faviconIsTheOneThePageNames()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "<link rel='icon' href='/icon.png'>");
    QVERIFY(loadUrl(backend, server.url("/")));
    QTRY_COMPARE(backend.favicon(), server.url("/icon.png").toString());
}

void NavigationTest::faviconFallsBackToTheSiteIcon()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/page", "hello");
    QVERIFY(loadUrl(backend, server.url("/page")));
    QTRY_COMPARE(backend.favicon(), server.url("/favicon.ico").toString());
}

void NavigationTest::backAndForwardFollowTheHistory()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    QStringList urls;
    for (const QByteArray &path : {QByteArray("/1"), QByteArray("/2"), QByteArray("/3")}) {
        server.setPage(path, "<title>Page " + path.mid(1) + "</title>");
        QVERIFY(loadUrl(backend, server.url(path)));
        urls.append(server.url(path).toString());
    }
    QTRY_VERIFY(backend.canGoBack());
    QVERIFY(!backend.canGoForward());
    QTRY_COMPARE(historyUrls(backend), urls);
    QCOMPARE(backend.currentHistoryIndex(), 2);
    QTRY_COMPARE(backend.historyItems().at(1).toMap().value(QStringLiteral("title")).toString(),
                 QStringLiteral("Page 2"));

    QVERIFY(load(backend, [&]() { backend.goBack(); }));
    QCOMPARE(backend.url(), server.url("/2"));
    QTRY_VERIFY(backend.canGoForward());
    QTRY_COMPARE(backend.currentHistoryIndex(), 1);

    QVERIFY(load(backend, [&]() { backend.goForward(); }));
    QCOMPARE(backend.url(), server.url("/3"));
    QTRY_VERIFY(!backend.canGoForward());

    QVERIFY(load(backend, [&]() { backend.goBackOrForward(-2); }));
    QCOMPARE(backend.url(), server.url("/1"));
    QTRY_VERIFY(!backend.canGoBack());
    QTRY_COMPARE(backend.currentHistoryIndex(), 0);
}

void NavigationTest::clearHistoryLeavesOnlyTheCurrentPage()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    for (const QByteArray &path : {QByteArray("/1"), QByteArray("/2")}) {
        server.setPage(path, "hello");
        QVERIFY(loadUrl(backend, server.url(path)));
    }
    QTRY_VERIFY(backend.canGoBack());

    backend.clearHistory();
    QTRY_VERIFY(!backend.canGoBack());
    QTRY_COMPARE(historyUrls(backend), QStringList(server.url("/2").toString()));
    QCOMPARE(backend.url(), server.url("/2"));
}

void NavigationTest::zoomFactorScalesThePage()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "<!doctype html><body style='margin: 0'>hello</body>");
    QVERIFY(loadUrl(backend, server.url("/")));
    const int width = pageWidth(backend);
    QVERIFY(width > 0);

    // Twice as large, so half as much fits.
    backend.setZoomFactor(2);
    QTRY_COMPARE(pageWidth(backend), width / 2);
    backend.setZoomFactor(1);
    QTRY_COMPARE(pageWidth(backend), width);
}

void NavigationTest::zoomFactorStaysForTheNextPage()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    for (const QByteArray &path : {QByteArray("/1"), QByteArray("/2")})
        server.setPage(path, "<!doctype html><body style='margin: 0'>hello</body>");
    QVERIFY(loadUrl(backend, server.url("/1")));
    const int width = pageWidth(backend);
    backend.setZoomFactor(2);
    QTRY_COMPARE(pageWidth(backend), width / 2);

    QVERIFY(loadUrl(backend, server.url("/2")));
    QTRY_COMPARE(pageWidth(backend), width / 2);
}

void NavigationTest::newWindowIsLeftToTheHost()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "<a id='link' href='/other' target='_blank'>other</a>");
    QVERIFY(loadUrl(backend, server.url("/")));

    QSignalSpy newWindow(&backend, &MobileWebViewBackend::newWindowRequested);
    backend.runJavaScript(QStringLiteral("document.getElementById('link').click()"));
    QTRY_COMPARE(newWindow.count(), 1);
    QCOMPARE(newWindow.at(0).at(0).toUrl(), server.url("/other"));
    QCOMPARE(backend.url(), server.url("/"));
    QCOMPARE(server.requestCount("/other"), 0);
}

QTEST_MAIN(NavigationTest)
#include "tst_navigation.moc"
