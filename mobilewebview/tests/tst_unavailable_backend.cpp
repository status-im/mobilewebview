#include <QtTest/QtTest>

#include <QDir>
#include <QSignalSpy>

#include "MobileWebView/mobilewebviewbackend.h"
#include "MobileWebView/mobilewebviewcapabilities.h"

// The backend of a system without an engine: a host that did not ask
// isAvailable() first must still get an answer to everything it waits for.
class UnavailableBackendTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void saysSoBeforeAViewExists();
    void loadNeverStarts();
    void javaScriptAnswersWithAnError();
    void snapshotAnswersWithAFailure();
    void clearingCompletes();
    void acceptedDownloadIsInterrupted();
};

void UnavailableBackendTest::init()
{
    QTest::failOnWarning();
}

static void expectCreationWarning()
{
    QTest::ignoreMessage(QtWarningMsg,
                         "MobileWebViewBackend: no web engine on this system, pages will not load");
}

void UnavailableBackendTest::saysSoBeforeAViewExists()
{
    QVERIFY(!MobileWebViewCapabilities::isAvailable());
    QVERIFY(!MobileWebViewCapabilities::isFindSupported());
    QVERIFY(!MobileWebViewCapabilities::hasNativeFindPanel());
    QVERIFY(!MobileWebViewCapabilities::isClearSiteDataSupported());
    QVERIFY(!MobileWebViewCapabilities::isInPageMediaPlaybackSupported());
    QVERIFY(!MobileWebViewCapabilities::isPdfViewerSupported());
    QVERIFY(!MobileWebViewCapabilities::isPlayingAudioSupported());
    QVERIFY(!MobileWebViewCapabilities::isStateRestoreSupported());
    QVERIFY(!MobileWebViewCapabilities::isTerminateRendererSupported());

    MobileWebViewCapabilities singleton;
    QVERIFY(!singleton.available());
}

void UnavailableBackendTest::loadNeverStarts()
{
    expectCreationWarning();
    MobileWebViewBackend backend;
    QSignalSpy loadingSpy(&backend, &MobileWebViewBackend::loadingChanged);
    QSignalSpy loadedSpy(&backend, &MobileWebViewBackend::loadedChanged);

    QTest::ignoreMessage(QtWarningMsg, "MobileWebViewBackend: Failed to install message bridge");
    backend.setUrl(QUrl(QStringLiteral("https://example.com/")));

    QCoreApplication::processEvents();
    QCOMPARE(loadingSpy.count(), 0);
    QCOMPARE(loadedSpy.count(), 0);
    QCOMPARE(backend.url(), QUrl(QStringLiteral("https://example.com/")));
}

void UnavailableBackendTest::javaScriptAnswersWithAnError()
{
    expectCreationWarning();
    MobileWebViewBackend backend;
    QSignalSpy resultSpy(&backend, &MobileWebViewBackend::javaScriptResult);

    backend.runJavaScript(QStringLiteral("1 + 1"));

    QTRY_COMPARE(resultSpy.count(), 1);
    QVERIFY(resultSpy.at(0).at(0).value<QVariant>().isNull());
    QCOMPARE(resultSpy.at(0).at(1).toString(), QStringLiteral("No web engine on this system"));
}

void UnavailableBackendTest::snapshotAnswersWithAFailure()
{
    expectCreationWarning();
    MobileWebViewBackend backend;
    QSignalSpy snapshotSpy(&backend, &MobileWebViewBackend::snapshotReady);

    backend.requestSnapshot();

    QTRY_COMPARE(snapshotSpy.count(), 1);
    QCOMPARE(snapshotSpy.at(0).at(1).toBool(), false);
}

void UnavailableBackendTest::clearingCompletes()
{
    expectCreationWarning();
    MobileWebViewBackend backend;
    QSignalSpy completedSpy(&backend, &MobileWebViewBackend::clearProfileDataCompleted);

    QTest::ignoreMessage(QtWarningMsg,
                         "MobileWebViewBackend::clearProfileData: no native view set up; ignoring");
    backend.clearProfileData();

    QTRY_COMPARE(completedSpy.count(), 1);
    QVERIFY(!backend.clearing());
}

void UnavailableBackendTest::acceptedDownloadIsInterrupted()
{
    expectCreationWarning();
    MobileWebViewBackend backend;
    // The download deletes itself once it is over: keep its last state.
    QList<MobileWebViewDownload::State> finished;
    connect(&backend, &MobileWebViewBackend::downloadRequested, &backend,
            [&finished](MobileWebViewDownload *download) {
                connect(download, &MobileWebViewDownload::finished, download,
                        [&finished, download]() { finished.append(download->state()); });
                download->accept(QDir::tempPath() + QStringLiteral("/mwv-never-written"));
            });

    backend.downloadUrl(QUrl(QStringLiteral("https://example.com/file.zip")));

    QTRY_COMPARE(finished, QList{MobileWebViewDownload::State::Interrupted});
}

QTEST_MAIN(UnavailableBackendTest)
#include "tst_unavailable_backend.moc"
