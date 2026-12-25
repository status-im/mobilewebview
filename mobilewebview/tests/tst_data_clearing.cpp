#include "enginetest.h"

#include <QRegularExpression>

using namespace EngineTesting;

namespace {

// Pages of one site, with one thing of every kind a site keeps: a cookie that
// page scripts cannot read (set by /login), a script in the HTTP cache, and an
// item in DOM storage. Every page has a path of its own, so that visiting the
// next one is a plain load, never a reload.
class Site
{
public:
    Site()
    {
        const QByteArray body = "<!doctype html><script src='/cached.js'></script>";
        server.setPage("/login", body,
                       "Cache-Control: no-store\r\n"
                       "Set-Cookie: session=1; HttpOnly; Max-Age=3600\r\n");
        for (const QByteArray &path : {QByteArray("/before"), QByteArray("/after")})
            server.setPage(path, body, "Cache-Control: no-store\r\n");
        server.setPage("/cached.js", "window.cached = true;",
                       "Content-Type: text/javascript\r\nCache-Control: public, max-age=3600\r\n");
    }

    bool visit(MobileWebViewBackend &backend, const QByteArray &path,
               const QString &host = QStringLiteral("127.0.0.1"))
    {
        return loadUrl(backend, server.url(path, host));
    }

    QByteArray cookieSentTo(const QByteArray &path) const { return server.lastHeader(path, "cookie"); }

    PageServer server;
};

const QString kStore = QStringLiteral("localStorage.setItem('kept', 'yes'); 'ok'");
const QString kStored = QStringLiteral("localStorage.getItem('kept') || 'nothing'");

} // namespace

class DataClearingTest : public EngineTest
{
    Q_OBJECT

private slots:
    void clearHttpCacheMakesThePageFetchAgain();
    void deleteAllCookiesLogsThePageOut();
    void clearDomStorageEmptiesIt();
    void clearProfileDataClearsEveryCategory();
    void clearSiteDataSparesOtherSites();
    void clearSiteDataReloadsTheCurrentPage();
    void clearSiteDataOnBlankUrlIsNoOp();
    void reloadAndBypassCacheFetchesAgain();
};

void DataClearingTest::clearHttpCacheMakesThePageFetchAgain()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setOffTheRecord(true);
    attachToWindow(backend, window);
    Site site;

    QVERIFY(site.visit(backend, "/login"));
    QVERIFY(site.visit(backend, "/before"));
    QCOMPARE(site.server.requestCount("/cached.js"), 1);

    QSignalSpy completed(&backend, &MobileWebViewBackend::clearHttpCacheCompleted);
    backend.clearHttpCache();
    QVERIFY(backend.clearing());
    QTRY_COMPARE_WITH_TIMEOUT(completed.count(), 1, kTimeoutMs);
    QVERIFY(!backend.clearing());

    QVERIFY(site.visit(backend, "/after"));
    QCOMPARE(site.server.requestCount("/cached.js"), 2);
    QCOMPARE(site.cookieSentTo("/after"), QByteArray("session=1"));
}

void DataClearingTest::deleteAllCookiesLogsThePageOut()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setOffTheRecord(true);
    attachToWindow(backend, window);
    Site site;

    QVERIFY(site.visit(backend, "/login"));
    QCOMPARE(runJs(backend, kStore), QStringLiteral("ok"));
    QVERIFY(site.visit(backend, "/before"));
    QCOMPARE(site.cookieSentTo("/before"), QByteArray("session=1"));

    QSignalSpy completed(&backend, &MobileWebViewBackend::deleteAllCookiesCompleted);
    backend.deleteAllCookies();
    QTRY_COMPARE_WITH_TIMEOUT(completed.count(), 1, kTimeoutMs);

    QVERIFY(site.visit(backend, "/after"));
    QCOMPARE(site.cookieSentTo("/after"), QByteArray());
    QCOMPARE(runJs(backend, kStored), QStringLiteral("yes"));
}

void DataClearingTest::clearDomStorageEmptiesIt()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setOffTheRecord(true);
    attachToWindow(backend, window);
    Site site;

    QVERIFY(site.visit(backend, "/login"));
    QCOMPARE(runJs(backend, kStore), QStringLiteral("ok"));

    QSignalSpy completed(&backend, &MobileWebViewBackend::clearDomStorageCompleted);
    backend.clearDomStorage();
    QTRY_COMPARE_WITH_TIMEOUT(completed.count(), 1, kTimeoutMs);

    QVERIFY(site.visit(backend, "/after"));
    QCOMPARE(runJs(backend, kStored), QStringLiteral("nothing"));
    QCOMPARE(site.cookieSentTo("/after"), QByteArray("session=1"));
}

void DataClearingTest::clearProfileDataClearsEveryCategory()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setOffTheRecord(true);
    attachToWindow(backend, window);
    Site site;

    QVERIFY(site.visit(backend, "/login"));
    QCOMPARE(runJs(backend, kStore), QStringLiteral("ok"));

    QSignalSpy completed(&backend, &MobileWebViewBackend::clearProfileDataCompleted);
    backend.clearProfileData();
    QTRY_COMPARE_WITH_TIMEOUT(completed.count(), 1, kTimeoutMs);
    QVERIFY(!backend.clearing());

    QVERIFY(site.visit(backend, "/after"));
    QCOMPARE(site.server.requestCount("/cached.js"), 2);
    QCOMPARE(site.cookieSentTo("/after"), QByteArray());
    QCOMPARE(runJs(backend, kStored), QStringLiteral("nothing"));
}

void DataClearingTest::clearSiteDataSparesOtherSites()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setOffTheRecord(true);
    attachToWindow(backend, window);
    Site site;
    const QString other = QStringLiteral("localhost");

    QVERIFY(site.visit(backend, "/login", other));
    QCOMPARE(runJs(backend, kStore), QStringLiteral("ok"));
    QVERIFY(site.visit(backend, "/login"));
    QCOMPARE(runJs(backend, kStore), QStringLiteral("ok"));
    QVERIFY(site.visit(backend, "/before"));
    QCOMPARE(site.cookieSentTo("/before"), QByteArray("session=1"));
    QCOMPARE(runJs(backend, QStringLiteral("sessionStorage.setItem('kept', 'yes'); 'ok'")), QStringLiteral("ok"));

    // It ends with a reload of the current page.
    QSignalSpy completed(&backend, &MobileWebViewBackend::clearSiteDataCompleted);
    QVERIFY(load(backend, [&]() { backend.clearSiteData(); }));
    QCOMPARE(completed.count(), 1);

    QCOMPARE(site.server.requestCount("/before"), 2);
    QCOMPARE(site.cookieSentTo("/before"), QByteArray());
    QCOMPARE(runJs(backend, kStored), QStringLiteral("nothing"));
    QCOMPARE(runJs(backend, QStringLiteral("sessionStorage.getItem('kept') || 'nothing'")), QStringLiteral("nothing"));

    QVERIFY(site.visit(backend, "/after", other));
    QCOMPARE(site.cookieSentTo("/after"), QByteArray("session=1"));
    QCOMPARE(runJs(backend, kStored), QStringLiteral("yes"));
}

void DataClearingTest::clearSiteDataReloadsTheCurrentPage()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setOffTheRecord(true);
    attachToWindow(backend, window);
    Site site;
    QVERIFY(site.visit(backend, "/before"));

    QVERIFY(load(backend, [&]() { backend.clearSiteData(); }));
    QCOMPARE(site.server.requestCount("/before"), 2);
    QCOMPARE(site.server.requestCount("/cached.js"), 2);
    QCOMPARE(backend.url(), site.server.url("/before"));
}

void DataClearingTest::clearSiteDataOnBlankUrlIsNoOp()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    QVERIFY(loadUrl(backend, QUrl(QStringLiteral("about:blank"))));

    QSignalSpy completed(&backend, &MobileWebViewBackend::clearSiteDataCompleted);
    QTest::ignoreMessage(QtWarningMsg,
                         QRegularExpression(QStringLiteral(
                             "MobileWebViewBackend::clearSiteData: current url has no clearable host")));
    backend.clearSiteData();
    QTRY_COMPARE(completed.count(), 1);
    QVERIFY(!backend.clearing());
}

void DataClearingTest::reloadAndBypassCacheFetchesAgain()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setOffTheRecord(true);
    attachToWindow(backend, window);
    Site site;
    QVERIFY(site.visit(backend, "/login"));
    QVERIFY(site.visit(backend, "/before"));
    QCOMPARE(site.server.requestCount("/cached.js"), 1);

    QVERIFY(load(backend, [&]() { backend.reloadAndBypassCache(); }));
    QCOMPARE(site.server.requestCount("/before"), 2);
    QCOMPARE(site.server.requestCount("/cached.js"), 2);
    QCOMPARE(backend.url(), site.server.url("/before"));

    // The bypass is for that load alone.
    QVERIFY(site.visit(backend, "/after"));
    QCOMPARE(site.server.requestCount("/cached.js"), 2);
}

QTEST_MAIN(DataClearingTest)
#include "tst_data_clearing.moc"
