#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "enginetest.h"

#include "MobileWebView/mobilewebviewdownload.h"

#include <QCoreApplication>
#include <QProcess>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QStandardPaths>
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
    void nothingBreaksWhileTheEngineEnds();
    void lostPrivateViewTakesOnlyItsFolder();
    void viewsMayCloseAsSoonAsTheyComeUp_data();
    void viewsMayCloseAsSoonAsTheyComeUp();
};

namespace {

// Ends processes of the engine that this program started, and nothing else. One of
// them may end by itself meanwhile.
bool endProcesses(const QString &which)
{
    const QString script = QStringLiteral(
        "$all = Get-CimInstance Win32_Process -Filter \"Name='msedgewebview2.exe'\"; "
        "$engine = $all | Where-Object ParentProcessId -eq %1; "
        "$renderers = $all | Where-Object { $_.ParentProcessId -in $engine.ProcessId -and $_.CommandLine -match '--type=renderer' }; "
        "if (!%2) { exit 1 }; "
        "Stop-Process -Force -Id %2.ProcessId -ErrorAction SilentlyContinue; exit 0").arg(QCoreApplication::applicationPid()).arg(which);
    return QProcess::execute(QStringLiteral("powershell"), {QStringLiteral("-NoProfile"), QStringLiteral("-Command"), script}) == 0;
}

class Shown
{
public:
    explicit Shown(bool offTheRecord = false)
    {
        backend.setOffTheRecord(offTheRecord);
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

void WindowsProcessesTest::nothingBreaksWhileTheEngineEnds()
{
    Shown one;
    Shown two;
    QVERIFY(one.ready && two.ready);
    // The first one to hear of the end uses the other one, which is about to.
    const auto useAll = [](MobileWebViewBackend &backend) {
        backend.findText(QStringLiteral("text"));
        backend.stopFind();
        backend.clearSiteData();
        backend.clearProfileData();
        backend.runJavaScript(QStringLiteral("1"));
        backend.postMessageToJavaScript(QStringLiteral("{}"));
        backend.requestSnapshot();
        backend.setZoomFactor(backend.zoomFactor() + 1);
        backend.setHttpUserAgent(QStringLiteral("Host/1.0"));
        backend.setUserScripts({});
        backend.setVisible(false);
        backend.setVisible(true);
        backend.setWidth(backend.width() + 1);
        backend.goBack();
        backend.goForward();
        backend.goBackOrForward(-1);
        backend.clearHistory();
        backend.reload();
        backend.stop();
        backend.loadHtml(QStringLiteral("text"), QUrl(QStringLiteral("http://127.0.0.1/")));
        backend.downloadUrl(QUrl(QStringLiteral("http://127.0.0.1/file")));
    };
    connect(&one.backend, &MobileWebViewBackend::renderProcessGone, &one.backend, [&]() { useAll(two.backend); });
    connect(&two.backend, &MobileWebViewBackend::renderProcessGone, &two.backend, [&]() { useAll(one.backend); });

    QVERIFY(endProcesses(QStringLiteral("$engine")));
    QTRY_VERIFY_WITH_TIMEOUT(one.gone.size() == 1 && two.gone.size() == 1, kTimeoutMs);
    QTest::qWait(500);
    for (Shown *view : {&one, &two}) {
        view->backend.loadUrl(view->server.url("/"));
        QTRY_VERIFY_WITH_TIMEOUT(view->backend.loaded() && view->backend.title() == QLatin1String("First"), kTimeoutMs);
        QCOMPARE(runJs(view->backend, QStringLiteral("document.title")), QStringLiteral("First"));
    }
}

void WindowsProcessesTest::lostPrivateViewTakesOnlyItsFolder()
{
    QTemporaryDir here;
    QFile kept(here.filePath(QStringLiteral("kept")));
    QVERIFY(kept.open(QIODevice::WriteOnly));
    kept.close();
    const auto back = qScopeGuard([before = QDir::currentPath()]() { QDir::setCurrent(before); });
    QVERIFY(QDir::setCurrent(here.path()));
    {
        Shown view(true);
        QVERIFY(view.ready);
        QVERIFY(endProcesses(QStringLiteral("$engine")));
        QTRY_COMPARE_WITH_TIMEOUT(view.gone.size(), 1, kTimeoutMs);
        QVERIFY(load(view.backend, [&]() { view.backend.reload(); }));
    }

    // The folders go once the engine has ended.
    const QDir engine(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                      + QStringLiteral("/WebView2/EBWebView"));
    const auto left = [&engine]() { return engine.entryList({QStringLiteral("WV2Profile_otr-*")}, QDir::Dirs); };
    QTRY_VERIFY_WITH_TIMEOUT(!engine.exists(QStringLiteral("lockfile")), kTimeoutMs);
    QTRY_COMPARE(left(), QStringList());
    QVERIFY(kept.exists());
}

void WindowsProcessesTest::viewsMayCloseAsSoonAsTheyComeUp_data()
{
    QTest::addColumn<bool>("taken");
    QTest::addColumn<QByteArray>("page");
    QTest::newRow("before the host has it") << false << QByteArray();
    QTest::newRow("before its first load") << true << QByteArray();
    QTest::newRow("before its page comes") << true << QByteArray("/late");
    QTest::newRow("after its page") << true << QByteArray("/");
}

void WindowsProcessesTest::viewsMayCloseAsSoonAsTheyComeUp()
{
    QFETCH(bool, taken);
    QFETCH(QByteArray, page);
    Shown other;
    QVERIFY(other.ready);
    other.server.hold("/late");
    QQuickWindow window;
    for (int i = 0; i < 12; ++i) {
        {
            MobileWebViewBackend dropped;
            dropped.setStorageName(QStringLiteral("dropped"));
            attachToWindow(dropped, window);
            if (taken)
                QTRY_VERIFY_WITH_TIMEOUT(GetWindow(HWND(window.winId()), GW_CHILD), kTimeoutMs);
            if (page == "/late") {
                dropped.loadUrl(other.server.url(page));
                QTRY_COMPARE_WITH_TIMEOUT(other.server.requestCount(page), i + 1, kTimeoutMs);
            } else if (!page.isEmpty()) {
                QVERIFY(loadUrl(dropped, other.server.url(page)));
            }
        }
        MobileWebViewBackend next;
        next.setOffTheRecord(true);
        attachToWindow(next, window);
        QVERIFY2(loadUrl(next, other.server.url("/")), qPrintable(QStringLiteral("round %1").arg(i)));
    }
    QTest::qWait(3000);
    QCOMPARE(other.gone.size(), 0);
}

QTEST_MAIN(WindowsProcessesTest)
#include "tst_windows_processes.moc"
