#include <QtTest/QtTest>

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QVariantMap>
#include <QWebChannel>

#include "MobileWebView/mobilewebviewbackend.h"
#include "MobileWebView/mobilewebviewdownload.h"

#include <functional>
#include <utility>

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

// Serves pages on a free local port, so every server is an origin of its own.
// A page keeps calling the bridge and shows what it was sent. It counts its calls from 1, and
// anew when the history brings it back. At .../silent it does not call. At /unfinished it waits
// for an image that never comes, so it never finishes loading. At /channel it shows the name of
// an object of the app. At /hop?<n>,<origin> it leaves for the other origin at once, and the page
// there comes back, n times in all.
class OriginServer : public QTcpServer
{
public:
    explicit OriginServer(const QString &host = QStringLiteral("127.0.0.1"))
        : m_host(host)
    {
        connect(this, &QTcpServer::newConnection, this, [this]() {
            while (QTcpSocket *socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket]() {
                    const QByteArray answer = response(socket->readAll().split(' ').value(1));
                    ++requests;
                    if (answer.isEmpty())
                        return;
                    socket->write(answer);
                    socket->disconnectFromHost();
                });
            }
        });
        listen(QHostAddress::LocalHost);
    }

    QString origin() const { return QStringLiteral("http://%1:%2").arg(m_host).arg(serverPort()); }
    QUrl url() const { return QUrl(origin() + QLatin1Char('/')); }

    static QByteArray page(const QByteArray &target = "/")
    {
        QByteArray page =
            "<!doctype html><body><script>"
            "var calls = 0, shown = document.documentElement.dataset;"
            "shown.ran = window.ran;"
            "var call = () => { qt.webChannelTransport.send(String(++calls)); shown.calls = calls; };"
            "qt.webChannelTransport.onmessage = event => shown.got = event.data;"
            "onpageshow = event => { if (event.persisted) calls = 0; };"
            "if (!location.pathname.endsWith('/silent')) { call(); setInterval(call, 20); onpagehide = call; }"
            "</script>";
        if (target.startsWith("/unfinished"))
            page += "<img src='/never'>";
        if (target.startsWith("/channel"))
            page += "<script>new QWebChannel(qt.webChannelTransport,"
                    "channel => shown.seen = channel.objects.app.objectName);</script>";
        if (target.startsWith("/hop"))
            page += "<script>const [hops, next] = location.search.slice(1).split(',');"
                    "if (hops > 0) setTimeout(() => location.href = `${next}/hop?${hops - 1},${origin}`, 10);"
                    "</script>";
        if (target.startsWith("/framing"))
            page += "<script>onmessage = event => shown.framed = event.data;</script>"
                    "<iframe src='" + query(target) + "'></iframe>";
        return page;
    }

    // Answers all that waits for /never. A page at /unfinished finishes then.
    void answerTheRest(const QByteArray &target = "/nothing")
    {
        for (QTcpSocket *socket : findChildren<QTcpSocket *>()) {
            if (socket->state() == QAbstractSocket::ConnectedState) {
                socket->write(response(target));
                socket->flush();
                socket->disconnectFromHost();
            }
        }
    }

    int requests = 0;

private:
    static QByteArray response(const QByteArray &target)
    {
        if (target.startsWith("/never"))
            return {};
        if (target.startsWith("/nothing"))
            return "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
        if (target.startsWith("/to?"))
            return "HTTP/1.1 302 Found\r\nLocation: " + query(target) + "\r\nContent-Length: 0\r\n"
                   "Connection: close\r\n\r\n";
        if (target.startsWith("/file"))
            return ok("application/octet-stream\r\nContent-Disposition: attachment", "a file");
        if (target.startsWith("/framed"))
            return ok("text/html",
                      "<!doctype html><script>"
                      "for (const speak of ["
                      "  () => document.dispatchEvent(new CustomEvent('__sq_req__', { detail: 'framed' })),"
                      "  () => NativeBridge.postMessage(JSON.stringify({ invokeKey: 'key', data: 'framed' })),"
                      "]) try { speak(); } catch (e) {}"
                      "parent.postMessage(typeof qt + ', ' + window.ran, '*');"
                      "</script>");
        return ok("text/html", page(target));
    }

    static QByteArray ok(const QByteArray &type, const QByteArray &body)
    {
        return "HTTP/1.1 200 OK\r\nContent-Type: " + type + "\r\nConnection: close\r\n"
               "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
    }

    static QByteArray query(const QByteArray &target) { return target.mid(target.indexOf('?') + 1); }

    const QString m_host;
};

// QTest::qWaitFor() with the event loop running. In a polled one WebKit takes very long to start the
// process of another site while the page on show keeps calling.
static bool waitFor(const std::function<bool()> &done, int timeout = 10000)
{
    const QDeadlineTimer deadline(timeout);
    while (!done()) {
        if (deadline.hasExpired())
            return false;
        QTestEventLoop().enterLoopMSecs(10);
    }
    return true;
}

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

// A script of the host. What it puts in window.ran a page shows.
static QVariantMap userScript(const QTemporaryDir &dir, const QString &name, const QByteArray &source,
                              bool runOnSubFrames)
{
    QFile file(dir.filePath(name));
    if (!file.open(QIODevice::WriteOnly) || file.write(source) != source.size())
        qFatal("Cannot write %s", qPrintable(file.fileName()));
    return {{QStringLiteral("path"), file.fileName()}, {QStringLiteral("runOnSubFrames"), runOnSubFrames}};
}

// The page leaves by itself, as a link or a redirect does. True once the new page has loaded.
static bool leaveTo(MobileWebViewBackend &backend, const OriginServer &site)
{
    runJs(backend, QStringLiteral("location.href = '%1'").arg(site.url().toString()));
    return waitFor([&]() { return backend.url() == site.url() && backend.loaded(); });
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

static int callsMade(MobileWebViewBackend &backend)
{
    return runJs(backend, QStringLiteral("document.documentElement.dataset.calls")).toInt();
}

// Waits for more calls of the loaded page. Each one is answered for by the time this returns:
// a script result comes after the messages the page sent before it.
static bool pageKeepsCalling(MobileWebViewBackend &backend, int more = 5)
{
    const int before = callsMade(backend);
    return waitFor([&]() { return callsMade(backend) > before + more; }, 5000);
}

// An app that answers every call, and checks that it hears each one once, from the page that url
// names.
class Host : public QObject
{
public:
    explicit Host(MobileWebViewBackend &backend)
        : m_backend(backend)
    {
        connect(&backend, &MobileWebViewBackend::webMessageReceived, this, &Host::hear);
    }

    // Whether the n-th page is on show, and all it has called so far was heard and answered.
    bool servesPage(int n, int timeout = 10000)
    {
        if (!waitFor([&]() { return m_pages == n; }, timeout) || !pageKeepsCalling(m_backend))
            return false;
        const int made = callsMade(m_backend);
        return waitFor([&]() { return m_calls >= made; }, 5000) && m_pages == n && wrong.isEmpty()
            && runJs(m_backend, QStringLiteral("document.documentElement.dataset.got")) == QStringLiteral("answer");
    }

    QString state() const
    {
        return QStringLiteral("%1 pages, the last one heard %2 times. %3")
            .arg(m_pages).arg(m_calls).arg(wrong.join(QStringLiteral("; ")));
    }

    QStringList wrong;
    // Nobody hears the page on show while the app opens another: this allows for one such gap.
    bool mayMissCalls = false;

private:
    void hear(const QString &message, const QString &origin)
    {
        const QJsonObject envelope = QJsonDocument::fromJson(message.toUtf8()).object();
        const int call = envelope.value(QStringLiteral("data")).toString().toInt();
        if (call == 1)
            ++m_pages;
        else if (call != m_calls + 1 && !std::exchange(mayMissCalls, false))
            wrong.append(QStringLiteral("call %1 came after call %2").arg(call).arg(m_calls));
        m_calls = call;
        if (!m_backend.url().toString().startsWith(origin + QLatin1Char('/')))
            wrong.append(QStringLiteral("%1 called at %2").arg(origin, m_backend.url().toString()));
        m_backend.postMessageToJavaScript(QStringLiteral("answer"));
    }

    MobileWebViewBackend &m_backend;
    int m_pages = 0;
    int m_calls = 0;
};

// Puts a page on show: the view, the page before it, the address to open.
using Opening = std::function<void(MobileWebViewBackend &, const OriginServer &, const QUrl &)>;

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
    void pageOpenedByALinkSeesTheObjectsOfTheApp();
    void everyPageIsHeardFromItsFirstCall_data();
    void everyPageIsHeardFromItsFirstCall();
    void siteSeenBeforeIsHeardAgain();
    void pagesInAHurryAreHeardAsWell();
    void pageThatWritesItselfAnewIsHeard();
    void pageThatStaysIsStillHeard_data();
    void pageThatStaysIsStillHeard();
    void pageThatFinishesMeanwhileIsStillHeard_data();
    void pageThatFinishesMeanwhileIsStillHeard();
    void pageThatAsksAsWellIsStillHeard();
    void pageThatMovesMeanwhileIsStillHeard();
    void pageIsStillHeardWhenALoadIsStoppedAtOnce();
    void pageIsStillHeardWhenAnotherCannotBeReached();
    void pageIsStillHeardWhenItCannotBeLoadedAgain_data();
    void pageIsStillHeardWhenItCannotBeLoadedAgain();
    void urlDoesNotGoBackWhileANewerLoadIsUnderWay();
    void urlDoesNotGoBackOnceANewerLoadIsAskedFor_data();
    void urlDoesNotGoBackOnceANewerLoadIsAskedFor();
    void urlDoesNotGoBackWhenTheHostGoesOnAtOnce();
    void urlGoesBackToWhereThePageHasMoved();
    void urlStaysWhenTheFirstLoadOpensNothing();
    void urlStaysWhenAScriptRunsMeanwhile();
    void javascriptUrlTellsNoResult();
    void framesGetTheirScriptsButNoBridge_data();
    void framesGetTheirScriptsButNoBridge();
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
    QTest::newRow("web address in another alphabet") << QStringLiteral("https://пример.com/page.html")
                                                     << QStringLiteral("https://пример.com") << true << true;
    QTest::newRow("IPv6 address") << QStringLiteral("http://[::1]:8080/page.html")
                                  << QStringLiteral("http://[::1]:8080") << true << true;
    QTest::newRow("web address on the port of https") << QStringLiteral("http://app.example:443/page.html")
                                                      << QStringLiteral("http://app.example") << false << false;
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
                            "onclick = () => qt.webChannelTransport.send('hello');"
                            "onclick();"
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

    // From here on the page goes by the origin of its last message.
    runJs(backend, QStringLiteral("document.body.click()"));
    backend.postMessageToJavaScript(QStringLiteral("answer"));
    // The script runs after the message: both go to the page in turn.
    QCOMPARE(runJs(backend, QStringLiteral("document.documentElement.dataset.got || 'nothing'")),
             sentTo ? QStringLiteral("answer") : QStringLiteral("nothing"));
    QCOMPARE(messages.count(), heard ? 2 : 0);
}

void MobileWebViewE2ETest::pageOpenedByALinkSeesTheObjectsOfTheApp()
{
    OriginServer first;
    OriginServer second;
    QObject object;
    object.setObjectName(QStringLiteral("an object of the app"));
    QWebChannel channel;
    channel.registerObject(QStringLiteral("app"), &object);
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setUserScripts({QStringLiteral("qrc:/qtwebchannel/qwebchannel.js")});
    backend.setWebChannel(&channel);
    attachToWindow(backend, window);
    const auto seen = [&backend]() {
        return runJs(backend, QStringLiteral("location.port + document.documentElement.dataset.seen"));
    };
    const auto expected = [&object](const OriginServer &site) {
        return QString::number(site.serverPort()) + object.objectName();
    };

    backend.loadUrl(QUrl(first.origin() + QStringLiteral("/channel/silent")));
    QTRY_COMPARE_WITH_TIMEOUT(seen(), expected(first), 10000);

    runJs(backend, QStringLiteral("location.href = '%1/channel/silent'").arg(second.origin()));
    QTRY_COMPARE_WITH_TIMEOUT(seen(), expected(second), 10000);
}

void MobileWebViewE2ETest::everyPageIsHeardFromItsFirstCall_data()
{
    QTest::addColumn<QString>("host");
    QTest::addColumn<Opening>("open");

    const auto byThePage = [](const QString &script) {
        return Opening([script](MobileWebViewBackend &backend, const OriginServer &, const QUrl &address) {
            backend.runJavaScript(script.arg(address.toString()));
        });
    };
    const Opening asHtml = [](MobileWebViewBackend &backend, const OriginServer &, const QUrl &address) {
        backend.loadHtml(QString::fromUtf8(OriginServer::page()), address);
    };
    const std::pair<const char *, Opening> openings[] = {
        {"the app", [](MobileWebViewBackend &backend, const OriginServer &, const QUrl &address) {
            backend.loadUrl(address);
        }},
        {"the app, redirected", [](MobileWebViewBackend &backend, const OriginServer &before, const QUrl &address) {
            backend.loadUrl(QUrl(before.origin() + QStringLiteral("/to?") + address.toString()));
        }},
        {"the app, as html", asHtml},
        {"a link", byThePage(QStringLiteral("Object.assign(document.createElement('a'), { href: '%1' }).click()"))},
        {"a link, redirected", byThePage(QStringLiteral("location.href = '/to?%1'"))},
        {"a page that replaces itself", byThePage(QStringLiteral("location.replace('%1')"))},
    };
    // Pages of one site share a process, another site may bring its own.
    for (const char *host : {"127.0.0.1", "localhost"}) {
        for (const auto &[how, open] : openings)
            QTest::addRow("%s, %s", how, host) << QString::fromLatin1(host) << open;
    }
    QTest::newRow("the app, as html in another alphabet") << QStringLiteral("пример.com") << asHtml;
}

void MobileWebViewE2ETest::everyPageIsHeardFromItsFirstCall()
{
    QFETCH(QString, host);
    QFETCH(Opening, open);

    OriginServer before;
    OriginServer opened(host);
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    Host app(backend);
    backend.loadUrl(before.url());
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));

    open(backend, before, opened.url());

    QVERIFY2(app.servesPage(2), qPrintable(app.state()));
    QCOMPARE(backend.url(), opened.url());
}

void MobileWebViewE2ETest::siteSeenBeforeIsHeardAgain()
{
    OriginServer first;
    OriginServer second(QStringLiteral("localhost"));
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    Host app(backend);

    backend.loadUrl(first.url());
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));
    QVERIFY(leaveTo(backend, second));
    QVERIFY2(app.servesPage(2), qPrintable(app.state()));
    QVERIFY(leaveTo(backend, first));
    QVERIFY2(app.servesPage(3), qPrintable(app.state()));
    backend.loadUrl(second.url());
    QVERIFY2(app.servesPage(4), qPrintable(app.state()));
    backend.goBack();
    QVERIFY2(app.servesPage(5), qPrintable(app.state()));
    QCOMPARE(backend.url(), first.url());
    backend.reload();
    QVERIFY2(app.servesPage(6), qPrintable(app.state()));
}

void MobileWebViewE2ETest::pagesInAHurryAreHeardAsWell()
{
    OriginServer first;
    OriginServer second(QStringLiteral("localhost"));
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    Host app(backend);

    backend.loadUrl(QUrl(first.origin() + QStringLiteral("/hop?12,") + second.origin()));

    // Now and then macOS takes 5 s to give the process of another site access to the fonts.
    QVERIFY2(app.servesPage(13, 60000), qPrintable(app.state()));
}

void MobileWebViewE2ETest::pageThatWritesItselfAnewIsHeard()
{
    QTemporaryDir dir;
    OriginServer site;
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setUserScripts({
        userScript(dir, QStringLiteral("page.js"), "window.ran = (window.ran || '') + ' page';", false),
        userScript(dir, QStringLiteral("everywhere.js"), "window.ran = (window.ran || '') + ' everywhere';", true),
    });
    attachToWindow(backend, window);
    Host app(backend);
    backend.loadUrl(site.url());
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));

    // This takes all listeners off the page, those of the bridge as well.
    backend.runJavaScript(QStringLiteral("fetch('/').then(answer => answer.text()).then(text => {"
                                         "document.open(); document.write(text); document.close(); })"));

    QVERIFY2(app.servesPage(2), qPrintable(app.state()));
    QCOMPARE(runJs(backend, QStringLiteral("document.documentElement.dataset.ran")),
             QStringLiteral(" page everywhere page everywhere"));
}

void MobileWebViewE2ETest::pageThatStaysIsStillHeard_data()
{
    QTest::addColumn<QString>("page");
    QTest::addColumn<QString>("next");

    const QString html;
    const QString page = QStringLiteral("/");
    const QString withoutAnImage = QStringLiteral("/unfinished");
    const QString withoutAFrame = QStringLiteral("/framing?/never");
    const QString nothing = QStringLiteral("/nothing");
    const QString file = QStringLiteral("/file");
    QTest::newRow("no content") << page << nothing;
    QTest::newRow("a download") << page << file;
    QTest::newRow("a download after a redirect") << page << QStringLiteral("/to?/file");
    QTest::newRow("a load given up") << page << QStringLiteral("/never");
    QTest::newRow("no content, the page waits for an image") << withoutAnImage << nothing;
    QTest::newRow("a download, the page waits for an image") << withoutAnImage << file;
    QTest::newRow("no content, the page waits for a frame") << withoutAFrame << nothing;
    QTest::newRow("no content, html of the app is on show") << html << nothing;
}

void MobileWebViewE2ETest::pageThatStaysIsStillHeard()
{
    QFETCH(QString, page);
    QFETCH(QString, next);

    OriginServer first;
    OriginServer second(QStringLiteral("localhost"));
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    Host app(backend);
    const QUrl shown = page.isEmpty() ? first.url() : QUrl(first.origin() + page);
    if (page.isEmpty())
        backend.loadHtml(QString::fromUtf8(OriginServer::page()), shown);
    else
        backend.loadUrl(shown);
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));

    app.mayMissCalls = true;
    backend.loadUrl(QUrl(second.origin() + next));
    QVERIFY(waitFor([&]() { return second.requests > 0; }));
    if (next == QLatin1String("/never"))
        backend.stop();
    QVERIFY2(waitFor([&]() { return backend.url() == shown; }), qPrintable(backend.url().toString()));
    QVERIFY(pageKeepsCalling(backend, 25));

    QVERIFY2(app.servesPage(1), qPrintable(app.state()));
    QCOMPARE(backend.url(), shown);
}

void MobileWebViewE2ETest::pageThatFinishesMeanwhileIsStillHeard_data()
{
    QTest::addColumn<bool>("stopped");

    QTest::newRow("before one that opens nothing") << false;
    QTest::newRow("before one that is stopped") << true;
}

// The page on show finishes loading while the next one waits for its turn.
void MobileWebViewE2ETest::pageThatFinishesMeanwhileIsStillHeard()
{
    QFETCH(bool, stopped);

    OriginServer first;
    OriginServer second(QStringLiteral("localhost"));
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    Host app(backend);
    const QUrl shown(first.origin() + QStringLiteral("/unfinished"));
    backend.loadUrl(shown);
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));
    bool finished = false;
    connect(&backend, &MobileWebViewBackend::loadedChanged, this, [&]() {
        finished |= backend.loaded();
        if (stopped && backend.loaded())
            backend.stop();
    });

    // The page finishes, and the view hears of it after the host has asked for the next one.
    QVERIFY(waitFor([&]() { return first.requests > 1; }));
    first.answerTheRest();
    QThread::msleep(500);
    app.mayMissCalls = true;
    backend.loadUrl(QUrl(second.origin() + QStringLiteral("/nothing")));
    QVERIFY(waitFor([&]() { return finished; }));

    QVERIFY2(waitFor([&]() { return backend.url() == shown; }), qPrintable(backend.url().toString()));
    QVERIFY(pageKeepsCalling(backend, 25));
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));
    QCOMPARE(backend.url(), shown);
}

// The app's load makes way for that of the page.
void MobileWebViewE2ETest::pageThatAsksAsWellIsStillHeard()
{
    OriginServer first;
    OriginServer second(QStringLiteral("localhost"));
    OriginServer third;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    Host app(backend);
    backend.loadUrl(first.url());
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));

    app.mayMissCalls = true;
    backend.loadUrl(QUrl(second.origin() + QStringLiteral("/never")));
    QVERIFY(waitFor([&]() { return second.requests > 0; }));
    runJs(backend, QStringLiteral("location.href = '%1/never'").arg(third.origin()));

    QVERIFY2(waitFor([&]() { return backend.url() == first.url(); }), qPrintable(backend.url().toString()));
    QVERIFY(pageKeepsCalling(backend, 25));
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));
    QCOMPARE(backend.url(), first.url());
}

// WebKit gives up a load that has not begun when the page goes to a part of itself.
void MobileWebViewE2ETest::pageThatMovesMeanwhileIsStillHeard()
{
    OriginServer first;
    OriginServer second;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    Host app(backend);
    backend.loadUrl(first.url());
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));

    app.mayMissCalls = true;
    runJs(backend, QStringLiteral("var part = 0; setInterval(() => { location.hash = ++part; }, 10); 1"));
    backend.loadUrl(second.url());
    QThread::msleep(500);

    QVERIFY(pageKeepsCalling(backend, 25));
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));
    QVERIFY(backend.url().matches(first.url(), QUrl::RemoveFragment));
}

// The engine has not begun the load, and says nothing about it.
void MobileWebViewE2ETest::pageIsStillHeardWhenALoadIsStoppedAtOnce()
{
    OriginServer first;
    OriginServer second(QStringLiteral("localhost"));
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    Host app(backend);
    backend.loadUrl(first.url());
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));

    app.mayMissCalls = true;
    backend.loadUrl(second.url());
    backend.stop();

    QCOMPARE(backend.url(), first.url());
    QVERIFY(pageKeepsCalling(backend, 25));
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));
    QCOMPARE(backend.url(), first.url());
}

// WebKit has no page to show about an error, so the one before it stays.
void MobileWebViewE2ETest::pageIsStillHeardWhenAnotherCannotBeReached()
{
    OriginServer first;
    OriginServer second(QStringLiteral("localhost"));
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    Host app(backend);
    backend.loadUrl(first.url());
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));

    const QUrl gone = second.url();
    second.close();
    app.mayMissCalls = true;
    backend.loadUrl(gone);

    QVERIFY2(waitFor([&]() { return backend.url() == first.url(); }), qPrintable(backend.url().toString()));
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));
}

void MobileWebViewE2ETest::pageIsStillHeardWhenItCannotBeLoadedAgain_data()
{
    QTest::addColumn<bool>("underWay");

    // Until the reload begins, WebKit names the load that makes way for it.
    QTest::newRow("instead of a load under way") << true;
    // WebKit says nothing about that load.
    QTest::newRow("instead of a load that has not begun") << false;
}

void MobileWebViewE2ETest::pageIsStillHeardWhenItCannotBeLoadedAgain()
{
    QFETCH(bool, underWay);

    OriginServer first;
    OriginServer second;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    Host app(backend);
    const QUrl shown = first.url();
    backend.loadUrl(shown);
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));

    first.close();
    app.mayMissCalls = true;
    backend.loadUrl(QUrl(second.origin() + QStringLiteral("/never")));
    QVERIFY(!underWay || waitFor([&]() { return second.requests > 0; }));
    backend.reload();

    QVERIFY2(waitFor([&]() { return backend.url() == shown; }), qPrintable(backend.url().toString()));
    QVERIFY(pageKeepsCalling(backend, 25));
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));
    QCOMPARE(backend.url(), shown);
}

void MobileWebViewE2ETest::urlDoesNotGoBackWhileANewerLoadIsUnderWay()
{
    QStringList named;
    OriginServer first;
    OriginServer second(QStringLiteral("localhost"));
    OriginServer third;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    Host app(backend);
    backend.loadUrl(first.url());
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));
    connect(&backend, &MobileWebViewBackend::urlChanged, this, [&]() { named += backend.url().toString(); });

    QStringList asked;
    app.mayMissCalls = true;
    for (const OriginServer *site : {&second, &third}) {
        asked += site->origin() + QStringLiteral("/never");
        backend.loadUrl(QUrl(asked.last()));
        QVERIFY(waitFor([&]() { return site->requests > 0; }));
    }
    QVERIFY(pageKeepsCalling(backend, 25));
    QCOMPARE(named, asked);

    backend.stop();
    QCOMPARE(backend.url(), first.url());
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));
}

void MobileWebViewE2ETest::urlDoesNotGoBackOnceANewerLoadIsAskedFor_data()
{
    QTest::addColumn<bool>("samePage");

    QTest::newRow("another page") << false;
    QTest::newRow("the same page again") << true;
}

// The engine finds out that nothing opens, and the app asks for the next page before it can be told.
void MobileWebViewE2ETest::urlDoesNotGoBackOnceANewerLoadIsAskedFor()
{
    QFETCH(bool, samePage);

    QStringList named;
    OriginServer first;
    OriginServer second(QStringLiteral("localhost"));
    OriginServer third;
    OriginServer &next = samePage ? second : third;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    Host app(backend);
    backend.loadUrl(first.url());
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));
    connect(&backend, &MobileWebViewBackend::urlChanged, this, [&]() { named += backend.url().toString(); });

    QStringList asked{second.origin() + QStringLiteral("/never"), next.origin() + QStringLiteral("/never")};
    app.mayMissCalls = true;
    backend.loadUrl(QUrl(asked.first()));
    QVERIFY(waitFor([&]() { return second.requests > 0; }));
    QVERIFY(pageKeepsCalling(backend, 25));

    // The load opens nothing, and the view hears of it after the host has asked for another page.
    second.answerTheRest();
    QThread::msleep(500);
    const int requests = next.requests;
    backend.loadUrl(QUrl(asked.last()));
    QVERIFY(waitFor([&]() { return next.requests > requests; }));
    QVERIFY(pageKeepsCalling(backend, 25));
    asked.removeDuplicates();
    QCOMPARE(named, asked);
}

void MobileWebViewE2ETest::urlDoesNotGoBackWhenTheHostGoesOnAtOnce()
{
    QStringList named;
    OriginServer first;
    OriginServer second(QStringLiteral("localhost"));
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    const QStringList asked{first.url().toString(), second.origin() + QStringLiteral("/never")};
    connect(&backend, &MobileWebViewBackend::urlChanged, this, [&]() { named += backend.url().toString(); });
    connect(&backend, &MobileWebViewBackend::loadedChanged, this, [&]() {
        if (backend.loaded())
            backend.loadUrl(QUrl(asked.last()));
    });

    backend.loadUrl(first.url());
    QVERIFY(waitFor([&]() { return second.requests > 0; }));
    QVERIFY(pageKeepsCalling(backend, 25));
    QCOMPARE(named, asked);
}

void MobileWebViewE2ETest::urlGoesBackToWhereThePageHasMoved()
{
    OriginServer first;
    OriginServer second(QStringLiteral("localhost"));
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    backend.loadUrl(first.url());
    QVERIFY(waitFor([&]() { return backend.loaded(); }));
    runJs(backend, QStringLiteral("history.pushState(null, '', '/moved')"));

    backend.loadUrl(QUrl(second.origin() + QStringLiteral("/nothing")));

    const QUrl moved(first.origin() + QStringLiteral("/moved"));
    QVERIFY2(waitFor([&]() { return backend.url() == moved; }), qPrintable(backend.url().toString()));
}

void MobileWebViewE2ETest::urlStaysWhenTheFirstLoadOpensNothing()
{
    OriginServer site;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    QSignalSpy downloads(&backend, &MobileWebViewBackend::downloadRequested);
    const QUrl file(site.origin() + QStringLiteral("/file"));

    backend.loadUrl(file);

    // An old WebView reports a download twice.
    QTRY_VERIFY_WITH_TIMEOUT(downloads.count() > 0, 10000);
    QVERIFY(!waitFor([&]() { return backend.url() != file; }, 500));
}

// A javascript: URL runs in the page on show, among its own scripts.
void MobileWebViewE2ETest::urlStaysWhenAScriptRunsMeanwhile()
{
    OriginServer first;
    OriginServer second(QStringLiteral("localhost"));
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    Host app(backend);
    backend.loadUrl(first.url());
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));

    const QUrl next(second.origin() + QStringLiteral("/never"));
    app.mayMissCalls = true;
    backend.loadUrl(next);
    QVERIFY(waitFor([&]() { return second.requests > 0; }));
    backend.loadUrl(QUrl(QStringLiteral("javascript:shown.script = calls")));
    const QString ran = QStringLiteral("document.documentElement.dataset.script");
    QVERIFY(waitFor([&]() { return runJs(backend, ran).toInt() > 0; }));
    second.answerTheRest("/");

    QVERIFY2(app.servesPage(2), qPrintable(app.state()));
    QCOMPARE(backend.url(), next);
}

void MobileWebViewE2ETest::javascriptUrlTellsNoResult()
{
    OriginServer site;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    backend.loadUrl(site.url());
    QVERIFY(waitFor([&]() { return backend.loaded(); }));

    QSignalSpy results(&backend, &MobileWebViewBackend::javaScriptResult);
    backend.loadUrl(QUrl(QStringLiteral("javascript:document.title = 'ran'")));

    QCOMPARE(runJs(backend, QStringLiteral("document.title + ' before'")), QStringLiteral("ran before"));
    QCOMPARE(results.count(), 1);
}

void MobileWebViewE2ETest::framesGetTheirScriptsButNoBridge_data()
{
    QTest::addColumn<bool>("sameSite");

    QTest::newRow("of the same site") << true;
    QTest::newRow("of another site") << false;
}

void MobileWebViewE2ETest::framesGetTheirScriptsButNoBridge()
{
    QFETCH(bool, sameSite);

    QTemporaryDir dir;
    OriginServer site;
    OriginServer other;
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setUserScripts({
        userScript(dir, QStringLiteral("everywhere.js"), "const everywhere = 'everywhere';", true),
        userScript(dir, QStringLiteral("page.js"), "'use strict'; const inPage = everywhere + ', page';", false),
        userScript(dir, QStringLiteral("report.js"),
                   "window.ran = typeof inPage === 'undefined' ? everywhere : inPage;", true),
    });
    attachToWindow(backend, window);
    QSignalSpy messages(&backend, &MobileWebViewBackend::webMessageReceived);

    backend.loadUrl(QUrl(site.origin() + QStringLiteral("/framing?")
                         + (sameSite ? site : other).origin() + QStringLiteral("/framed")));

    QTRY_COMPARE_WITH_TIMEOUT(runJs(backend, QStringLiteral("document.documentElement.dataset.framed")),
                              QStringLiteral("undefined, everywhere"), 10000);
    QCOMPARE(runJs(backend, QStringLiteral("document.documentElement.dataset.ran")),
             QStringLiteral("everywhere, page"));
    QVERIFY(pageKeepsCalling(backend));
    QVERIFY(!heardFrom(messages, site).isEmpty());
    QVERIFY(!heardFrom(messages, site).contains(QStringLiteral("framed")));
    QCOMPARE(heardFrom(messages, other), QStringList());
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
