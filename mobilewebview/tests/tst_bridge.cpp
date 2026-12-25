#include "enginetest.h"

#include "MobileWebView/mobilewebviewdownload.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

using namespace EngineTesting;

// What a page may reach through the bridge, and what the host hears of it.
class BridgeTest : public EngineTest
{
    Q_OBJECT

private slots:
    void onlyAllowedOriginsAreHeard();
    void framesAreNotHeard();
    void sandboxedPageIsNotHeard();
    void bridgeStaysWhenHostScriptsChangeTwice();
    void pageSavesWhatItMade_data();
    void pageSavesWhatItMade();
};

static const QString kOrigin = QStringLiteral("https://example.com");

// What the page passed to its transport, message by message.
static QStringList heard(const QSignalSpy &messages)
{
    QStringList result;
    for (const QList<QVariant> &message : messages) {
        const QJsonObject envelope = QJsonDocument::fromJson(message.at(0).toString().toUtf8()).object();
        result.append(envelope.value(QStringLiteral("data")).toString());
    }
    return result;
}

static void click(MobileWebViewBackend &backend, const QString &id)
{
    runJs(backend, QStringLiteral("document.getElementById('%1').click(); 'clicked'").arg(id));
}

void BridgeTest::onlyAllowedOriginsAreHeard()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    QVERIFY(backend.installMessageBridge(QStringLiteral("qt"), {kOrigin}, QStringLiteral("key")));
    QSignalSpy messages(&backend, &MobileWebViewBackend::webMessageReceived);
    QVERIFY(loadHtml(backend,
                     QStringLiteral("<script>let count = 0;</script>"
                                    "<button id=send onclick='qt.webChannelTransport.send(String(++count))'>"),
                     QUrl(kOrigin + QStringLiteral("/page"))));

    click(backend, QStringLiteral("send"));
    QTRY_COMPARE(heard(messages), QStringList({QStringLiteral("1")}));
    QCOMPARE(messages.at(0).at(1).toString(), kOrigin);
    QCOMPARE(messages.at(0).at(2).toBool(), true);

    backend.updateAllowedOrigins({QStringLiteral("https://other.example")});
    click(backend, QStringLiteral("send"));

    backend.updateAllowedOrigins({kOrigin});
    click(backend, QStringLiteral("send"));
    QTRY_COMPARE(heard(messages), QStringList({QStringLiteral("1"), QStringLiteral("3")}));
}

void BridgeTest::framesAreNotHeard()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    QVERIFY(backend.installMessageBridge(QStringLiteral("qt"), {QStringLiteral("*")}, QStringLiteral("key")));
    QSignalSpy messages(&backend, &MobileWebViewBackend::webMessageReceived);
    // The frame speaks first: the page answers its load.
    QVERIFY(loadHtml(backend,
                     QStringLiteral("<iframe onload='qt.webChannelTransport.send(\"page\")' srcdoc='<script>"
                                    "document.dispatchEvent(new CustomEvent(\"__sq_req__\", {detail: \"frame\"}));"
                                    "</script>'></iframe>"),
                     QUrl(kOrigin + QStringLiteral("/page"))));

    QTRY_COMPARE(heard(messages), QStringList({QStringLiteral("page")}));
}

void BridgeTest::sandboxedPageIsNotHeard()
{
    // Such a document has no origin, whatever its address says.
    PageServer site;
    const QByteArray speak = "<script>qt.webChannelTransport.send(document.title)</script>";
    site.setPage("/sandboxed", "<title>sandboxed</title>" + speak,
                 "Content-Security-Policy: sandbox allow-scripts\r\n");
    site.setPage("/page", "<title>page</title>" + speak);

    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    QVERIFY(backend.installMessageBridge(QStringLiteral("qt"), {QStringLiteral("*")}, QStringLiteral("key")));
    QSignalSpy messages(&backend, &MobileWebViewBackend::webMessageReceived);

    QVERIFY(loadUrl(backend, site.url("/sandboxed")));
    QVERIFY(loadUrl(backend, site.url("/page")));

    QTRY_COMPARE(heard(messages), QStringList({QStringLiteral("page")}));
}

void BridgeTest::bridgeStaysWhenHostScriptsChangeTwice()
{
    QTemporaryDir dir;
    QVariantList scripts;
    for (int i = 0; i < 40; ++i) {
        QFile script(dir.filePath(QStringLiteral("%1.js").arg(i)));
        QVERIFY(script.open(QIODevice::WriteOnly) && script.write("window.old = true;") > 0);
        scripts.append(script.fileName());
    }
    PageServer site;
    site.setPage("/", "<script>qt.webChannelTransport.send('old: ' + window.old)</script>");
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    const auto install = [&backend](const QVariantList &hostScripts) {
        backend.setUserScripts(hostScripts);
        return backend.installMessageBridge(QStringLiteral("qt"), {QStringLiteral("*")}, QStringLiteral("key"));
    };
    QVERIFY(install({}));
    QVERIFY(loadUrl(backend, site.url("/")));

    QSignalSpy messages(&backend, &MobileWebViewBackend::webMessageReceived);
    QVERIFY(install(scripts));
    QVERIFY(install({}));
    QVERIFY(load(backend, [&]() { backend.reload(); }));
    QTRY_COMPARE(heard(messages), QStringList({QStringLiteral("old: undefined")}));
}

void BridgeTest::pageSavesWhatItMade_data()
{
    QTest::addColumn<QString>("address");
    QTest::newRow("data") << "'data:text/plain,made here'";
    QTest::newRow("blob") << "URL.createObjectURL(new Blob(['made here'], {type: 'text/plain'}))";
}

void BridgeTest::pageSavesWhatItMade()
{
    QFETCH(QString, address);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("saved.txt"));
    QString suggestedName;
    auto state = MobileWebViewDownload::State::Requested;

    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    QVERIFY(backend.installMessageBridge(QStringLiteral("qt"), {kOrigin}, QStringLiteral("key")));

    connect(&backend, &MobileWebViewBackend::downloadRequested, &backend, [&](MobileWebViewDownload *download) {
        suggestedName = download->suggestedFileName();
        connect(download, &MobileWebViewDownload::finished, &backend, [&state, download]() { state = download->state(); });
        download->accept(path);
    });
    QVERIFY(loadHtml(backend,
                     QStringLiteral("<a id=save download=note.txt>Save</a>"
                                    "<script>document.getElementById('save').href = %1;</script>").arg(address),
                     QUrl(kOrigin + QStringLiteral("/page"))));

    click(backend, QStringLiteral("save"));

    QTRY_COMPARE(state, MobileWebViewDownload::State::Completed);
    QCOMPARE(suggestedName, QStringLiteral("note.txt"));
    QFile saved(path);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), QByteArray("made here"));
}

QTEST_MAIN(BridgeTest)
#include "tst_bridge.moc"
