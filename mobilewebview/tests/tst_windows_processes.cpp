#include "enginetest.h"

#include "MobileWebView/mobilewebviewdownload.h"

#include <QCoreApplication>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>

using namespace EngineTesting;

/// The processes of the engine end while the program goes on.
class WindowsProcessesTest : public EngineTest
{
    Q_OBJECT

private slots:
    void lostRendererIsReported();
    void lostEngineIsReported();
    void lostEngineEndsTheDownloads();
    void lostEngineClearsNothing();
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

void WindowsProcessesTest::lostEngineEndsTheDownloads()
{
    Shown view;
    QVERIFY(view.ready);
    // Gives a part of a file and keeps the connection.
    QTcpServer site;
    connect(&site, &QTcpServer::newConnection, &site, [&site]() {
        QTcpSocket *socket = site.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [socket]() {
            socket->readAll();
            socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\n"
                          "Content-Length: 1000000\r\n\r\n" + QByteArray(200000, 'x'));
        });
    });
    QVERIFY(site.listen(QHostAddress::LocalHost));

    QTemporaryDir dir;
    QList<QPointer<MobileWebViewDownload>> downloads;
    QList<MobileWebViewDownload::State> ends;
    connect(&view.backend, &MobileWebViewBackend::downloadRequested, &view.backend, [&](MobileWebViewDownload *download) {
        downloads.append(download);
        connect(download, &MobileWebViewDownload::finished, &view.backend, [&ends, download]() { ends.append(download->state()); });
    });
    for (int i = 0; i < 3; ++i) {
        view.backend.downloadUrl(QUrl(QStringLiteral("http://127.0.0.1:%1/%2.bin").arg(site.serverPort()).arg(i)));
        QTRY_COMPARE_WITH_TIMEOUT(downloads.size(), i + 1, kTimeoutMs);
    }
    // One runs, one is paused, and one waits for the host.
    for (int i = 0; i < 2; ++i) {
        downloads.at(i)->accept(dir.filePath(QString::number(i)));
        QTRY_VERIFY_WITH_TIMEOUT(downloads.at(i)->receivedBytes() > 0, kTimeoutMs);
    }
    downloads.at(1)->pause();

    QVERIFY(endProcesses(QStringLiteral("$engine")));
    QTRY_COMPARE_WITH_TIMEOUT(view.gone.size(), 1, kTimeoutMs);
    QTRY_COMPARE(ends, QList<MobileWebViewDownload::State>(2, MobileWebViewDownload::State::Interrupted));

    // The view is up again for the third one.
    QVERIFY(load(view.backend, [&]() { view.backend.reload(); }));
    downloads.at(2)->accept(dir.filePath(QStringLiteral("2")));
    QTRY_VERIFY_WITH_TIMEOUT(downloads.at(2)->receivedBytes() > 0, kTimeoutMs);
}

void WindowsProcessesTest::lostEngineClearsNothing()
{
    Shown view;
    QVERIFY(view.ready);
    QVERIFY(endProcesses(QStringLiteral("$engine")));
    QTRY_COMPARE_WITH_TIMEOUT(view.gone.size(), 1, kTimeoutMs);

    // The host hears of the end, and the log says why nothing is gone.
    QSignalSpy completed(&view.backend, &MobileWebViewBackend::deleteAllCookiesCompleted);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("nothing to clear without a view")));
    view.backend.deleteAllCookies();
    QTRY_COMPARE_WITH_TIMEOUT(completed.size(), 1, kTimeoutMs);
}

QTEST_MAIN(WindowsProcessesTest)
#include "tst_windows_processes.moc"
