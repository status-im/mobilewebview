#include "enginetest.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QVariantMap>

using namespace EngineTesting;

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

static bool waitForKind(QSignalSpy &spy, const QString &kind, ReceivedPayload &parsed, int timeoutMs = kTimeoutMs)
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

class MobileWebViewE2ETest : public EngineTest
{
    Q_OBJECT

private slots:
    void bridgeRoundtripSmoke();
    void defaultHttpUserAgentIsTheEngineDefault();
    void utf8PlainTextFileReadsAsUtf8();
};

void MobileWebViewE2ETest::bridgeRoundtripSmoke()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);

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
    QVERIFY(jsResultSpy.wait(kTimeoutMs));
    const QList<QVariant> jsResultArgs = jsResultSpy.takeFirst();
    QCOMPARE(jsResultArgs.size(), 2);
    QCOMPARE(jsResultArgs[0].toDouble(), 2.0);
    QCOMPARE(jsResultArgs[1].toString(), QString());
}

void MobileWebViewE2ETest::defaultHttpUserAgentIsTheEngineDefault()
{
    MobileWebViewBackend backend;
    backend.setHttpUserAgent(QStringLiteral("StatusMobile/1.0"));
    if (backend.defaultHttpUserAgent().isEmpty()) {
        QSignalSpy spy(&backend, &MobileWebViewBackend::defaultHttpUserAgentChanged);
        QVERIFY(spy.wait(kTimeoutMs));
    }

    // The engine's own string, untouched by the override set above.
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
    MobileWebViewBackend backend;
    attachToWindow(backend, window);

    const QString shownText = QStringLiteral("document.body.innerText.trim()");
    QVERIFY(load(backend, [&]() {
        backend.loadFileUrl(QUrl::fromLocalFile(path), QUrl::fromLocalFile(path));
    }));
    QCOMPARE(runJs(backend, shownText), QStringLiteral("Привет, Status"));

    // WebKit gets the text as data; a reload must load it again, not its file:// URL.
    QVERIFY(load(backend, [&]() { backend.reload(); }));
    QCOMPARE(runJs(backend, shownText), QStringLiteral("Привет, Status"));
}

QTEST_MAIN(MobileWebViewE2ETest)
#include "tst_mobilewebview_e2e.moc"
