#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "enginetest.h"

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

QTEST_MAIN(WindowsFirstViewTest)
#include "tst_windows_first_view.moc"
