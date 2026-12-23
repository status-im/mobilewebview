#include "enginetest.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QVariantMap>

using namespace EngineTesting;

static QJsonObject runJsObject(MobileWebViewBackend &backend, const QString &script)
{
    return QJsonDocument::fromJson(runJs(backend, script).toUtf8()).object();
}

class WorldIsolationTest : public EngineTest
{
    Q_OBJECT

private slots:
    void bridgeWorldIsolatedFromPageWorld();
};

// Verifies the bridge-world (where runJavaScript / WebChannel transport run) is
// isolated from the page-world (page JS + user scripts):
// - JS globals are NOT shared across worlds in either direction.
// - The DOM IS shared (this is the channel the bridge relies on).
void WorldIsolationTest::bridgeWorldIsolatedFromPageWorld()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);

    const QString probeScriptPath = QFINDTESTDATA("world_isolation_probe.js");
    QVERIFY2(!probeScriptPath.isEmpty(), "Failed to locate world_isolation_probe.js");

    QVariantMap scriptMap;
    scriptMap.insert(QStringLiteral("path"), probeScriptPath);
    backend.setUserScripts(QVariantList{scriptMap});

    const QString origin = QStringLiteral("https://example.com");
    const bool installed = backend.installMessageBridge(
        QStringLiteral("qt"),
        QStringList{origin},
        QStringLiteral("iso-key"));
    QVERIFY(installed);

    QVERIFY(loadHtml(backend, QStringLiteral("isolation"),
                     QUrl(QStringLiteral("https://example.com/index.html"))));

    // Phase 1 (isolated world): seed bridge globals + DOM marker, signal page world.
    const QString nonce = QStringLiteral("nonce-1");
    const QString phase1 = QStringLiteral(
        "(function(){"
        "var r=document.documentElement;"
        "window.__bridgeVar='BRIDGE';"
        "r.setAttribute('data-bridge-marker','set');"
        "r.setAttribute('data-probe-nonce','%1');"
        "return JSON.stringify({"
        "  isolatedSeesPageVar: typeof window.__pageVar,"
        "  isolatedSeesUserscriptVar: typeof window.__userscriptVar,"
        "  userscriptRan: r.getAttribute('data-userscript-var')"
        "});"
        "})()").arg(nonce);

    const QJsonObject probe = runJsObject(backend, phase1);
    QVERIFY2(!probe.isEmpty(), "Phase 1 probe returned no JSON");

    // User script ran in page world (proves DOM is shared between worlds).
    QCOMPARE(probe.value(QStringLiteral("userscriptRan")).toString(), QStringLiteral("set"));
    // Isolated world cannot see page-world globals.
    QCOMPARE(probe.value(QStringLiteral("isolatedSeesPageVar")).toString(), QStringLiteral("undefined"));
    QCOMPARE(probe.value(QStringLiteral("isolatedSeesUserscriptVar")).toString(), QStringLiteral("undefined"));

    // Phase 2 (readback): poll the shared DOM until the page world has reacted.
    const QString readback = QStringLiteral(
        "(function(){"
        "var r=document.documentElement;"
        "return JSON.stringify({"
        "  pageNonce: r.getAttribute('data-page-nonce'),"
        "  pageSeesBridgeVar: r.getAttribute('data-page-sees-bridge'),"
        "  pageSeesUserscriptVar: r.getAttribute('data-page-sees-userscript'),"
        "  pageSeesNative: r.getAttribute('data-page-sees-native'),"
        "  pageDomMarker: r.getAttribute('data-page-dom-marker')"
        "});"
        "})()");

    QJsonObject pageView;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 5000) {
        pageView = runJsObject(backend, readback);
        if (pageView.value(QStringLiteral("pageNonce")).toString() == nonce) {
            break;
        }
        QCoreApplication::processEvents();
    }

    QCOMPARE(pageView.value(QStringLiteral("pageNonce")).toString(), nonce);
    // Page world cannot see the isolated bridge global.
    QCOMPARE(pageView.value(QStringLiteral("pageSeesBridgeVar")).toString(), QStringLiteral("undefined"));
    // Nor the way to the host, through which it could name any origin.
    QCOMPARE(pageView.value(QStringLiteral("pageSeesNative")).toString(), QStringLiteral("undefined undefined"));
    // Page world sees its own user-script global (sanity check it ran in page world).
    QCOMPARE(pageView.value(QStringLiteral("pageSeesUserscriptVar")).toString(), QStringLiteral("string"));
    // DOM marker set from the isolated world is visible in the page world.
    QCOMPARE(pageView.value(QStringLiteral("pageDomMarker")).toString(), QStringLiteral("set"));
}

QTEST_MAIN(WorldIsolationTest)
#include "tst_world_isolation.moc"
