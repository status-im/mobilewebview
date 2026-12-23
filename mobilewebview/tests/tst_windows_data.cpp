#include "enginetest.h"

#include <QDir>
#include <QDirIterator>
#include <QStandardPaths>
#include <QUuid>

using namespace EngineTesting;

/// What the engine keeps on the disk. The tests go in this order: the first one
/// starts the engine.
class WindowsDataTest : public EngineTest
{
    Q_OBJECT

private slots:
    void initTestCase();
    void whatACrashLeftGoes();
    void privateViewLeavesNothing();
    void engineStartsAgainAfterTheLastView();
    void clearSiteDataTakesTheCookiesOfTheDomain_data();
    void clearSiteDataTakesTheCookiesOfTheDomain();
};

namespace {

QDir dataFolder()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/WebView2"));
}

QDir engineFolder()
{
    return QDir(dataFolder().filePath(QStringLiteral("EBWebView")));
}

QStringList privateFolders()
{
    return engineFolder().entryList({QStringLiteral("WV2Profile_otr-*")}, QDir::Dirs);
}

QStringList filesWith(const QByteArray &secret, int *searched)
{
    const QString text = QString::fromLatin1(secret);
    const QByteArray wide(reinterpret_cast<const char *>(text.utf16()), text.size() * 2);
    QDirIterator files(dataFolder().path(), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    QStringList found;
    while (files.hasNext()) {
        QFile file(files.next());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        ++*searched;
        const QByteArray content = file.readAll();
        if (content.contains(secret) || content.contains(wide))
            found.append(file.fileName());
    }
    return found;
}

// It ends a while after its last view.
bool waitForTheEnd()
{
    return QTest::qWaitFor([]() { return !engineFolder().exists(QStringLiteral("lockfile")); }, kTimeoutMs);
}

} // namespace

void WindowsDataTest::initTestCase()
{
    // Gives the engine sites with the names that a test needs.
    qputenv("WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", "--host-resolver-rules=\"MAP *.example.com 127.0.0.1\"");
}

void WindowsDataTest::whatACrashLeftGoes()
{
    QVERIFY(waitForTheEnd()); // of an earlier run
    QVERIFY(engineFolder().mkpath(QStringLiteral("WV2Profile_otr-left/Cache")));
    QVERIFY(engineFolder().mkpath(QStringLiteral("WV2Profile_kept/Cache")));
    QVERIFY(dataFolder().mkpath(QStringLiteral("Downloads/left")));

    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "page");
    QVERIFY(loadUrl(backend, server.url("/")));
    QVERIFY(privateFolders().isEmpty());
    QVERIFY(engineFolder().rmpath(QStringLiteral("WV2Profile_kept/Cache")));
    QVERIFY(!dataFolder().exists(QStringLiteral("Downloads/left")));
}

void WindowsDataTest::privateViewLeavesNothing()
{
    const QByteArray secret = QUuid::createUuid().toByteArray(QUuid::Id128);
    int searched = 0;
    {
        QQuickWindow window;
        MobileWebViewBackend backend;
        backend.setOffTheRecord(true);
        attachToWindow(backend, window);
        PageServer server;
        server.setPage('/' + secret, "<title>" + secret + "</title>", "Set-Cookie: secret=" + secret + "; Max-Age=1000\r\n");
        QVERIFY(loadUrl(backend, server.url('/' + secret)));
        QCOMPARE(runJs(backend, QStringLiteral("localStorage.secret = document.title")), QString::fromLatin1(secret));
        QCOMPARE(privateFolders().size(), 1);
        QCOMPARE(filesWith(secret, &searched), QStringList());
    }
    QVERIFY(waitForTheEnd());
    QTRY_COMPARE(privateFolders(), QStringList());
    QCOMPARE(filesWith(secret, &searched), QStringList());
    QVERIFY(searched > 0);
}

void WindowsDataTest::engineStartsAgainAfterTheLastView()
{
    QVERIFY(waitForTheEnd());
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "page");
    QVERIFY(loadUrl(backend, server.url("/")));
}

void WindowsDataTest::clearSiteDataTakesTheCookiesOfTheDomain_data()
{
    QTest::addColumn<QByteArray>("domain");
    QTest::newRow("plain") << QByteArray("site.example.com");
    QTest::newRow("in another script") << QByteArray("xn--bcher-kva.example.com");
}

void WindowsDataTest::clearSiteDataTakesTheCookiesOfTheDomain()
{
    QFETCH(QByteArray, domain);
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setOffTheRecord(true);
    attachToWindow(backend, window);
    PageServer server;
    const QString host = QStringLiteral("www.") + QString::fromLatin1(domain);
    server.setPage("/login", "page", "Set-Cookie: shared=1; Domain=" + domain + "; Max-Age=3600\r\n");
    server.setPage("/", "page");
    QVERIFY(loadUrl(backend, server.url("/login", host)));
    QVERIFY(loadUrl(backend, server.url("/", host)));
    QCOMPARE(server.lastHeader("/", "cookie"), QByteArray("shared=1"));

    QVERIFY(load(backend, [&]() { backend.clearSiteData(); }));
    QCOMPARE(server.requestCount("/"), 2);
    QCOMPARE(server.lastHeader("/", "cookie"), QByteArray());
}

QTEST_MAIN(WindowsDataTest)
#include "tst_windows_data.moc"
