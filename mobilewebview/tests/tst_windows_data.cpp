#include "enginetest.h"

#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QStandardPaths>
#include <QUuid>

using namespace EngineTesting;

/// What the engine keeps on the disk. The tests go in this order: the first one
/// starts the engine.
class WindowsDataTest : public EngineTest
{
    Q_OBJECT

private slots:
    void whatACrashLeftGoes();
    void privateViewLeavesNothing();
    void engineStartsAgainAfterTheLastView();
    void profileOutlivesItsLastView();
    void privateProfileIsTakenAgainWithoutItsData();
    void privatePagesDoNotWaitForEachOther();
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

void WindowsDataTest::profileOutlivesItsLastView()
{
    QQuickWindow window;
    PageServer server;
    server.setPage("/", "page");
    // Kept in memory only, so it goes when the engine closes the profile.
    QString script = QStringLiteral("document.cookie = 'session=open'; document.cookie");
    for (int i = 0; i < 3; ++i) {
        MobileWebViewBackend backend;
        backend.setStorageName(QStringLiteral("Profile_test_held"));
        attachToWindow(backend, window);
        QVERIFY(loadUrl(backend, server.url("/")));
        QCOMPARE(runJs(backend, script), QStringLiteral("session=open"));
        script = QStringLiteral("document.cookie");
    }
}

void WindowsDataTest::privateProfileIsTakenAgainWithoutItsData()
{
    QQuickWindow window;
    PageServer server;
    server.setPage("/", "page");
    MobileWebViewBackend stays; // and the engine with it
    attachToWindow(stays, window);
    QVERIFY(loadUrl(stays, server.url("/")));

    const QString script = QStringLiteral(
        "const left = document.cookie + localStorage.kept; document.cookie = localStorage.kept = 'kept=1'; left");
    for (const int pauseMs : {0, 40000}) {
        QTest::qWait(pauseMs);
        MobileWebViewBackend backend;
        backend.setOffTheRecord(true);
        attachToWindow(backend, window);
        QVERIFY(loadUrl(backend, server.url("/")));
        QCOMPARE(runJs(backend, script), QStringLiteral("undefined"));
        QCOMPARE(privateFolders().size(), 1);
    }
}

void WindowsDataTest::privatePagesDoNotWaitForEachOther()
{
    QQuickWindow window;
    PageServer server;
    server.setPage("/", "page");
    MobileWebViewBackend stays;
    attachToWindow(stays, window);
    QVERIFY(loadUrl(stays, server.url("/")));

    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < 8; ++i) {
        MobileWebViewBackend backend;
        backend.setOffTheRecord(true);
        attachToWindow(backend, window);
        QVERIFY(loadUrl(backend, server.url("/")));
    }
    QVERIFY2(timer.elapsed() < 8000, qPrintable(QString::number(timer.elapsed())));
}

void WindowsDataTest::clearSiteDataTakesTheCookiesOfTheDomain_data()
{
    QTest::addColumn<QString>("domain");
    QTest::newRow("plain") << QStringLiteral("example.com");
    QTest::newRow("in another script") << QStringLiteral("xn--bcher-kva.example.com");
}

void WindowsDataTest::clearSiteDataTakesTheCookiesOfTheDomain()
{
    QFETCH(QString, domain);
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setOffTheRecord(true);
    attachToWindow(backend, window);
    const auto cookies = [&backend]() { return runJs(backend, QStringLiteral("'cookies: ' + document.cookie")); };
    QVERIFY(loadHtml(backend, QStringLiteral("page"), QUrl(QStringLiteral("http://www.%1/").arg(domain))));
    runJs(backend, QStringLiteral("document.cookie = 'shared=1; Domain=%1; Max-Age=3600'").arg(domain));
    QCOMPARE(cookies(), QStringLiteral("cookies: shared=1"));

    QVERIFY(load(backend, [&]() { backend.clearSiteData(); }));
    QCOMPARE(cookies(), QStringLiteral("cookies: "));
}

QTEST_MAIN(WindowsDataTest)
#include "tst_windows_data.moc"
