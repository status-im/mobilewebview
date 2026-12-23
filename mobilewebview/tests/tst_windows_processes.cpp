#include "enginetest.h"

#include <QCoreApplication>
#include <QProcess>

using namespace EngineTesting;

/// The processes of the engine end while the program goes on.
class WindowsProcessesTest : public EngineTest
{
    Q_OBJECT

private slots:
    void lostRendererIsReported();
    void lostEngineIsReported();
};

namespace {

// Ends processes of the engine that this program started, and nothing else.
bool endProcesses(const QString &which)
{
    const QString script = QStringLiteral(
        "$all = Get-CimInstance Win32_Process -Filter \"Name='msedgewebview2.exe'\"; "
        "$engine = $all | Where-Object ParentProcessId -eq %1; "
        "$renderers = $all | Where-Object { $_.ParentProcessId -in $engine.ProcessId -and $_.CommandLine -match '--type=renderer' }; "
        "if (!%2) { exit 1 }; "
        "Stop-Process -Force -Id %2.ProcessId").arg(QCoreApplication::applicationPid()).arg(which);
    return QProcess::execute(QStringLiteral("powershell"), {QStringLiteral("-NoProfile"), QStringLiteral("-Command"), script}) == 0;
}

class Shown
{
public:
    Shown()
    {
        attachToWindow(backend, window);
        server.setPage("/", "<title>First</title>");
        ready = loadUrl(backend, server.url("/"));
    }

    QQuickWindow window;
    MobileWebViewBackend backend;
    PageServer server;
    QSignalSpy gone{&backend, &MobileWebViewBackend::renderProcessGone};
    bool ready = false;
};

} // namespace

void WindowsProcessesTest::lostRendererIsReported()
{
    Shown view;
    QVERIFY(view.ready);
    QVERIFY(endProcesses(QStringLiteral("$renderers")));
    QTRY_COMPARE_WITH_TIMEOUT(view.gone.size(), 1, kTimeoutMs);
    QCOMPARE(view.gone.at(0), QVariantList({true, false}));
    QVERIFY(!view.backend.loading());

    // A script gets an answer without a page too.
    QSignalSpy results(&view.backend, &MobileWebViewBackend::javaScriptResult);
    view.backend.runJavaScript(QStringLiteral("1"));
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 1, kTimeoutMs);
    QVERIFY(!results.at(0).at(1).toString().isEmpty());

    QVERIFY(load(view.backend, [&]() { view.backend.reload(); }));
    QCOMPARE(runJs(view.backend, QStringLiteral("document.title")), QStringLiteral("First"));
    QCOMPARE(view.gone.size(), 1);
}

void WindowsProcessesTest::lostEngineIsReported()
{
    Shown view;
    QVERIFY(view.ready);
    QVERIFY(endProcesses(QStringLiteral("$engine")));
    QTRY_COMPARE_WITH_TIMEOUT(view.gone.size(), 1, kTimeoutMs);
    QCOMPARE(view.gone.at(0), QVariantList({true, false}));
    QVERIFY(!view.backend.loading());

    QVERIFY(load(view.backend, [&]() { view.backend.reload(); }));
    QCOMPARE(runJs(view.backend, QStringLiteral("document.title")), QStringLiteral("First"));
    QCOMPARE(view.gone.size(), 1);
}

QTEST_MAIN(WindowsProcessesTest)
#include "tst_windows_processes.moc"
