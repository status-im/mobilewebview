#include "enginetest.h"

#include "MobileWebView/mobilewebviewdownload.h"

#include <QFile>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>

using namespace EngineTesting;
using State = MobileWebViewDownload::State;

namespace {

// Gives a file in small steps, whole or from where a range starts, and can break
// off in the middle. Every transfer has bytes of its own, which its ETag names.
class SlowFile : public QTcpServer
{
public:
    // Once: what goes on after a break gets the rest. WhenTold: a transfer stops
    // before its end, each at a byte of its own, and waits for breakOff().
    enum Break { Never, Once, Always, WhenTold };

    explicit SlowFile(int size)
        : size(size)
    {
        for (int i = 0; i < size + 26; ++i)
            m_bytes.append(char('a' + i % 26));
        connect(this, &QTcpServer::newConnection, this, &SlowFile::serve);
        if (!listen(QHostAddress::LocalHost))
            qFatal("SlowFile: %s", qPrintable(errorString()));
    }

    QUrl url() const { return QUrl(QStringLiteral("http://127.0.0.1:%1/slow.bin").arg(serverPort())); }
    void cutConnections()
    {
        const auto sockets = findChildren<QTcpSocket *>();
        for (QTcpSocket *socket : sockets)
            socket->abort();
    }
    void breakOff(int transfer)
    {
        if (QTcpSocket *socket = stopped.take(transfer))
            socket->abort();
    }

    QByteArray content(int transfer = 1) const { return m_bytes.mid(transfer % 26, size); }

    const int size;
    Break breaks = Never;
    int broken = 0;
    int requests = 0;
    int transfers = 0; // running now
    QHash<int, QPointer<QTcpSocket>> stopped; // by number, the first one is 1
    int stopOf(int transfer) const { return (size / (transfer + 1) / kPart + 1) * kPart; }
    bool held = false; // what goes on after a break sends a part and waits

private:
    static constexpr int kPart = 32 * 1024;

    void serve()
    {
        while (QTcpSocket *socket = nextPendingConnection()) {
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
                const QByteArray request = socket->readAll().toLower();
                if (request.startsWith("get "))
                    answer(socket, request);
            });
        }
    }

    void answer(QTcpSocket *socket, const QByteArray &request)
    {
        const qsizetype range = request.indexOf("\r\nrange: bytes=");
        const int first = range < 0 ? 0 : request.mid(range + 15).split('-').value(0).toInt();
        const qsizetype tag = request.indexOf("\r\nif-range: \"");
        const int transfer = tag >= 0 ? request.mid(tag + 13).split('"').value(0).toInt() : range < 0 ? ++m_whole : m_whole;
        const QByteArray last = QByteArray::number(size - 1);
        socket->write((range < 0 ? QByteArray("HTTP/1.1 200 OK\r\n")
                                 : "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + QByteArray::number(first)
                                       + '-' + last + '/' + QByteArray::number(size) + "\r\n")
                      + "Connection: close\r\nContent-Type: application/octet-stream\r\n"
                        "Accept-Ranges: bytes\r\nCache-Control: no-store\r\n"
                        "Last-Modified: Wed, 21 Oct 2015 07:28:00 GMT\r\nETag: \"" + QByteArray::number(transfer)
                      + "\"\r\nContent-Length: " + QByteArray::number(size - first) + "\r\n\r\n");

        ++requests;
        ++transfers;
        connect(socket, &QTcpSocket::disconnected, this, [this]() { --transfers; });
        auto *step = new QTimer(socket);
        const auto sent = std::make_shared<int>(first);
        const bool willBreak = breaks == Always || (breaks == Once && first == 0);
        const bool willStop = breaks == WhenTold && first == 0;
        connect(step, &QTimer::timeout, socket, [this, socket, step, first, sent, transfer, willBreak, willStop, bytes = content(transfer)]() {
            if (held && first > 0 && *sent > first)
                return;
            if (willStop && *sent == stopOf(transfer)) {
                step->stop();
                stopped.insert(transfer, socket);
                return;
            }
            if (willBreak && *sent > size / 2) {
                ++broken;
                step->stop();
                socket->abort();
                return;
            }
            const QByteArray part = bytes.mid(*sent, kPart);
            *sent += int(part.size());
            socket->write(part);
            if (*sent == size) {
                step->stop();
                socket->disconnectFromHost();
            }
        });
        step->start(20);
    }

    QByteArray m_bytes;
    int m_whole = 0; // requests
};

// A view that shows a page of a site, and the download it asked the host for.
class Browser
{
public:
    explicit Browser(bool offTheRecord = false)
    {
        backend.setOffTheRecord(offTheRecord);
        attachToWindow(backend, window);
        site.setPage("/page", "<a id=save href='/file'>save</a>");
        QObject::connect(&backend, &MobileWebViewBackend::downloadRequested, &backend,
                         [this](MobileWebViewDownload *requested, const QString &requestToken) {
            ++requests;
            download = requested;
            token = requestToken;
            QObject::connect(requested, &MobileWebViewDownload::finished, &backend, [this, requested]() {
                end = requested->state();
                ends.append(end);
                received = requested->receivedBytes();
                error = requested->errorString();
            });
        });
    }

    bool showPage() { return loadUrl(backend, site.url("/page")); }
    void clickSave() { runJs(backend, QStringLiteral("document.getElementById('save').click(); 'clicked'")); }
    void startDownload(const QUrl &url, bool byPage)
    {
        if (byPage)
            backend.runJavaScript(QStringLiteral("location.href = '%1'").arg(url.toString()));
        else
            backend.downloadUrl(url);
    }
    QString path(const QString &name) const { return dir.filePath(name); }

    QTemporaryDir dir;
    PageServer site;
    QQuickWindow window;
    MobileWebViewBackend backend;
    QPointer<MobileWebViewDownload> download;
    QString token;
    int requests = 0;
    State end = State::Requested;
    QList<State> ends;
    qint64 received = 0;
    QString error;
};

QByteArray contentOf(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("no file");
}

} // namespace

// What a page or the host saves over the network.
class DownloadsTest : public EngineTest
{
    Q_OBJECT

private slots:
    void attachmentIsSavedWhereTheHostSays();
    void unrenderableTypeIsSaved();
    void cancelEndsTheTransfer();
    void cancelledDownloadLeavesNoFile();
    void refusedDownloadEnds();
    void addressIsSavedOnRequest_data();
    void addressIsSavedOnRequest();
    void addressIsSavedPastAServiceWorker();
    void errorOfTheServerIsNoFile();
    void pausedDownloadGoesOn_data();
    void pausedDownloadGoesOn();
    void brokenTransferIsInterrupted_data();
    void brokenTransferIsInterrupted();
    void transferThatBreaksOnceEnds_data();
    void transferThatBreaksOnceEnds();
    void transferMayBreakBeforeTheHostAnswers();
    void brokenTransfersOfOneAddressStayApart_data();
    void brokenTransfersOfOneAddressStayApart();
    void runningDownloadEndsWithTheView();
    void everyDownloadOfAScriptIsAsked();
    void everyNewDownloadEnds();
};

void DownloadsTest::attachmentIsSavedWhereTheHostSays()
{
    Browser browser;
    browser.site.setPage("/file", "the report",
                         "Content-Type: text/plain\r\nContent-Disposition: attachment; filename=\"report 1.txt\"\r\n");
    QVERIFY(browser.showPage());

    browser.clickSave();
    QTRY_VERIFY_WITH_TIMEOUT(browser.download, kTimeoutMs);
    QCOMPARE(browser.download->url(), browser.site.url("/file"));
    QCOMPARE(browser.download->suggestedFileName(), QStringLiteral("report 1.txt"));
    QCOMPARE(browser.download->mimeType(), QStringLiteral("text/plain"));
    QCOMPARE(browser.download->totalBytes(), 10);
    QCOMPARE(browser.token, QString());

    // The host may take its time.
    QTest::qWait(300);
    QCOMPARE(browser.download->state(), State::Requested);
    browser.download->accept(browser.path(QStringLiteral("chosen name.txt")));
    QTRY_COMPARE_WITH_TIMEOUT(browser.end, State::Completed, kTimeoutMs);
    QCOMPARE(contentOf(browser.path(QStringLiteral("chosen name.txt"))), QByteArray("the report"));
    QCOMPARE(browser.received, 10);

    // The view keeps its page.
    QCOMPARE(browser.requests, 1);
    QTRY_VERIFY(!browser.backend.loading());
    QCOMPARE(browser.backend.url(), browser.site.url("/page"));
    QCOMPARE(runJs(browser.backend, QStringLiteral("document.body.innerText")), QStringLiteral("save"));
}

void DownloadsTest::unrenderableTypeIsSaved()
{
    Browser browser;
    browser.site.setPage("/file", "odd bytes", "Content-Type: application/x-odd\r\n");
    QVERIFY(browser.showPage());

    browser.clickSave();
    QTRY_VERIFY_WITH_TIMEOUT(browser.download, kTimeoutMs);
    browser.download->accept(browser.path(QStringLiteral("odd")));
    QTRY_COMPARE_WITH_TIMEOUT(browser.end, State::Completed, kTimeoutMs);
    QCOMPARE(contentOf(browser.path(QStringLiteral("odd"))), QByteArray("odd bytes"));
}

void DownloadsTest::cancelEndsTheTransfer()
{
    Browser browser;
    SlowFile slow(64 * 1024 * 1024);
    QVERIFY(browser.showPage());

    browser.backend.downloadUrl(slow.url());
    QTRY_VERIFY_WITH_TIMEOUT(browser.download, kTimeoutMs);
    browser.download->accept(browser.path(QStringLiteral("cancelled.bin")));
    QTRY_VERIFY_WITH_TIMEOUT(browser.download->receivedBytes() > 0, kTimeoutMs);
    QCOMPARE(slow.transfers, 1);

    browser.download->cancel();
    QCOMPARE(browser.end, State::Cancelled);
    QTRY_COMPARE(slow.transfers, 0);
}

void DownloadsTest::cancelledDownloadLeavesNoFile()
{
    Browser browser;
    SlowFile slow(4 * 1024 * 1024);
    QVERIFY(browser.showPage());

    browser.backend.downloadUrl(slow.url());
    QTRY_VERIFY_WITH_TIMEOUT(browser.download, kTimeoutMs);
    const QString path = browser.path(QStringLiteral("cancelled.bin"));
    browser.download->accept(path);
    QTRY_VERIFY_WITH_TIMEOUT(browser.download->receivedBytes() > 0, kTimeoutMs);

    browser.download->cancel();
    QCOMPARE(browser.end, State::Cancelled);
    QTRY_VERIFY(!QFile::exists(path));
    QTRY_COMPARE(QDir(browser.dir.path()).entryList(QDir::Files), QStringList());
}

void DownloadsTest::refusedDownloadEnds()
{
    Browser browser;
    SlowFile slow(64 * 1024 * 1024);
    QVERIFY(browser.showPage());
    browser.startDownload(slow.url(), true);
    QTRY_VERIFY_WITH_TIMEOUT(browser.download, kTimeoutMs);
    QCOMPARE(browser.download->state(), State::Requested);

    browser.download->cancel();
    QCOMPARE(browser.end, State::Cancelled);
    QTRY_COMPARE_WITH_TIMEOUT(slow.transfers, 0, kTimeoutMs);
    QCOMPARE(browser.requests, 1);
}

void DownloadsTest::addressIsSavedOnRequest_data()
{
    QTest::addColumn<bool>("offTheRecord");
    QTest::addColumn<QByteArray>("headers");
    QTest::newRow("standard") << false << QByteArray();
    QTest::newRow("private") << true << QByteArray();
    QTest::newRow("meant to be shown") << false << QByteArray("content-disposition: inline\r\n");
}

void DownloadsTest::addressIsSavedOnRequest()
{
    // With the user's cookies, and saved even though the view could show it.
    QFETCH(bool, offTheRecord);
    QFETCH(QByteArray, headers);
    Browser browser(offTheRecord);
    browser.site.setPage("/page", "hello", "Set-Cookie: session=1; HttpOnly; Max-Age=3600\r\n");
    browser.site.setPage("/file", "<p>a page</p>", headers);
    browser.backend.setHttpUserAgent(QStringLiteral("Host/1.0"));
    QVERIFY(browser.showPage());

    browser.backend.downloadUrl(browser.site.url("/file"), QStringLiteral("name.html"), QStringLiteral("token"));
    QTRY_VERIFY_WITH_TIMEOUT(browser.download, kTimeoutMs);
    QCOMPARE(browser.token, QStringLiteral("token"));
    QCOMPARE(browser.download->suggestedFileName(), QStringLiteral("name.html"));
    browser.download->accept(browser.path(QStringLiteral("name.html")));
    QTRY_COMPARE_WITH_TIMEOUT(browser.end, State::Completed, kTimeoutMs);
    QCOMPARE(contentOf(browser.path(QStringLiteral("name.html"))), QByteArray("<p>a page</p>"));

    QCOMPARE(browser.site.lastHeader("/file", "cookie"), QByteArray("session=1"));
    QCOMPARE(browser.site.lastHeader("/file", "user-agent"), QByteArray("Host/1.0"));
    QCOMPARE(browser.requests, 1);
    QCOMPARE(browser.backend.url(), browser.site.url("/page"));
}

void DownloadsTest::addressIsSavedPastAServiceWorker()
{
    Browser browser(true);
    browser.site.setPage("/worker.js", "addEventListener('fetch', e => e.respondWith(fetch(e.request)))",
                         "Content-Type: text/javascript\r\n");
    browser.site.setPage("/page", "<script>navigator.serviceWorker.register('/worker.js')"
                                  ".then(() => navigator.serviceWorker.ready).then(() => document.title = 'ready')</script>");
    browser.site.setPage("/file", "<p>a page</p>");
    QVERIFY(browser.showPage());
    if (runJs(browser.backend, QStringLiteral("String('serviceWorker' in navigator)")) != QLatin1String("true"))
        QSKIP("This engine has no service workers");
    QTRY_COMPARE_WITH_TIMEOUT(browser.backend.title(), QStringLiteral("ready"), kTimeoutMs);

    browser.backend.downloadUrl(browser.site.url("/file"));
    QTRY_VERIFY_WITH_TIMEOUT(browser.download, kTimeoutMs);
    browser.download->accept(browser.path(QStringLiteral("file")));
    QTRY_VERIFY_WITH_TIMEOUT(browser.end != State::Requested, kTimeoutMs);
    QVERIFY2(browser.end == State::Completed, qPrintable(browser.error));
    QCOMPARE(contentOf(browser.path(QStringLiteral("file"))), QByteArray("<p>a page</p>"));
}

void DownloadsTest::errorOfTheServerIsNoFile()
{
    Browser browser;
    browser.site.setPage("/gone", "not here", QByteArray(), "404 Not Found");
    QVERIFY(browser.showPage());
    browser.backend.downloadUrl(browser.site.url("/gone"));
    QTRY_VERIFY_WITH_TIMEOUT(browser.download, kTimeoutMs);
    browser.download->accept(browser.path(QStringLiteral("gone.html")));

    QTRY_COMPARE_WITH_TIMEOUT(browser.end, State::Interrupted, kTimeoutMs);
    QVERIFY2(browser.error.contains(QLatin1String("404")), qPrintable(browser.error));
    QVERIFY(!QFile::exists(browser.path(QStringLiteral("gone.html"))));
}

static void addWhoStarts()
{
    QTest::addColumn<bool>("byPage");
    QTest::newRow("page") << true;
    QTest::newRow("host") << false;
}

void DownloadsTest::pausedDownloadGoesOn_data()
{
    QTest::addColumn<bool>("byPage");
    QTest::addColumn<bool>("serverLeaves"); // as it does after a long pause
    QTest::newRow("page") << true << false;
    QTest::newRow("host") << false << false;
    QTest::newRow("page, the server leaves") << true << true;
    QTest::newRow("host, the server leaves") << false << true;
}

void DownloadsTest::pausedDownloadGoesOn()
{
    QFETCH(bool, byPage);
    QFETCH(bool, serverLeaves);
    Browser browser;
    SlowFile slow(2 * 1024 * 1024);
    QVERIFY(browser.showPage());
    browser.startDownload(slow.url(), byPage);
    QTRY_VERIFY_WITH_TIMEOUT(browser.download, kTimeoutMs);
    const QString path = browser.path(QStringLiteral("paused.bin"));
    browser.download->accept(path);
    QTRY_VERIFY_WITH_TIMEOUT(browser.download->receivedBytes() > 0, kTimeoutMs);
    QCOMPARE(browser.download->totalBytes(), qint64(slow.size));

    browser.download->pause();
    QVERIFY(browser.download->isPaused());
    QTest::qWait(3000); // the server is done long before
    QCOMPARE(browser.end, State::Requested);
    QVERIFY(browser.download->isPaused());
    const qint64 received = browser.download->receivedBytes();
    if (serverLeaves)
        slow.cutConnections();
    QTest::qWait(300);
    QCOMPARE(browser.download->receivedBytes(), received);

    browser.download->resume();
    QTRY_COMPARE_WITH_TIMEOUT(browser.end, State::Completed, 2 * kTimeoutMs);
    QVERIFY(contentOf(path) == slow.content());
    QCOMPARE(browser.requests, 1);
}

void DownloadsTest::brokenTransferIsInterrupted_data()
{
    addWhoStarts();
}

void DownloadsTest::brokenTransferIsInterrupted()
{
    QFETCH(bool, byPage);
    Browser browser;
    SlowFile slow(1024 * 1024);
    slow.breaks = SlowFile::Always;
    QVERIFY(browser.showPage());
    browser.startDownload(slow.url(), byPage);
    QTRY_VERIFY_WITH_TIMEOUT(browser.download, kTimeoutMs);
    browser.download->accept(browser.path(QStringLiteral("broken.bin")));

    QTRY_COMPARE_WITH_TIMEOUT(browser.end, State::Interrupted, kTimeoutMs);
    QVERIFY(!browser.error.isEmpty());
    QTest::qWait(500);
    QCOMPARE(browser.requests, 1);
}

void DownloadsTest::transferThatBreaksOnceEnds_data()
{
    addWhoStarts();
}

void DownloadsTest::transferThatBreaksOnceEnds()
{
    QFETCH(bool, byPage);
    Browser browser;
    SlowFile slow(1024 * 1024);
    slow.breaks = SlowFile::Once;
    QVERIFY(browser.showPage());
    browser.startDownload(slow.url(), byPage);
    QTRY_VERIFY_WITH_TIMEOUT(browser.download, kTimeoutMs);
    const QString path = browser.path(QStringLiteral("broken once.bin"));
    browser.download->accept(path);

    // An engine that asks for the rest of the file completes it.
    QTRY_VERIFY_WITH_TIMEOUT(browser.end != State::Requested, kTimeoutMs);
#ifdef Q_OS_WIN
    QVERIFY(slow.requests > 1);
#endif
    QCOMPARE(browser.end, slow.requests > 1 ? State::Completed : State::Interrupted);
    if (browser.end == State::Completed)
        QVERIFY(contentOf(path) == slow.content());
    QTest::qWait(500);
    QCOMPARE(browser.requests, 1);
}

void DownloadsTest::transferMayBreakBeforeTheHostAnswers()
{
    Browser browser;
    SlowFile slow(1024 * 1024);
    slow.breaks = SlowFile::Once;
    QVERIFY(browser.showPage());
    browser.startDownload(slow.url(), true);
    QTRY_VERIFY_WITH_TIMEOUT(browser.download, kTimeoutMs);
    QTRY_COMPARE_WITH_TIMEOUT(slow.broken, 1, kTimeoutMs);
    QTest::qWait(1000);
    const QString path = browser.path(QStringLiteral("late answer.bin"));
    if (browser.end == State::Requested)
        browser.download->accept(path);

    QTRY_VERIFY_WITH_TIMEOUT(browser.end != State::Requested, kTimeoutMs);
    QCOMPARE(browser.end, slow.requests > 1 ? State::Completed : State::Interrupted);
    if (browser.end == State::Completed)
        QVERIFY(contentOf(path) == slow.content());
    QCOMPARE(browser.requests, 1);
}

void DownloadsTest::brokenTransfersOfOneAddressStayApart_data()
{
    QTest::addColumn<bool>("oneGoesOn");
    QTest::newRow("at once") << false;
    QTest::newRow("one goes on already") << true;
}

void DownloadsTest::brokenTransfersOfOneAddressStayApart()
{
    QFETCH(bool, oneGoesOn);
    Browser browser;
    SlowFile slow(1024 * 1024);
    slow.breaks = SlowFile::WhenTold;
    slow.held = true;
    QVERIFY(browser.showPage());
    const QStringList paths{browser.path(QStringLiteral("first.bin")), browser.path(QStringLiteral("second.bin"))};
    QList<QPointer<MobileWebViewDownload>> downloads;
    for (qsizetype i = 0; i < paths.size(); ++i) {
        browser.startDownload(slow.url(), true);
        QTRY_COMPARE_WITH_TIMEOUT(browser.requests, i + 1, kTimeoutMs);
        browser.download->accept(paths.at(i));
        downloads.append(browser.download);
    }
    QTRY_COMPARE_WITH_TIMEOUT(slow.stopped.size(), 2, kTimeoutMs);

    const auto endedOrGoesOn = [&](int transfer) {
        const MobileWebViewDownload *download = downloads.at(transfer - 1);
        return !download || download->state() == State::Interrupted
            || download->receivedBytes() > slow.stopOf(transfer);
    };
    slow.breakOff(oneGoesOn ? 1 : 2);
    if (oneGoesOn)
        QTRY_VERIFY_WITH_TIMEOUT(endedOrGoesOn(1), kTimeoutMs);
    slow.breakOff(oneGoesOn ? 2 : 1);
    // WebView2 forgets one now and then, or both, when they go on at once.
    QTRY_VERIFY_WITH_TIMEOUT(endedOrGoesOn(1) && endedOrGoesOn(2), 2 * kTimeoutMs);
    slow.held = false;

    QTRY_COMPARE_WITH_TIMEOUT(browser.ends.size(), 2, kTimeoutMs);
    const State end = slow.requests > 2 ? State::Completed : State::Interrupted;
    qWarning("ENDS %s: completed %d, requests %d%s", oneGoesOn ? "apart" : "at once", int(browser.ends.count(State::Completed)), int(slow.requests),
             slow.requests > 2 && !browser.ends.contains(State::Completed) ? " WEIRD" : "");
    if (oneGoesOn)
        QCOMPARE(browser.ends.count(end), 2);
    if (end == State::Completed) {
        qsizetype files = 0;
        for (int transfer : {1, 2}) {
            const QByteArray content = contentOf(paths.at(transfer - 1));
            if (content == "no file")
                continue;
            QVERIFY(content == slow.content(transfer));
            ++files;
        }
        QCOMPARE(files, browser.ends.count(State::Completed));
    }
    QCOMPARE(browser.requests, 2);
}

void DownloadsTest::runningDownloadEndsWithTheView()
{
    SlowFile slow(64 * 1024 * 1024);
    State end = State::Requested;
    QTemporaryDir dir;
    {
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        QPointer<MobileWebViewDownload> download;
        connect(&backend, &MobileWebViewBackend::downloadRequested, &backend, [&](MobileWebViewDownload *requested) {
            download = requested;
            connect(requested, &MobileWebViewDownload::finished, this, [&end, requested]() { end = requested->state(); });
            requested->accept(dir.filePath(QStringLiteral("file.bin")));
        });
        backend.downloadUrl(slow.url());
        QTRY_VERIFY_WITH_TIMEOUT(download && download->receivedBytes() > 0, kTimeoutMs);
    }
    QCOMPARE(end, State::Cancelled);
    QTRY_COMPARE(slow.transfers, 0);
}

void DownloadsTest::everyDownloadOfAScriptIsAsked()
{
    Browser browser;
    browser.site.setPage("/next", QByteArray());
    browser.site.setPage("/page",
        "<script>let last = '';"
        "setInterval(() => fetch('/next', {cache: 'no-store'}).then(answer => answer.text())"
        ".then(path => { if (path !== last) location.href = last = path }).catch(() => {}), 100)</script>");
    QVERIFY(browser.showPage());

    // The page goes on by itself, so no click allows the later ones.
    int asked = 0;
    for (const char *path : {"/one", "/two", "/three"}) {
        browser.site.setPage(path, "content", "Content-Disposition: attachment\r\n");
        browser.site.setPage("/next", path);
        ++asked;
        QTRY_COMPARE_WITH_TIMEOUT(browser.requests, asked, kTimeoutMs);
    }
}

// Only for the trials: a file starts within milliseconds of the break of another one.
void DownloadsTest::everyNewDownloadEnds()
{
    if (!qEnvironmentVariableIsSet("MWV_TRACE"))
        QSKIP("Only for the repeats");
    Browser browser;
    QVERIFY(browser.showPage());
    int mixed = 0, silent = 0, lost = 0, forgotten = 0;
    for (int round = 0; round < 24; ++round) {
        SlowFile slow(256 * 1024);
        slow.breaks = SlowFile::WhenTold;
        const int before = browser.requests;
        browser.startDownload(slow.url(), true);
        QTRY_COMPARE_WITH_TIMEOUT(browser.requests, before + 1, kTimeoutMs);
        QPointer<MobileWebViewDownload> first = browser.download;
        State firstEnd = State::Requested;
        connect(first, &MobileWebViewDownload::finished, this, [&firstEnd, first]() { firstEnd = first->state(); });
        first->accept(browser.path(QStringLiteral("%1 first").arg(round)));
        QTRY_COMPARE_WITH_TIMEOUT(slow.stopped.size(), 1, kTimeoutMs);
        slow.breaks = SlowFile::Never;

        browser.startDownload(slow.url(), true);
        QElapsedTimer asked;
        asked.start();
        while (slow.requests < 2 && asked.elapsed() < 5000)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
        QTimer::singleShot(round % 12 * 3, Qt::PreciseTimer, &slow, [&slow]() { slow.breakOff(1); });
        QTRY_COMPARE_WITH_TIMEOUT(browser.requests, before + 2, kTimeoutMs);
        QPointer<MobileWebViewDownload> second = browser.download;
        State end = second ? State::Requested : State::Interrupted; // it may be over already
        if (second)
            connect(second, &MobileWebViewDownload::finished, this, [&end, second]() { end = second->state(); });
        if (second && second->state() == State::Requested)
            second->accept(browser.path(QStringLiteral("%1 second").arg(round)));
        QElapsedTimer waited;
        waited.start();
        while (end == State::Requested && waited.elapsed() < 4000)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        mixed += end != State::Completed;
        silent += end == State::Requested;
        while (firstEnd == State::Requested && waited.elapsed() < 45000)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        lost += waited.elapsed() > 10000;
        forgotten += firstEnd == State::Requested;
        if (first)
            first->cancel();
        if (second)
            second->cancel();
        QTest::qWait(50);
    }
    qWarning("MIXED %d of 24 rounds, silent %d; the other one was lost %d times, and without an end %d", mixed, silent, lost, forgotten);
    QCOMPARE(silent, 0);
    QCOMPARE(forgotten, 0);
}

QTEST_MAIN(DownloadsTest)
#include "tst_downloads.moc"
