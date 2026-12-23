#include "enginetest.h"

using namespace EngineTesting;

namespace {

const QUrl kPage(QStringLiteral("https://storage-test.local/index.html"));

QString store(MobileWebViewBackend &backend, const QString &value)
{
    return runJs(backend, QStringLiteral("localStorage.setItem('mwv_key', '%1'); 'ok'").arg(value));
}

QString stored(MobileWebViewBackend &backend)
{
    return runJs(backend, QStringLiteral("localStorage.getItem('mwv_key') || 'nothing'"));
}

} // namespace

class StorageProfilesE2ETest : public EngineTest
{
    Q_OBJECT

private slots:
    void standardProfilePersistsLocalStorageAcrossRecreate();
    void incognitoProfileDoesNotPersistLocalStorageAcrossRecreate();
    void standardProfilesAreIsolatedByStorageName();
    void incognitoIsIsolatedFromStandardProfile();
    void threeSimultaneousProfilesIsolateLocalStorage();
    void newNameInALiveViewSwitchesTheStore();
    void viewForgetsThePageOfTheStoreItLeaves();
    void storeMayChangeOutsideOfAWindow_data();
    void storeMayChangeOutsideOfAWindow();
    void storeMayChangeWhenALoadEnds_data();
    void storeMayChangeWhenALoadEnds();
};

void StorageProfilesE2ETest::threeSimultaneousProfilesIsolateLocalStorage()
{
    // Mirror the app: three backends as siblings in ONE window, stores assigned
    // via property setters before the views are attached to the scene.
    QQuickWindow window;
    MobileWebViewBackend backendA;
    MobileWebViewBackend backendB;
    MobileWebViewBackend backendInco;

    backendA.setStorageName(QStringLiteral("Profile_A"));
    backendB.setStorageName(QStringLiteral("Profile_B"));
    backendInco.setOffTheRecord(true);

    for (MobileWebViewBackend *backend : {&backendA, &backendB, &backendInco}) {
        attachToWindow(*backend, window);
        QVERIFY(loadHtml(*backend, QStringLiteral("storage"), kPage));
    }

    // All writes first, then all reads, as the QML screen does.
    QCOMPARE(store(backendA, QStringLiteral("v-A")), QStringLiteral("ok"));
    QCOMPARE(store(backendB, QStringLiteral("v-B")), QStringLiteral("ok"));
    QCOMPARE(store(backendInco, QStringLiteral("v-INCO")), QStringLiteral("ok"));

    QCOMPARE(stored(backendA), QStringLiteral("v-A"));
    QCOMPARE(stored(backendB), QStringLiteral("v-B"));
    QCOMPARE(stored(backendInco), QStringLiteral("v-INCO"));
}

void StorageProfilesE2ETest::standardProfilePersistsLocalStorageAcrossRecreate()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setStorageName(QStringLiteral("Profile_test_standard"));
    attachToWindow(backend, window);

    QVERIFY(loadHtml(backend, QStringLiteral("storage"), kPage));
    QCOMPARE(store(backend, QStringLiteral("persisted")), QStringLiteral("ok"));

    // Each switch builds a new native view, which loads the page again.
    backend.setOffTheRecord(true);
    backend.setOffTheRecord(false);
    QVERIFY(waitForLoaded(backend));
    QCOMPARE(stored(backend), QStringLiteral("persisted"));
}

void StorageProfilesE2ETest::incognitoProfileDoesNotPersistLocalStorageAcrossRecreate()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setOffTheRecord(true);
    attachToWindow(backend, window);

    QVERIFY(loadHtml(backend, QStringLiteral("storage"), kPage));
    QCOMPARE(store(backend, QStringLiteral("secret")), QStringLiteral("ok"));

    backend.setOffTheRecord(false);
    backend.setOffTheRecord(true);
    QVERIFY(waitForLoaded(backend));
    QCOMPARE(stored(backend), QStringLiteral("nothing"));
}

void StorageProfilesE2ETest::standardProfilesAreIsolatedByStorageName()
{
    QQuickWindow windowA;
    QQuickWindow windowB;
    MobileWebViewBackend backendA;
    MobileWebViewBackend backendB;
    backendA.setStorageName(QStringLiteral("Profile_test_A"));
    backendB.setStorageName(QStringLiteral("Profile_test_B"));
    attachToWindow(backendA, windowA);
    attachToWindow(backendB, windowB);

    QVERIFY(loadHtml(backendA, QStringLiteral("storage"), kPage));
    QCOMPARE(store(backendA, QStringLiteral("from_a")), QStringLiteral("ok"));

    QVERIFY(loadHtml(backendB, QStringLiteral("storage"), kPage));
    QCOMPARE(stored(backendB), QStringLiteral("nothing"));
}

void StorageProfilesE2ETest::incognitoIsIsolatedFromStandardProfile()
{
    QQuickWindow windowStandard;
    QQuickWindow windowIncognito;
    MobileWebViewBackend standardBackend;
    MobileWebViewBackend incognitoBackend;
    standardBackend.setStorageName(QStringLiteral("Profile_test_isolation"));
    incognitoBackend.setOffTheRecord(true);
    attachToWindow(standardBackend, windowStandard);
    attachToWindow(incognitoBackend, windowIncognito);

    QVERIFY(loadHtml(standardBackend, QStringLiteral("storage"), kPage));
    QCOMPARE(store(standardBackend, QStringLiteral("standard")), QStringLiteral("ok"));

    QVERIFY(loadHtml(incognitoBackend, QStringLiteral("storage"), kPage));
    QCOMPARE(stored(incognitoBackend), QStringLiteral("nothing"));
}

void StorageProfilesE2ETest::newNameInALiveViewSwitchesTheStore()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setStorageName(QStringLiteral("Profile_test_first"));
    attachToWindow(backend, window);
    QVERIFY(loadHtml(backend, QStringLiteral("storage"), kPage));
    QCOMPARE(store(backend, QStringLiteral("first")), QStringLiteral("ok"));

    QVERIFY(load(backend, [&]() { backend.setStorageName(QStringLiteral("Profile_test_second")); }));
    QCOMPARE(stored(backend), QStringLiteral("nothing"));

    QVERIFY(load(backend, [&]() { backend.setStorageName(QStringLiteral("Profile_test_first")); }));
    QCOMPARE(stored(backend), QStringLiteral("first"));
}

void StorageProfilesE2ETest::viewForgetsThePageOfTheStoreItLeaves()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setOffTheRecord(true);
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/1", "page");
    server.setPage("/2", "<title>private</title><link rel=icon href=/icon.png>");
    QVERIFY(loadUrl(backend, server.url("/1")));
    QVERIFY(loadUrl(backend, server.url("/2")));
    QTRY_COMPARE(backend.title(), QStringLiteral("private"));
    QTRY_VERIFY(backend.canGoBack());
    QTRY_VERIFY(!backend.favicon().isEmpty());

    // The new view waits for the page.
    server.hold("/2");
    backend.setOffTheRecord(false);
    QTRY_COMPARE(backend.title(), QString());
    QTRY_VERIFY(!backend.canGoBack());
    QTRY_COMPARE(backend.historyItems(), QVariantList());
    QTRY_COMPARE(backend.favicon(), QString());
}

void StorageProfilesE2ETest::storeMayChangeOutsideOfAWindow_data()
{
    QTest::addColumn<bool>("shown");
    QTest::newRow("after a page") << true;
    QTest::newRow("before the first one") << false;
}

void StorageProfilesE2ETest::storeMayChangeOutsideOfAWindow()
{
    QFETCH(bool, shown);
    QQuickWindow window;
    PageServer server;
    server.setPage("/", "page");
    {
        MobileWebViewBackend backend;
        if (shown) {
            attachToWindow(backend, window);
            QVERIFY(loadUrl(backend, server.url("/")));
        } else {
            backend.setParentItem(window.contentItem());
        }

        backend.setParentItem(nullptr);
        QCoreApplication::processEvents();
        backend.setStorageName(QStringLiteral("Profile_test_apart"));
        backend.setOffTheRecord(true);
        attachToWindow(backend, window);
        QVERIFY(loadUrl(backend, server.url("/")));
        QCOMPARE(store(backend, QStringLiteral("secret")), QStringLiteral("ok"));
    }

    for (const QString &name : {QString(), QStringLiteral("Profile_test_apart")}) {
        MobileWebViewBackend standard;
        standard.setStorageName(name);
        attachToWindow(standard, window);
        QVERIFY(loadUrl(standard, server.url("/")));
        QCOMPARE(stored(standard), QStringLiteral("nothing"));
    }
}

void StorageProfilesE2ETest::storeMayChangeWhenALoadEnds_data()
{
    QTest::addColumn<bool>("byTitle");
    QTest::newRow("loading") << false;
    QTest::newRow("title") << true;
}

void StorageProfilesE2ETest::storeMayChangeWhenALoadEnds()
{
    QFETCH(bool, byTitle);
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "<title>page</title>");

    // The view goes while it tells about its page.
    const auto change = [&]() {
        if (byTitle ? !backend.title().isEmpty() : !backend.loading())
            backend.setOffTheRecord(true);
    };
    connect(&backend, &MobileWebViewBackend::titleChanged, &backend, change);
    connect(&backend, &MobileWebViewBackend::loadingChanged, &backend, change);
    bool early = false;
    connect(&backend, &MobileWebViewBackend::loadedChanged, &backend, [&]() {
        early = early || (backend.loaded() && backend.offTheRecord() && server.requestCount("/") < 2);
    });

    backend.loadUrl(server.url("/"));
    QTRY_COMPARE_WITH_TIMEOUT(server.requestCount("/"), 2, kTimeoutMs);
    QTRY_VERIFY_WITH_TIMEOUT(backend.loaded() && !backend.loading(), kTimeoutMs);
    QCOMPARE(backend.title(), QStringLiteral("page"));
    QVERIFY(!early);
}

QTEST_MAIN(StorageProfilesE2ETest)
#include "tst_storage_profiles.moc"
