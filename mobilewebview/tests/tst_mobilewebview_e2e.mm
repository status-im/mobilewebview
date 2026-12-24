#include <QtTest/QtTest>

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QVariantMap>

#include "MobileWebView/mobilewebviewbackend.h"
#include "MobileWebView/mobilewebviewdownload.h"

#if defined(Q_OS_MACOS) || defined(Q_OS_IOS)

struct ReceivedPayload
{
    QString message;
    QString origin;
    bool isMainFrame = false;
    QString invokeKey;
    QString kind;
    QString echo;
};

static bool tryParseEnvelope(const QList<QVariant> &args, ReceivedPayload &parsed)
{
    if (args.size() != 3) {
        return false;
    }

    parsed.message = args[0].toString();
    parsed.origin = args[1].toString();
    parsed.isMainFrame = args[2].toBool();

    const QJsonDocument envelopeDoc = QJsonDocument::fromJson(parsed.message.toUtf8());
    if (!envelopeDoc.isObject()) {
        return false;
    }
    const QJsonObject envelope = envelopeDoc.object();
    parsed.invokeKey = envelope.value(QStringLiteral("invokeKey")).toString();

    const QString dataString = envelope.value(QStringLiteral("data")).toString();
    const QJsonDocument dataDoc = QJsonDocument::fromJson(dataString.toUtf8());
    if (!dataDoc.isObject()) {
        return false;
    }
    const QJsonObject data = dataDoc.object();
    parsed.kind = data.value(QStringLiteral("kind")).toString();
    parsed.echo = data.value(QStringLiteral("echo")).toString();
    return true;
}

static bool waitForKind(QSignalSpy &spy, const QString &kind, ReceivedPayload &parsed, int timeoutMs = 10000)
{
    const auto parseAvailable = [&]() -> bool {
        while (!spy.isEmpty()) {
            const QList<QVariant> args = spy.takeFirst();
            ReceivedPayload candidate;
            if (tryParseEnvelope(args, candidate) && candidate.kind == kind) {
                parsed = candidate;
                return true;
            }
        }
        return false;
    };

    if (parseAvailable()) {
        return true;
    }

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        const int remaining = timeoutMs - int(timer.elapsed());
        if (!spy.wait(qMin(remaining, 500))) {
            continue;
        }
        if (parseAvailable()) {
            return true;
        }
    }

    return false;
}

// Serves one page on a free local port, so every server is an origin of its own.
// The page keeps calling the bridge, numbers its calls, and shows what it was sent.
// At /unfinished it waits for an image that never comes, so it never finishes loading;
// at /unfinished/silent it does not call either.
class OriginServer : public QTcpServer
{
public:
    OriginServer()
    {
        connect(this, &QTcpServer::newConnection, this, [this]() {
            while (QTcpSocket *socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [socket]() {
                    const QByteArray request = socket->readAll();
                    if (request.startsWith("GET /never"))
                        return;
                    QByteArray page =
                        "<!doctype html><body><script>"
                        "let calls = 0; const shown = document.documentElement.dataset;"
                        "const call = () => { qt.webChannelTransport.send(String(++calls)); shown.calls = calls; };"
                        "qt.webChannelTransport.onmessage = event => shown.got = event.data;"
                        "if (!location.pathname.endsWith('/silent')) { call(); setInterval(call, 20); }"
                        "</script>";
                    if (request.startsWith("GET /unfinished"))
                        page += "<img src='/never'>";
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\n"
                                  "Content-Length: " + QByteArray::number(page.size()) + "\r\n\r\n" + page);
                    socket->disconnectFromHost();
                });
            }
        });
        listen(QHostAddress::LocalHost);
    }

    QString origin() const { return QStringLiteral("http://127.0.0.1:%1").arg(serverPort()); }
    QUrl url() const { return QUrl(origin() + QLatin1Char('/')); }
};

static void attachToWindow(MobileWebViewBackend &backend, QQuickWindow &window)
{
    window.setGeometry(0, 0, 480, 320);
    backend.setParentItem(window.contentItem());
    backend.setWidth(320);
    backend.setHeight(240);
    backend.setVisible(true);
    window.show();
    QCoreApplication::processEvents();
}

static QString runJs(MobileWebViewBackend &backend, const QString &script)
{
    QSignalSpy results(&backend, &MobileWebViewBackend::javaScriptResult);
    backend.runJavaScript(script);
    return results.wait(5000) ? results.first().at(0).toString() : QString();
}

// The page leaves by itself, as a link or a redirect does. True once the new page has loaded.
static bool leaveTo(MobileWebViewBackend &backend, const OriginServer &site)
{
    runJs(backend, QStringLiteral("location.href = '%1'").arg(site.url().toString()));
    return QTest::qWaitFor([&]() { return backend.url() == site.url() && backend.loaded(); }, 10000);
}

// The numbers of the calls the host got from the site's page.
static QStringList heardFrom(const QSignalSpy &messages, const OriginServer &site)
{
    QStringList calls;
    for (const QList<QVariant> &message : messages) {
        if (message.at(1).toString() == site.origin()) {
            const QJsonObject envelope = QJsonDocument::fromJson(message.at(0).toString().toUtf8()).object();
            calls.append(envelope.value(QStringLiteral("data")).toString());
        }
    }
    return calls;
}

// Waits for more calls of the loaded page. Each one is answered for by the time this returns:
// a script result comes after the messages the page sent before it.
static bool pageKeepsCalling(MobileWebViewBackend &backend)
{
    const auto calls = [&backend]() {
        return runJs(backend, QStringLiteral("document.documentElement.dataset.calls")).toInt();
    };
    const int before = calls();
    return QTest::qWaitFor([&]() { return calls() > before + 5; }, 5000);
}

class MobileWebViewE2ETest : public QObject
{
    Q_OBJECT

private slots:
    void bridgeRoundtripSmoke();
    void listedOriginsHoldWhenThePageLeaves();
    void listedOriginsHoldWhenGivenBeforeTheNativeView();
    void listedPageIsHeardAndAnsweredWhileItLoads();
    void pageOffTheListIsSentNothing();
    void pageOffTheListCanStillSave();
    void listedLocalPagesHaveTheBridge_data();
    void listedLocalPagesHaveTheBridge();
    void bridgeFollowsThePageWithoutAList();
    void defaultHttpUserAgentIsTheEngineDefault();
    void utf8PlainTextFileReadsAsUtf8();
};

void MobileWebViewE2ETest::bridgeRoundtripSmoke()
{
    QQuickWindow window;
    window.setGeometry(0, 0, 480, 320);

    MobileWebViewBackend backend;
    backend.setParentItem(window.contentItem());
    backend.setWidth(320);
    backend.setHeight(240);
    backend.setVisible(true);
    window.show();
    QCoreApplication::processEvents();

    const QString probeScriptPath = QFINDTESTDATA("e2e_bridge_probe.js");
    QVERIFY2(!probeScriptPath.isEmpty(), "Failed to locate e2e_bridge_probe.js");

    QVariantMap scriptMap;
    scriptMap.insert(QStringLiteral("path"), probeScriptPath);

    backend.setUserScripts(QVariantList{scriptMap});

    const QString invokeKey = QStringLiteral("e2e-key");
    const QString origin = QStringLiteral("https://example.com");

    const bool installed = backend.installMessageBridge(
        QStringLiteral("qt"),
        QStringList{origin},
        invokeKey);
    QVERIFY(installed);

    QSignalSpy messageSpy(&backend, &MobileWebViewBackend::webMessageReceived);
    QSignalSpy jsResultSpy(&backend, &MobileWebViewBackend::javaScriptResult);
    backend.loadHtml(QStringLiteral("<!doctype html><html><body>E2E</body></html>"),
                     QUrl(QStringLiteral("https://example.com/index.html")));

    ReceivedPayload readyPayload;
    QVERIFY2(waitForKind(messageSpy, QStringLiteral("ready"), readyPayload),
             "Did not receive JS->native ready message");
    QCOMPARE(readyPayload.invokeKey, invokeKey);
    QCOMPARE(readyPayload.origin, origin);
    QVERIFY(readyPayload.isMainFrame);

    const QString sentFromNative = QStringLiteral("{\"kind\":\"pong\"}");
    backend.postMessageToJavaScript(sentFromNative);

    ReceivedPayload ackPayload;
    QVERIFY2(waitForKind(messageSpy, QStringLiteral("ack"), ackPayload),
             "Did not receive JS ack after native->JS message");
    QCOMPARE(ackPayload.invokeKey, invokeKey);
    QCOMPARE(ackPayload.origin, origin);
    QVERIFY(ackPayload.isMainFrame);
    QCOMPARE(ackPayload.echo, sentFromNative);

    backend.runJavaScript(QStringLiteral("1 + 1"));
    QVERIFY(jsResultSpy.wait(5000));
    const QList<QVariant> jsResultArgs = jsResultSpy.takeFirst();
    QCOMPARE(jsResultArgs.size(), 2);
    QCOMPARE(jsResultArgs[0].toDouble(), 2.0);
    QCOMPARE(jsResultArgs[1].toString(), QString());

    // Exercise remaining navigation/control API paths on Darwin backend.
    backend.loadUrl(QUrl(QStringLiteral("https://example.com/next")));
    backend.goBack();
    backend.goForward();
    backend.reload();
    backend.stop();
    backend.updateAllowedOrigins({QStringLiteral("https://example.com")});
}

void MobileWebViewE2ETest::listedOriginsHoldWhenThePageLeaves()
{
    OriginServer listed;
    OriginServer other;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    QVERIFY(backend.installMessageBridge(QStringLiteral("qt"), {listed.origin()}, QStringLiteral("key")));
    QSignalSpy messages(&backend, &MobileWebViewBackend::webMessageReceived);

    backend.loadUrl(listed.url());
    QTRY_VERIFY_WITH_TIMEOUT(!heardFrom(messages, listed).isEmpty(), 10000);

    QVERIFY(leaveTo(backend, other));
    QVERIFY(pageKeepsCalling(backend));
    QCOMPARE(heardFrom(messages, other), QStringList());

    // The host opening the page itself lists nothing either.
    backend.loadUrl(QUrl(other.origin() + QStringLiteral("/again")));
    QTRY_COMPARE_WITH_TIMEOUT(runJs(backend, QStringLiteral("location.pathname")), QStringLiteral("/again"), 10000);
    QVERIFY(pageKeepsCalling(backend));
    QCOMPARE(heardFrom(messages, other), QStringList());

    messages.clear();
    QVERIFY(leaveTo(backend, listed));
    QTRY_VERIFY_WITH_TIMEOUT(!heardFrom(messages, listed).isEmpty(), 10000);
}

void MobileWebViewE2ETest::listedOriginsHoldWhenGivenBeforeTheNativeView()
{
    OriginServer listed;
    OriginServer other;
    QQuickWindow window;
    MobileWebViewBackend backend;
    // What Component.onCompleted does in QML: there is no native view yet.
    QVERIFY(!backend.installMessageBridge(QStringLiteral("qt"), {listed.origin()}, QStringLiteral("key")));
    QSignalSpy messages(&backend, &MobileWebViewBackend::webMessageReceived);
    backend.setUrl(other.url());
    attachToWindow(backend, window);

    QTRY_VERIFY_WITH_TIMEOUT(backend.loaded(), 10000);
    QVERIFY(pageKeepsCalling(backend));
    QCOMPARE(heardFrom(messages, other), QStringList());

    QVERIFY(leaveTo(backend, listed));
    QTRY_VERIFY_WITH_TIMEOUT(!heardFrom(messages, listed).isEmpty(), 10000);
}

void MobileWebViewE2ETest::listedPageIsHeardAndAnsweredWhileItLoads()
{
    OriginServer listed;
    OriginServer other;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    QVERIFY(backend.installMessageBridge(QStringLiteral("qt"), {listed.origin()}, QStringLiteral("key")));
    QSignalSpy messages(&backend, &MobileWebViewBackend::webMessageReceived);
    connect(&backend, &MobileWebViewBackend::webMessageReceived, &backend, [&backend]() {
        backend.postMessageToJavaScript(QStringLiteral("answer"));
    });
    backend.loadUrl(other.url());
    QTRY_VERIFY_WITH_TIMEOUT(backend.loaded(), 10000);

    runJs(backend, QStringLiteral("location.href = '%1/unfinished'").arg(listed.origin()));

    QTRY_VERIFY_WITH_TIMEOUT(!heardFrom(messages, listed).isEmpty(), 10000);
    QCOMPARE(heardFrom(messages, listed).first(), QStringLiteral("1"));
    QTRY_COMPARE_WITH_TIMEOUT(runJs(backend, QStringLiteral("document.documentElement.dataset.got")),
                              QStringLiteral("answer"), 10000);
    QVERIFY(!backend.loaded());
}

void MobileWebViewE2ETest::pageOffTheListCanStillSave()
{
    OriginServer other;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    QVERIFY(backend.installMessageBridge(QStringLiteral("qt"), {QStringLiteral("https://listed.example")},
                                         QStringLiteral("key")));
    QStringList saved;
    connect(&backend, &MobileWebViewBackend::downloadRequested, &backend,
            [&saved](MobileWebViewDownload *download) { saved.append(download->suggestedFileName()); });
    backend.loadUrl(other.url());
    QTRY_VERIFY_WITH_TIMEOUT(backend.loaded(), 10000);

    runJs(backend, QStringLiteral("const link = document.createElement('a'); link.download = 'note.txt';"
                                  "link.href = 'data:text/plain,made here';"
                                  "document.body.append(link); link.click(); 'clicked'"));

    QTRY_COMPARE_WITH_TIMEOUT(saved, QStringList({QStringLiteral("note.txt")}), 10000);
}

void MobileWebViewE2ETest::pageOffTheListIsSentNothing()
{
    OriginServer listed;
    OriginServer other;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    QVERIFY(backend.installMessageBridge(QStringLiteral("qt"), {listed.origin()}, QStringLiteral("key")));
    const auto sent = [&backend](const QString &message) {
        backend.postMessageToJavaScript(message);
        return runJs(backend, QStringLiteral("document.documentElement.dataset.got || 'nothing'"));
    };

    backend.loadUrl(listed.url());
    QTRY_VERIFY_WITH_TIMEOUT(backend.loaded(), 10000);
    QCOMPARE(sent(QStringLiteral("for the listed page")), QStringLiteral("for the listed page"));

    // Another page is on show, but it neither finishes loading nor calls.
    runJs(backend, QStringLiteral("location.href = '%1/unfinished/silent'").arg(other.origin()));
    QTRY_COMPARE_WITH_TIMEOUT(runJs(backend, QStringLiteral("location.origin + document.images.length")),
                              other.origin() + QLatin1Char('1'), 10000);
    QCOMPARE(sent(QStringLiteral("not for the other page")), QStringLiteral("nothing"));

    QVERIFY(leaveTo(backend, other));
    QCOMPARE(sent(QStringLiteral("not for the other page")), QStringLiteral("nothing"));
}

void MobileWebViewE2ETest::listedLocalPagesHaveTheBridge_data()
{
    QTest::addColumn<QString>("baseUrl");
    QTest::addColumn<QString>("listed");
    QTest::addColumn<bool>("heard");
    QTest::addColumn<bool>("sentTo");

    const QString web = QStringLiteral("https://app.example/page.html");
    const QString own = QStringLiteral("myapp://ui/page.html");
    const QString elsewhere = QStringLiteral("https://elsewhere.example");
    QTest::newRow("web address") << web << QStringLiteral("https://app.example") << true << true;
    QTest::newRow("web address, not listed") << web << elsewhere << false << false;
    QTest::newRow("own scheme") << own << QStringLiteral("myapp://ui") << true << true;
    QTest::newRow("own scheme, not listed") << own << elsewhere << false << false;
    // A file has no origin, so no list makes the host hear it.
    QTest::newRow("file") << QString() << QStringLiteral("file://") << false << true;
    QTest::newRow("file, not listed") << QString() << elsewhere << false << false;
}

void MobileWebViewE2ETest::listedLocalPagesHaveTheBridge()
{
    QFETCH(QString, baseUrl);
    QFETCH(QString, listed);
    QFETCH(bool, heard);
    QFETCH(bool, sentTo);

    const QByteArray page = "<!doctype html><body><script>"
                            "qt.webChannelTransport.onmessage ="
                            "    event => document.documentElement.dataset.got = event.data;"
                            "qt.webChannelTransport.send('hello');"
                            "</script>";
    QTemporaryDir dir;
    QFile file(dir.filePath(QStringLiteral("page.html")));
    QVERIFY(file.open(QIODevice::WriteOnly) && file.write(page) == page.size());
    file.close();

    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    QVERIFY(backend.installMessageBridge(QStringLiteral("qt"), {listed}, QStringLiteral("key")));
    QSignalSpy messages(&backend, &MobileWebViewBackend::webMessageReceived);

    if (baseUrl.isEmpty())
        backend.loadFileUrl(QUrl::fromLocalFile(file.fileName()).toString());
    else
        backend.loadHtml(QString::fromUtf8(page), QUrl(baseUrl));
    QTRY_VERIFY_WITH_TIMEOUT(backend.loaded(), 10000);

    backend.postMessageToJavaScript(QStringLiteral("answer"));
    // The script runs after the message: both go to the page in turn.
    QCOMPARE(runJs(backend, QStringLiteral("document.documentElement.dataset.got || 'nothing'")),
             sentTo ? QStringLiteral("answer") : QStringLiteral("nothing"));
    QCOMPARE(messages.count(), heard ? 1 : 0);
}

void MobileWebViewE2ETest::bridgeFollowsThePageWithoutAList()
{
    OriginServer first;
    OriginServer second;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    QSignalSpy messages(&backend, &MobileWebViewBackend::webMessageReceived);

    backend.loadUrl(first.url());
    QTRY_VERIFY_WITH_TIMEOUT(!heardFrom(messages, first).isEmpty(), 10000);

    QVERIFY(leaveTo(backend, second));
    QTRY_VERIFY_WITH_TIMEOUT(!heardFrom(messages, second).isEmpty(), 10000);
    backend.postMessageToJavaScript(QStringLiteral("hello"));
    QCOMPARE(runJs(backend, QStringLiteral("document.documentElement.dataset.got")), QStringLiteral("hello"));
}

void MobileWebViewE2ETest::defaultHttpUserAgentIsTheEngineDefault()
{
    MobileWebViewBackend backend;
    backend.setHttpUserAgent(QStringLiteral("StatusMobile/1.0"));
    if (backend.defaultHttpUserAgent().isEmpty()) {
        QSignalSpy spy(&backend, &MobileWebViewBackend::defaultHttpUserAgentChanged);
        QVERIFY(spy.wait(10000));
    }

    // WebKit's own string, untouched by the override set above.
    const QString engineDefault = backend.defaultHttpUserAgent();
    QVERIFY2(engineDefault.contains(QStringLiteral("AppleWebKit/")), qPrintable(engineDefault));
    QVERIFY(!engineDefault.contains(QStringLiteral("StatusMobile")));

    // Known for the whole process once fetched: the next view has it at once.
    MobileWebViewBackend next;
    QCOMPARE(next.defaultHttpUserAgent(), engineDefault);
}

void MobileWebViewE2ETest::utf8PlainTextFileReadsAsUtf8()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("notes.txt"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QStringLiteral("Привет, Status").toUtf8());
    file.close();

    QQuickWindow window;
    window.setGeometry(0, 0, 480, 320);
    MobileWebViewBackend backend;
    backend.setParentItem(window.contentItem());
    backend.setWidth(320);
    backend.setHeight(240);
    backend.setVisible(true);
    window.show();

    QSignalSpy loadSpy(&backend, &MobileWebViewBackend::loadingChanged);
    backend.loadFileUrl(QUrl::fromLocalFile(path), QUrl::fromLocalFile(path));
    QTRY_VERIFY_WITH_TIMEOUT(loadSpy.count() >= 2 && !backend.loading(), 10000);

    QSignalSpy jsResultSpy(&backend, &MobileWebViewBackend::javaScriptResult);
    backend.runJavaScript(QStringLiteral("document.body.innerText"));
    QVERIFY(jsResultSpy.wait(5000));
    QCOMPARE(jsResultSpy.takeFirst().at(0).toString().trimmed(), QStringLiteral("Привет, Status"));

    // The text loads as data; a reload must load it again, not its file:// URL.
    loadSpy.clear();
    backend.reload();
    QTRY_VERIFY_WITH_TIMEOUT(loadSpy.count() >= 2 && !backend.loading(), 10000);
    QVERIFY(backend.loaded());
    backend.runJavaScript(QStringLiteral("document.body.innerText"));
    QVERIFY(jsResultSpy.wait(5000));
    QCOMPARE(jsResultSpy.takeFirst().at(0).toString().trimmed(), QStringLiteral("Привет, Status"));
}

QTEST_MAIN(MobileWebViewE2ETest)
#include "tst_mobilewebview_e2e.moc"

#endif
