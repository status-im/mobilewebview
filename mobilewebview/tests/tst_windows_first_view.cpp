#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "enginetest.h"

#include "MobileWebView/mobilewebviewdownload.h"

#include <QTemporaryDir>

using namespace EngineTesting;

/// While a view comes up, which takes seconds for the first one. The tests go in
/// this order: the first one starts the engine.
class WindowsFirstViewTest : public EngineTest
{
    Q_OBJECT

private slots:
    void userAgentIsKnownWithoutAWindow();
    void loadIsToldAtOnce();
    void viewThatComesTooLateGoes();
    void downloadCanceledMeanwhileIsNotMade();
};

namespace {

// Where a view waits that is in no window.
bool waitForNoViews()
{
    const HWND parking = FindWindowW(L"MobileWebViewParking", nullptr);
    return parking && QTest::qWaitFor([parking]() { return !GetWindow(parking, GW_CHILD); }, kTimeoutMs);
}

} // namespace

void WindowsFirstViewTest::userAgentIsKnownWithoutAWindow()
{
    MobileWebViewBackend backend;
    QVERIFY(backend.defaultHttpUserAgent().isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(!backend.defaultHttpUserAgent().isEmpty(), kTimeoutMs);
    QVERIFY(waitForNoViews());
}

void WindowsFirstViewTest::loadIsToldAtOnce()
{
    PageServer server;
    server.setPage("/", "page");
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);

    backend.loadUrl(server.url("/"));
    QVERIFY(backend.loading());
    QTRY_VERIFY_WITH_TIMEOUT(!backend.loading(), kTimeoutMs);
    QVERIFY(backend.loaded());
}

void WindowsFirstViewTest::viewThatComesTooLateGoes()
{
    PageServer server;
    server.setPage("/", "page");
    {
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        backend.loadUrl(server.url("/"));
    }
    {
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        backend.setOffTheRecord(true); // makes another view
        QVERIFY(loadUrl(backend, server.url("/")));
    }
    QVERIFY(waitForNoViews());
}

void WindowsFirstViewTest::downloadCanceledMeanwhileIsNotMade()
{
    PageServer server;
    server.setPage("/first", "first");
    server.setPage("/second", "second");
    QTemporaryDir dir;
    QQuickWindow window;
    MobileWebViewBackend backend;
    QList<QPointer<MobileWebViewDownload>> downloads;
    MobileWebViewDownload::State end = MobileWebViewDownload::State::Requested;
    connect(&backend, &MobileWebViewBackend::downloadRequested, &backend, [&](MobileWebViewDownload *download) {
        downloads.append(download);
        connect(download, &MobileWebViewDownload::finished, &backend, [&end, download]() { end = download->state(); });
    });
    attachToWindow(backend, window);

    backend.downloadUrl(server.url("/first"));
    backend.downloadUrl(server.url("/second"));
    QTRY_COMPARE(downloads.size(), 2);
    downloads.at(0)->accept(dir.filePath(QStringLiteral("first")));
    downloads.at(0)->cancel();
    downloads.at(1)->accept(dir.filePath(QStringLiteral("second")));
    QTRY_COMPARE_WITH_TIMEOUT(end, MobileWebViewDownload::State::Completed, kTimeoutMs);
    QTest::qWait(500);
    QCOMPARE(server.requestCount("/first"), 0);
    QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("first"))));
}

QTEST_MAIN(WindowsFirstViewTest)
#include "tst_windows_first_view.moc"
