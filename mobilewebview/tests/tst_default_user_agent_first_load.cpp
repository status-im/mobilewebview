#include "enginetest.h"

using namespace EngineTesting;

// Its own executable: the default User-Agent is cached per process, and this
// test needs the first view of a fresh process.
class DefaultUserAgentFirstLoadTest : public EngineTest
{
    Q_OBJECT

private slots:
    void firstRequestCarriesTheOverrideBuiltFromTheDefault();
    void userAgentStaysKnown();
};

void DefaultUserAgentFirstLoadTest::firstRequestCarriesTheOverrideBuiltFromTheDefault()
{
    PageServer server;
    server.setPage("/", "ok");

    MobileWebViewBackend backend;
    QVERIFY(backend.defaultHttpUserAgent().isEmpty());

    // What a host like Status does: build the override from the engine default.
    connect(&backend, &MobileWebViewBackend::defaultHttpUserAgentChanged, &backend, [&backend]() {
        backend.setHttpUserAgent(backend.defaultHttpUserAgent() + QStringLiteral(" Probe/1"));
    });
    backend.setUrl(server.url("/"));

    QQuickWindow window;
    attachToWindow(backend, window);

    QTRY_COMPARE_WITH_TIMEOUT(server.requestCount("/"), 1, kTimeoutMs);
    const QByteArray agent = server.lastHeader("/", "user-agent");
    QVERIFY2(agent.endsWith(" Probe/1"), agent.constData());
    QVERIFY2(agent.contains("AppleWebKit/"), agent.constData());
}

void DefaultUserAgentFirstLoadTest::userAgentStaysKnown()
{
    const MobileWebViewBackend backend;
    QVERIFY(!backend.defaultHttpUserAgent().isEmpty());
}

QTEST_MAIN(DefaultUserAgentFirstLoadTest)
#include "tst_default_user_agent_first_load.moc"
