#include <QtTest/QtTest>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QQuickView>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QVariantMap>

#include "MobileWebView/mobilewebviewbackend.h"
#include "MobileWebView/mobilewebviewcapabilities.h"
#include "MobileWebView/mobilewebviewdownload.h"
#include "../src/common/mobilewebviewbackend_p.h"
#include "../src/common/snapshotimageprovider.h"
#include "../src/common/snapshotitem.h"
#include "../src/common/userscript_utils.h"
#include "../src/common/webchanneltransport.h"
#include "../src/darwin/navigationdelegate.h"
#include "../src/darwin/origin_utils.h"
#include "../src/darwin/script_utils.h"
#include "../src/darwin/userscripts.h"

#if defined(Q_OS_MACOS) || defined(Q_OS_IOS)

class FakeBackendPrivate final : public MobileWebViewBackendPrivate
{
public:
    explicit FakeBackendPrivate(MobileWebViewBackend *q)
        : MobileWebViewBackendPrivate(q)
    {
    }

    bool initNativeView() override
    {
        ++initNativeViewCalls;
        return true;
    }

    void destroyNativeView() override { ++destroyNativeViewCalls; }

    void loadUrlImpl(const QUrl &url) override
    {
        ++loadUrlCalls;
        lastLoadedUrl = url;
    }

    void loadFileUrlImpl(const QString &fileUrl, const QString &readAccessDirUrl) override
    {
        ++loadFileUrlCalls;
        lastLoadedFileText = fileUrl;
        lastLoadedFileUrl = QUrl(fileUrl);
        lastFileReadAccessUrl = QUrl(readAccessDirUrl);
    }

    void loadHtmlImpl(const QString &html, const QUrl &baseUrl) override
    {
        ++loadHtmlCalls;
        lastHtml = html;
        lastHtmlBaseUrl = baseUrl;
    }

    void goBackImpl() override { ++goBackCalls; }
    void goForwardImpl() override { ++goForwardCalls; }
    void goBackOrForwardImpl(int offset) override
    {
        ++goBackOrForwardCalls;
        lastGoBackOrForwardOffset = offset;
    }
    void reloadImpl() override { ++reloadCalls; }
    void reloadAndBypassCacheImpl() override { ++reloadAndBypassCacheCalls; }
    void stopImpl() override { ++stopCalls; }
    void clearHistoryImpl() override { ++clearHistoryCalls; }
    void terminateRendererImpl() override { ++terminateRendererCalls; }
    void restoreStateImpl(const QByteArray &state) override
    {
        ++restoreStateCalls;
        lastRestoredState = state;
    }
    void clearHttpCacheImpl(std::function<void()> completion) override
    {
        ++clearHttpCacheCalls;
        if (completion) {
            completion();
        }
    }
    void deleteAllCookiesImpl(std::function<void()> completion) override
    {
        ++deleteAllCookiesCalls;
        if (completion) {
            completion();
        }
    }
    void clearDomStorageImpl(std::function<void()> completion) override
    {
        ++clearDomStorageCalls;
        if (completion) {
            completion();
        }
    }

    void clearSiteDataImpl(const QString &origin, std::function<void()> completion) override
    {
        ++clearSiteDataCalls;
        lastClearSiteDataOrigin = origin;
        if (completion) {
            completion();
        }
    }

    bool clearSiteDataSupportedImpl() const override { return clearSiteDataSupportedValue; }

    bool findSupportedImpl() const override { return findSupportedValue; }

    bool hasNativeFindPanelImpl() const override { return hasNativeFindPanelValue; }

    bool inPageMediaPlaybackSupportedImpl() const override
    {
        return inPageMediaPlaybackSupportedValue;
    }

    bool pdfViewerSupportedImpl() const override { return pdfViewerSupportedValue; }

    bool readsContentUrisImpl() const override { return readsContentUrisValue; }

    void evaluateJavaScript(const QString &script) override
    {
        ++evaluateCalls;
        lastScript = script;
    }

    void updateNativeGeometry(const QRectF &rect) override
    {
        ++updateGeometryCalls;
        lastGeometry = rect;
    }

    void updateNativeVisibility(bool visible) override
    {
        ++updateVisibilityCalls;
        lastVisible = visible;
    }

    bool installBridgeImpl(const QString &ns, const QStringList &origins,
                           const QString &invokeKey, const QString &webChannelScriptPath) override
    {
        ++installBridgeCalls;
        lastBridgeNs = ns;
        lastBridgeOrigins = origins;
        lastBridgeInvokeKey = invokeKey;
        lastBridgeScriptPath = webChannelScriptPath;
        return installBridgeResult;
    }

    void postMessageToJavaScript(const QString &json) override
    {
        ++postMessageCalls;
        lastPostedJson = json;
    }

    void setupNativeViewImpl() override
    {
        ++setupNativeViewCalls;
        m_nativeViewSetup = true;
    }

    void updateAllowedOriginsImpl(const QStringList &origins) override
    {
        ++updateAllowedOriginsCalls;
        lastAllowedOrigins = origins;
    }

    // updateInteractionEnabled / setZoomFactorImpl / find-in-page methods:
    // base-class defaults (no-ops) — not probed by these tests.
    void setHttpUserAgentImpl(const QString &userAgent) override
    {
        ++setHttpUserAgentCalls;
        lastHttpUserAgent = userAgent;
    }

    void captureSnapshotImpl(quint64 requestId) override
    {
        ++freezeCaptureCalls;
        lastFreezeCaptureRequestId = requestId;
    }

    void startDownloadImpl(quint64 downloadId, const QUrl &url,
                           const QString &destinationPath) override
    {
        ++startDownloadCalls;
        lastStartDownloadId = downloadId;
        lastStartDownloadUrl = url;
        lastStartDownloadDestination = destinationPath;
    }

    void cancelDownloadImpl(quint64 downloadId) override
    {
        ++cancelDownloadCalls;
        lastCancelDownloadId = downloadId;
    }

    void pauseDownloadImpl(quint64 downloadId) override
    {
        if (!pauseSupported) {
            MobileWebViewBackendPrivate::pauseDownloadImpl(downloadId);
            return;
        }
        ++pauseDownloadCalls;
        lastPauseDownloadId = downloadId;
    }

    void resumeDownloadImpl(quint64 downloadId) override
    {
        if (!pauseSupported) {
            MobileWebViewBackendPrivate::resumeDownloadImpl(downloadId);
            return;
        }
        ++resumeDownloadCalls;
        lastResumeDownloadId = downloadId;
    }

    int loadUrlCalls = 0;
    int loadFileUrlCalls = 0;
    int loadHtmlCalls = 0;
    int goBackCalls = 0;
    int goForwardCalls = 0;
    int goBackOrForwardCalls = 0;
    int reloadCalls = 0;
    int reloadAndBypassCacheCalls = 0;
    int stopCalls = 0;
    int clearHistoryCalls = 0;
    int restoreStateCalls = 0;
    int terminateRendererCalls = 0;
    QByteArray lastRestoredState;
    int clearHttpCacheCalls = 0;
    int deleteAllCookiesCalls = 0;
    int clearDomStorageCalls = 0;
    int clearSiteDataCalls = 0;
    bool clearSiteDataSupportedValue = true;
    bool findSupportedValue = true;
    bool hasNativeFindPanelValue = true;
    bool inPageMediaPlaybackSupportedValue = true;
    bool pdfViewerSupportedValue = true;
    bool readsContentUrisValue = false;
    QString lastClearSiteDataOrigin;
    int evaluateCalls = 0;
    int updateGeometryCalls = 0;
    int updateVisibilityCalls = 0;
    int installBridgeCalls = 0;
    int postMessageCalls = 0;
    int setupNativeViewCalls = 0;
    int updateAllowedOriginsCalls = 0;
    int freezeCaptureCalls = 0;
    int initNativeViewCalls = 0;
    int destroyNativeViewCalls = 0;
    int setHttpUserAgentCalls = 0;
    int startDownloadCalls = 0;
    int cancelDownloadCalls = 0;
    int pauseDownloadCalls = 0;
    int resumeDownloadCalls = 0;
    bool pauseSupported = true;
    quint64 lastFreezeCaptureRequestId = 0;
    quint64 lastStartDownloadId = 0;
    quint64 lastCancelDownloadId = 0;
    quint64 lastPauseDownloadId = 0;
    quint64 lastResumeDownloadId = 0;
    QUrl lastStartDownloadUrl;
    QString lastStartDownloadDestination;

    bool lastVisible = false;
    bool installBridgeResult = true;
    int lastGoBackOrForwardOffset = 0;
    QString lastHtml;
    QString lastScript;
    QString lastHttpUserAgent;
    QString lastBridgeNs;
    QString lastBridgeInvokeKey;
    QString lastBridgeScriptPath;
    QString lastPostedJson;
    QStringList lastAllowedOrigins;
    QStringList lastBridgeOrigins;
    QUrl lastLoadedUrl;
    QUrl lastLoadedFileUrl;
    QString lastLoadedFileText;
    QUrl lastFileReadAccessUrl;
    QUrl lastHtmlBaseUrl;
    QRectF lastGeometry;
};

static FakeBackendPrivate *g_lastCreatedPrivate = nullptr;

MobileWebViewBackendPrivate *createPlatformBackend(MobileWebViewBackend *q)
{
    g_lastCreatedPrivate = new FakeBackendPrivate(q);
    return g_lastCreatedPrivate;
}

class MobileWebViewBackendCommonTest : public QObject
{
    Q_OBJECT

private slots:
    void forwardsCallsAndStateChanges();
    void freezeIntentIsSynchronousAndCaptureCompletes();
    void freezeOverlayKeepsCaptureSizeOnResize();
    void freezeOverlayUsesCapturedImageSizeNotCurrentBackend();
    void freezeCancelledBeforeNotifyIgnoresStaleCallback();
    void freezeEmptySnapshotStillHidesNativeView();
    void freezeDoubleSetTrueOnlyCapturesOnce();
    void unfreezeFromFrozenDefersOverlayRemovalAndEmits();
    void lifecycleHooksTriggerNativeCallbacks();
    void bridgeEdgeBranchesAreCovered();
    void navigationDelegateUpdatesStates();
    void updateUrlStateRefreshesAllowedOriginsOnCrossOriginNavigation();
    void updateUrlStateKeepsAllowedOriginsOnSameOriginNavigation();
    void updateUrlStateAtNavigationStartRefreshesOriginsBeforeFinish();
    void stopGoesBackToThePageOnShow();
    void scriptLeavesThePageOnShow();
    void hostOriginsHoldWhateverTheViewOpens();
    void hostOriginsHoldForAChannelSetBeforeOrAfter();
    void hostOriginsMayBePatterns();
    void hostBridgeSurvivesStoreRecreate();
    void hostBridgeWaitsForTheNativeView();
    void newHostOriginsReachTheNativeView();
    void pageOffTheHostOriginsCanStillSave();
    void messagesReachOnlyPagesOfHostOrigins();
    void messagesReachListedLocalPages();
    void withoutHostOriginsThePageOnShowUsesTheBridge();
    void withoutHostOriginsTheChannelFollowsThePage();
    void parseUserScriptsCoversVariants();
    void escapeJsonForJsEscapesRequiredCharacters();
    void extractOriginFromFrameInfoHandlesNull();
    void requestSnapshotCompletesAndRegistersProviderImage();
    void requestSnapshotNullImageFails();
    void requestSnapshotScalesToTargetSize();
    void requestSnapshotScalesLogicalSizeByWindowDevicePixelRatio();
    void freezeAndRequestSnapshotAreIndependent();
    void offTheRecordChangeRecreatesNativeViewAndReloadsCurrentUrl();
    void loadUrlContentSurvivesStoreRecreate();
    void loadFileUrlRejectsNonFileUrls();
    void loadFileUrlDefaultsReadAccessToOwnDirectory();
    void loadFileUrlContentSurvivesStoreRecreateAsFileLoad();
    void loadFileUrlReplayDroppedAfterNavigatingAwayFromFile();
    void loadFileUrlReplayedWhenTheViewIsBackAtTheFile_data();
    void loadFileUrlReplayedWhenTheViewIsBackAtTheFile();
    void loadFileUrlReplayedUnderTheGrantOfTheFileOnShow();
    void loadFileUrlRefusesAGrantThatDoesNotCoverTheFile();
    void loadFileUrlTakesContentUrisWhereThePlatformReadsThem();
    void loadFileUrlContentPreviewReplaysAsFileLoadAfterAFragmentChange();
    void loadFileUrlHandsTheContentUriOverAsItWasNamed();
    void loadFileUrlAgreesWithTheSharedReadGrantCases();
    void loadHtmlContentSurvivesStoreRecreate();
    void offTheRecordSameValueDoesNotRecreateNativeView();
    void storageNameChangeRecreatesNativeViewInStandardMode();
    void storageNameChangeIgnoredInIncognitoMode();
    void recreateReinstallsBridgeAndPreservesUserScripts();
    void httpUserAgentDefaultsEmptyAndAppliesWithoutRecreate();
    void httpUserAgentSurvivesStoreRecreate();
    void defaultHttpUserAgentComesFromPlatformNotOverride();
    void downloadUrlEmitsRequestedAndAcceptStartsTransfer();
    void downloadUrlEchoesTokenOnRequested();
    void downloadCancelFromRequestedDoesNotStartTransfer();
    void downloadProgressAndCompletionReachTerminalState();
    void downloadRejectsBlobAndDataSchemes();
    void downloadCancelledOnProfileSwitch();
    void beginInlineDownloadAcceptWritesFile();
    void downloadPauseResumeInvokesPlatform();
    void downloadPauseUnsupportedInterrupts();
    void downloadRetryEmitsNewRequest();
    void downloadRetryInlineEmitsNewRequest();
    void inPageMediaPlaybackSupportedReflectsPlatformImpl();
    void inPageMediaPlaybackSupportedIsReadableWithoutABackend();
    void pdfViewerSupportedReflectsPlatformImpl();
    void pdfViewerSupportedIsReadableWithoutABackend();
    void findCapabilitiesReflectPlatformImpl();
    void findCapabilitiesAreReadableWithoutABackend();
    void clearSiteDataSupportedReflectsPlatformImpl();
    void clearSiteDataSupportedIsReadableWithoutABackend();
    void restoreStateBeforeSetupReplacesInitialLoad();
    void restoreStateOnLiveViewAppliesNow();
    void saveStateReturnsNewestState();
    void restoreStateOnLiveViewWaitsForPlatform();
    void clearHistoryDropsSavedState();
    void loadAfterPendingRestoreWins();
    void renderProcessGoneEmitsAndEndsPageActivity();
    void playingAudioNotifiesOnChangeOnly();
    void terminateRendererReachesThePlatform();
    void dropCapabilitiesAreReadableWithoutABackend();
};

void MobileWebViewBackendCommonTest::forwardsCallsAndStateChanges()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);

    auto *d = g_lastCreatedPrivate;
    QSignalSpy urlSpy(&backend, &MobileWebViewBackend::urlChanged);
    QSignalSpy loadingSpy(&backend, &MobileWebViewBackend::loadingChanged);
    QSignalSpy loadedSpy(&backend, &MobileWebViewBackend::loadedChanged);
    QSignalSpy userScriptsSpy(&backend, &MobileWebViewBackend::userScriptsChanged);
    QSignalSpy nsSpy(&backend, &MobileWebViewBackend::webChannelNamespaceChanged);
    QSignalSpy webChannelSpy(&backend, &MobileWebViewBackend::webChannelChanged);
    QSignalSpy historyItemsSpy(&backend, &MobileWebViewBackend::historyItemsChanged);
    QSignalSpy historyIndexSpy(&backend, &MobileWebViewBackend::currentHistoryIndexChanged);

    backend.setUrl(QUrl(QStringLiteral("https://example.com/path")));
    QCOMPARE(backend.url().toString(), QStringLiteral("https://example.com/path"));
    QCOMPARE(urlSpy.count(), 1);
    QCOMPARE(d->loadUrlCalls, 1);
    QCOMPARE(d->lastLoadedUrl.toString(), QStringLiteral("https://example.com/path"));
    QCOMPARE(d->lastAllowedOrigins, QStringList{QStringLiteral("https://example.com")});
    QCOMPARE(d->updateAllowedOriginsCalls, 1);
    QCOMPARE(d->installBridgeCalls, 1);

    backend.loadHtml(QStringLiteral("<html/>"), QUrl(QStringLiteral("https://base.example")));
    QCOMPARE(d->loadHtmlCalls, 1);
    QCOMPARE(d->lastHtml, QStringLiteral("<html/>"));
    QCOMPARE(d->lastHtmlBaseUrl.toString(), QStringLiteral("https://base.example"));

    backend.goBack();
    backend.goForward();
    backend.goBackOrForward(-2);
    backend.reload();
    backend.stop();
    backend.clearHistory();
    QCOMPARE(d->goBackCalls, 1);
    QCOMPARE(d->goForwardCalls, 1);
    QCOMPARE(d->goBackOrForwardCalls, 1);
    QCOMPARE(d->lastGoBackOrForwardOffset, -2);
    QCOMPARE(d->reloadCalls, 1);
    QCOMPARE(d->stopCalls, 1);
    QCOMPARE(d->clearHistoryCalls, 1);

    d->m_nativeViewSetup = true;
    QSignalSpy clearingSpy(&backend, &MobileWebViewBackend::clearingChanged);
    QSignalSpy clearHttpCacheCompletedSpy(&backend, &MobileWebViewBackend::clearHttpCacheCompleted);
    QSignalSpy deleteAllCookiesCompletedSpy(&backend, &MobileWebViewBackend::deleteAllCookiesCompleted);
    QSignalSpy clearDomStorageCompletedSpy(&backend, &MobileWebViewBackend::clearDomStorageCompleted);
    QSignalSpy clearSiteDataCompletedSpy(&backend, &MobileWebViewBackend::clearSiteDataCompleted);
    QSignalSpy clearProfileDataCompletedSpy(&backend, &MobileWebViewBackend::clearProfileDataCompleted);

    backend.clearHttpCache();
    QCOMPARE(clearHttpCacheCompletedSpy.count(), 1);
    QCOMPARE(backend.clearing(), false);

    backend.deleteAllCookies();
    QCOMPARE(deleteAllCookiesCompletedSpy.count(), 1);
    QCOMPARE(backend.clearing(), false);

    backend.clearDomStorage();
    QCOMPARE(clearDomStorageCompletedSpy.count(), 1);
    QCOMPARE(backend.clearing(), false);

    backend.clearSiteData();
    QCOMPARE(clearSiteDataCompletedSpy.count(), 1);
    QCOMPARE(backend.clearing(), false);

    backend.clearProfileData();
    QCOMPARE(clearProfileDataCompletedSpy.count(), 1);
    QCOMPARE(backend.clearing(), false);

    backend.reloadAndBypassCache();
    QCOMPARE(d->clearHttpCacheCalls, 2); // once + clearProfileData
    QCOMPARE(d->deleteAllCookiesCalls, 2); // once + clearProfileData
    QCOMPARE(d->clearDomStorageCalls, 2); // once + clearProfileData
    QCOMPARE(d->clearSiteDataCalls, 1);
    QCOMPARE(d->lastClearSiteDataOrigin, QStringLiteral("https://example.com"));
    // clearSiteData auto-reloads, plus the explicit reloadAndBypassCache call
    QCOMPARE(d->reloadAndBypassCacheCalls, 2);

    QVariantList historyItems{
        QVariantMap{
            {QStringLiteral("url"), QStringLiteral("https://example.com/1")},
            {QStringLiteral("title"), QStringLiteral("Page 1")}
        },
        QVariantMap{
            {QStringLiteral("url"), QStringLiteral("https://example.com/2")},
            {QStringLiteral("title"), QStringLiteral("Page 2")}
        }
    };
    backend.setHistoryState(historyItems, 1);
    QCOMPARE(historyItemsSpy.count(), 1);
    QCOMPARE(historyIndexSpy.count(), 1);
    QCOMPARE(backend.historyItems(), historyItems);
    QCOMPARE(backend.currentHistoryIndex(), 1);

    backend.runJavaScript(QStringLiteral("1 + 1"));
    QCOMPARE(d->evaluateCalls, 1);
    QCOMPARE(d->lastScript, QStringLiteral("1 + 1"));

    backend.setLoadingState(true);
    backend.setLoadedState(true);
    QCOMPARE(loadingSpy.count(), 1);
    QCOMPARE(loadedSpy.count(), 1);
    QCOMPARE(backend.loading(), true);
    QCOMPARE(backend.loaded(), true);

    backend.setUserScripts(QVariantList{QStringLiteral(":/script1.js")});
    QCOMPARE(userScriptsSpy.count(), 1);
    QCOMPARE(backend.userScripts().size(), 1);

    backend.setWebChannelNamespace(QStringLiteral("custom"));
    QCOMPARE(nsSpy.count(), 1);
    QCOMPARE(backend.webChannelNamespace(), QStringLiteral("custom"));

    const bool bridgeInstalled = backend.installMessageBridge(
        QStringLiteral("bridgeNs"),
        {QStringLiteral("https://allowed.example")},
        QStringLiteral("invoke"),
        QStringLiteral(":/qwebchannel.js"));
    QVERIFY(bridgeInstalled);
    QCOMPARE(d->lastBridgeNs, QStringLiteral("bridgeNs"));
    QCOMPARE(d->lastBridgeOrigins, QStringList({QStringLiteral("https://*"), QStringLiteral("http://*")}));
    QCOMPARE(d->lastBridgeInvokeKey, QStringLiteral("invoke"));
    QCOMPARE(d->lastBridgeScriptPath, QStringLiteral(":/qwebchannel.js"));

    QWebChannel channel;
    backend.setWebChannel(&channel);
    QCOMPARE(backend.webChannel(), &channel);
    QCOMPARE(webChannelSpy.count(), 1);
    backend.setWebChannel(&channel); // no-op branch
    QCOMPARE(webChannelSpy.count(), 1);
    QVERIFY(d->m_transport != nullptr);

    backend.updateUrlState(QUrl(QStringLiteral("https://allowed.example/")));
    d->m_transport->sendMessage(QJsonObject{{QStringLiteral("ping"), 1}});
    QCOMPARE(d->postMessageCalls, 1);
    QCOMPARE(d->lastPostedJson, QStringLiteral("{\"ping\":1}"));
}

void MobileWebViewBackendCommonTest::freezeIntentIsSynchronousAndCaptureCompletes()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);

    using FS = MobileWebViewBackendPrivate::FreezeState;
    QSignalSpy freezeSpy(&backend, &MobileWebViewBackend::freezeChanged);

    backend.setFreeze(true);
    QCOMPARE(freezeSpy.count(), 1);
    QCOMPARE(backend.freeze(), true);
    QCOMPARE(d->m_freeze->state(), FS::Capturing);
    QCOMPARE(d->freezeCaptureCalls, 1);
    QCOMPARE(d->lastFreezeCaptureRequestId, d->m_freeze->freezeRequestId());

    QImage img(2, 2, QImage::Format_ARGB32);
    img.fill(QColor(Qt::red));
    d->notifySnapshotReady(d->m_freeze->freezeRequestId(), img);

    QCOMPARE(d->m_freeze->state(), FS::Capturing);
    QVERIFY(d->m_snapshotItem != nullptr);
    QTRY_COMPARE(d->m_freeze->state(), FS::Frozen);
    QCOMPARE(d->freezeCaptureCalls, 1);
    QCOMPARE(backend.freeze(), true);
    QCOMPARE(freezeSpy.count(), 1);
}

void MobileWebViewBackendCommonTest::freezeOverlayKeepsCaptureSizeOnResize()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);

    backend.setWidth(200);
    backend.setHeight(100);
    backend.setFreeze(true);

    QImage img(200, 100, QImage::Format_ARGB32);
    img.fill(QColor(Qt::red));
    d->notifySnapshotReady(d->m_freeze->freezeRequestId(), img);

    QVERIFY(d->m_snapshotItem != nullptr);
    QCOMPARE(d->m_snapshotItem->width(), 200.0);
    QCOMPARE(d->m_snapshotItem->height(), 100.0);

    backend.setWidth(100);
    backend.setHeight(50);
    QCOMPARE(d->m_snapshotItem->width(), 200.0);
    QCOMPARE(d->m_snapshotItem->height(), 100.0);

    backend.setWidth(400);
    backend.setHeight(200);
    QCOMPARE(d->m_snapshotItem->width(), 200.0);
    QCOMPARE(d->m_snapshotItem->height(), 100.0);
}

void MobileWebViewBackendCommonTest::freezeOverlayUsesCapturedImageSizeNotCurrentBackend()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);

    backend.setWidth(200);
    backend.setHeight(100);
    backend.setFreeze(true);
    const quint64 rid = d->m_freeze->freezeRequestId();

    // Simulate a resize while async snapshot capture is still in flight.
    backend.setWidth(50);
    backend.setHeight(25);

    QImage img(200, 100, QImage::Format_ARGB32);
    img.fill(QColor(Qt::red));
    d->notifySnapshotReady(rid, img);

    QVERIFY(d->m_snapshotItem != nullptr);
    QCOMPARE(d->m_snapshotItem->width(), 200.0);
    QCOMPARE(d->m_snapshotItem->height(), 100.0);
}

void MobileWebViewBackendCommonTest::freezeCancelledBeforeNotifyIgnoresStaleCallback()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);

    using FS = MobileWebViewBackendPrivate::FreezeState;
    QSignalSpy freezeSpy(&backend, &MobileWebViewBackend::freezeChanged);

    backend.setFreeze(true);
    const quint64 rid = d->m_freeze->freezeRequestId();
    QCOMPARE(d->m_freeze->state(), FS::Capturing);

    backend.setFreeze(false);
    QCOMPARE(d->m_freeze->state(), FS::Idle);
    QCOMPARE(freezeSpy.count(), 2);

    QImage img(1, 1, QImage::Format_ARGB32);
    img.fill(Qt::blue);
    d->notifySnapshotReady(rid, img);

    QCOMPARE(d->m_freeze->state(), FS::Idle);
    QVERIFY(d->m_snapshotItem == nullptr);
}

void MobileWebViewBackendCommonTest::freezeEmptySnapshotStillHidesNativeView()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);

    using FS = MobileWebViewBackendPrivate::FreezeState;
    QSignalSpy freezeSpy(&backend, &MobileWebViewBackend::freezeChanged);

    backend.setFreeze(true);
    QCOMPARE(freezeSpy.count(), 1);

    QTest::ignoreMessage(QtWarningMsg, "MobileWebViewBackend: freeze snapshot failed or empty");
    d->notifySnapshotReady(d->m_freeze->freezeRequestId(), QImage());

    QCOMPARE(d->m_freeze->state(), FS::Frozen);
    QCOMPARE(backend.freeze(), true);
    QCOMPARE(freezeSpy.count(), 1);

    backend.setFreeze(false);
    QCOMPARE(d->m_freeze->state(), FS::Idle);
    QCOMPARE(backend.freeze(), false);
    QCOMPARE(freezeSpy.count(), 2);
}

void MobileWebViewBackendCommonTest::freezeDoubleSetTrueOnlyCapturesOnce()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);

    backend.setFreeze(true);
    backend.setFreeze(true);
    QCOMPARE(d->freezeCaptureCalls, 1);
}

void MobileWebViewBackendCommonTest::unfreezeFromFrozenDefersOverlayRemovalAndEmits()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);

    using FS = MobileWebViewBackendPrivate::FreezeState;
    QSignalSpy freezeSpy(&backend, &MobileWebViewBackend::freezeChanged);

    backend.setFreeze(true);
    QCOMPARE(freezeSpy.count(), 1);

    QImage img(2, 2, QImage::Format_ARGB32);
    img.fill(QColor(Qt::red));
    d->notifySnapshotReady(d->m_freeze->freezeRequestId(), img);

    QVERIFY(d->m_snapshotItem != nullptr);
    QTRY_COMPARE(d->m_freeze->state(), FS::Frozen);

    QPointer<QQuickItem> overlay(d->m_snapshotItem);
    backend.setFreeze(false);

    QCOMPARE(d->m_freeze->state(), FS::Idle);
    QCOMPARE(d->m_snapshotItem, nullptr);
    QCOMPARE(backend.freeze(), false);
    QCOMPARE(freezeSpy.count(), 2);

    QTRY_VERIFY(overlay.isNull());
}

void MobileWebViewBackendCommonTest::lifecycleHooksTriggerNativeCallbacks()
{
    g_lastCreatedPrivate = nullptr;
    QQuickWindow window;
    window.setGeometry(0, 0, 320, 240);

    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;

    backend.setParentItem(window.contentItem());
    backend.setWidth(200);
    backend.setHeight(120);
    backend.setVisible(true);

    window.show();
    QCoreApplication::processEvents();

    QVERIFY(d->setupNativeViewCalls >= 1);
    QVERIFY(d->updateGeometryCalls >= 1);

    const int visibilityCallsBefore = d->updateVisibilityCalls;
    backend.setVisible(false);
    backend.setVisible(true);
    QCoreApplication::processEvents();
    QVERIFY(d->updateVisibilityCalls >= visibilityCallsBefore);
}

void MobileWebViewBackendCommonTest::bridgeEdgeBranchesAreCovered()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;

    // setupTransport + ensureBridgeInstalled path when channel is set before URL.
    QWebChannel channel;
    backend.setWebChannel(&channel);
    QVERIFY(d->m_transport != nullptr);
    QCOMPARE(d->installBridgeCalls, 1);

    // Public loadUrl() method path.
    backend.loadUrl(QUrl(QStringLiteral("https://public-api.example/path")));
    QCOMPARE(d->loadUrlCalls, 1);

    // updateAllowedOrigins path with existing transport.
    const int originsCallsBefore = d->updateAllowedOriginsCalls;
    backend.updateAllowedOrigins({QStringLiteral("https://allowed.example")});
    QCOMPARE(d->updateAllowedOriginsCalls, originsCallsBefore + 1);

    // Failure branch in ensureBridgeInstalled().
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backendFail;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *dFail = g_lastCreatedPrivate;
    dFail->installBridgeResult = false;
    backendFail.loadHtml(QStringLiteral("<html/>"), QUrl());
    QCOMPARE(dFail->installBridgeCalls, 1);
    QVERIFY(!dFail->m_bridgeInstalled);
}

void MobileWebViewBackendCommonTest::navigationDelegateUpdatesStates()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);

    NavigationDelegate *delegate = [[NavigationDelegate alloc] init];
    delegate.owner = &backend;
    WKWebView *webView = [[WKWebView alloc] initWithFrame:CGRectZero];
    NSError *navError = [NSError errorWithDomain:@"test" code:1 userInfo:nil];

    [delegate webView:webView didStartProvisionalNavigation:nil];
    QCOMPARE(backend.loading(), true);
    QCOMPARE(backend.loaded(), false);

    [delegate webView:webView didCommitNavigation:nil];
    QCOMPARE(backend.loading(), true);
    QCOMPARE(backend.loaded(), false);

    [delegate webView:webView didFinishNavigation:nil];
    QCOMPARE(backend.loading(), false);
    QCOMPARE(backend.loaded(), true);

    [delegate webView:webView didFailNavigation:nil withError:navError];
    QCOMPARE(backend.loading(), false);
    QCOMPARE(backend.loaded(), false);

    [delegate webView:webView didFailProvisionalNavigation:nil withError:navError];
    QCOMPARE(backend.loading(), false);
    QCOMPARE(backend.loaded(), false);

    [webView release];
    [delegate release];
}

void MobileWebViewBackendCommonTest::updateUrlStateRefreshesAllowedOriginsOnCrossOriginNavigation()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);

    auto *d = g_lastCreatedPrivate;
    QSignalSpy urlSpy(&backend, &MobileWebViewBackend::urlChanged);

    backend.setUrl(QUrl(QStringLiteral("https://a.example/path")));
    const int originsCallsBefore = d->updateAllowedOriginsCalls;
    urlSpy.clear();

    backend.updateUrlState(QUrl(QStringLiteral("https://b.example/page")));

    QCOMPARE(backend.url().toString(), QStringLiteral("https://b.example/page"));
    QCOMPARE(urlSpy.count(), 1);
    QCOMPARE(d->updateAllowedOriginsCalls, originsCallsBefore + 1);
    QCOMPARE(d->lastAllowedOrigins, QStringList{QStringLiteral("https://b.example")});
}

void MobileWebViewBackendCommonTest::updateUrlStateAtNavigationStartRefreshesOriginsBeforeFinish()
{
    // Android onPageStarted calls updateUrlState before bridge scripts / QWebChannel connect.
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);

    auto *d = g_lastCreatedPrivate;
    backend.setUrl(QUrl(QStringLiteral("https://duckduckgo.com/?q=opensea")));

    backend.updateUrlState(QUrl(QStringLiteral("https://opensea.io/")));

    QCOMPARE(d->lastAllowedOrigins, QStringList{QStringLiteral("https://opensea.io")});
    QCOMPARE(backend.url().toString(), QStringLiteral("https://opensea.io/"));
}

static const QString kListed = QStringLiteral("https://listed.example");
static const QString kOther = QStringLiteral("https://other.example");

// Whether the host hears a page of this origin.
static bool hears(MobileWebViewBackend &backend, const QString &origin)
{
    QSignalSpy messages(&backend, &MobileWebViewBackend::webMessageReceived);
    backend.receivePageMessage(QStringLiteral("{}"), origin, true);
    return messages.count() == 1;
}

// Whether a message of the host leaves for the page on show.
static bool sends(MobileWebViewBackend &backend)
{
    const int before = g_lastCreatedPrivate->postMessageCalls;
    backend.postMessageToJavaScript(QStringLiteral("{}"));
    return g_lastCreatedPrivate->postMessageCalls == before + 1;
}

void MobileWebViewBackendCommonTest::stopGoesBackToThePageOnShow()
{
    MobileWebViewBackend backend;
    const QUrl shown(kListed + QStringLiteral("/page"));
    const QUrl next(kOther + QStringLiteral("/page"));

    // Nothing is on show yet.
    backend.loadUrl(next);
    backend.stop();
    QCOMPARE(backend.url(), next);

    backend.updateUrlState(shown);
    backend.loadUrl(next);
    backend.stop();
    QCOMPARE(backend.url(), shown);
    QVERIFY(hears(backend, kListed));
    QVERIFY(!hears(backend, kOther));

    // Another part of the page on show is on show too.
    const QUrl part(kListed + QStringLiteral("/page#part"));
    backend.loadUrl(part);
    backend.stop();
    QCOMPARE(backend.url(), part);

    // A view that has lost its renderer shows nothing, nor does a new one.
    g_lastCreatedPrivate->notifyRenderProcessGone(false, true);
    backend.loadUrl(next);
    backend.stop();
    QCOMPARE(backend.url(), next);

    backend.updateUrlState(shown);
    g_lastCreatedPrivate->m_nativeViewSetup = true;
    backend.setOffTheRecord(true);
    backend.loadUrl(next);
    backend.stop();
    QCOMPARE(backend.url(), next);
}

void MobileWebViewBackendCommonTest::scriptLeavesThePageOnShow()
{
    MobileWebViewBackend backend;
    backend.updateUrlState(QUrl(kListed + QStringLiteral("/page")));
    QSignalSpy changes(&backend, &MobileWebViewBackend::urlChanged);

    const QString script = QStringLiteral("go('50% of a?', \"#b\")");
    backend.loadUrl(QUrl(QStringLiteral("javascript:") + script));
    backend.setUrl(QUrl(QStringLiteral("javascript:") + script));

    QCOMPARE(g_lastCreatedPrivate->evaluateCalls, 2);
    QCOMPARE(g_lastCreatedPrivate->lastScript, script);
    QCOMPARE(g_lastCreatedPrivate->loadUrlCalls, 0);
    QCOMPARE(changes.count(), 0);
    QVERIFY(hears(backend, kListed));
}

void MobileWebViewBackendCommonTest::hostOriginsHoldWhateverTheViewOpens()
{
    MobileWebViewBackend backend;
    // A list entry counts however the host spelled it.
    QVERIFY(backend.installMessageBridge(QStringLiteral("qt"), {QStringLiteral("https://Listed.example/")},
                                         QStringLiteral("key")));

    const QUrl other(kOther + QStringLiteral("/page"));
    const std::pair<const char *, std::function<void()>> openings[] = {
        {"nothing opened yet", [] {}},
        {"setUrl", [&] { backend.setUrl(other); }},
        {"loadUrl", [&] { backend.loadUrl(other); }},
        {"loadHtml", [&] { backend.loadHtml(QStringLiteral("<html/>"), other); }},
        {"loadFileUrl", [&] { backend.loadFileUrl(QUrl(QStringLiteral("file:///tmp/page.html"))); }},
        {"a link or a redirect", [&] { backend.updateUrlState(other); }},
    };
    for (const auto &[how, open] : openings) {
        open();
        QVERIFY2(hears(backend, kListed), how);
        QVERIFY2(!hears(backend, kOther), how);
    }

    backend.updateAllowedOrigins({kOther});
    QVERIFY(hears(backend, kOther));
    QVERIFY(!hears(backend, kListed));

    backend.updateAllowedOrigins({});
    QVERIFY(!hears(backend, kOther));
}

void MobileWebViewBackendCommonTest::hostOriginsHoldForAChannelSetBeforeOrAfter()
{
    const QString call = QStringLiteral("{\"invokeKey\":\"key\",\"data\":\"{}\"}");
    for (const bool channelFirst : {true, false}) {
        MobileWebViewBackend backend;
        QWebChannel channel;
        if (channelFirst)
            backend.setWebChannel(&channel);
        backend.setUrl(QUrl(kOther + QStringLiteral("/before")));
        QVERIFY(backend.installMessageBridge(QStringLiteral("qt"), {kListed}, QStringLiteral("key")));
        backend.setUrl(QUrl(kOther + QStringLiteral("/after")));
        if (!channelFirst)
            backend.setWebChannel(&channel);

        QSignalSpy calls(g_lastCreatedPrivate->m_transport, &WebChannelTransport::messageReceived);
        backend.receivePageMessage(call, kOther, true);
        QCOMPARE(calls.count(), 0);
        backend.receivePageMessage(call, kListed, true);
        QCOMPARE(calls.count(), 1);
    }
}

void MobileWebViewBackendCommonTest::hostOriginsMayBePatterns()
{
    MobileWebViewBackend backend;
    QVERIFY(backend.installMessageBridge(QStringLiteral("qt"), {QStringLiteral("https://*.listed.example")},
                                         QStringLiteral("key")));
    QVERIFY(hears(backend, QStringLiteral("https://app.listed.example")));
    QVERIFY(sends(backend));
    QVERIFY(!hears(backend, kOther));
    QVERIFY(!sends(backend));

    // "*" keeps nobody out, a page without an origin included.
    backend.updateAllowedOrigins({QStringLiteral("*")});
    QVERIFY(hears(backend, kOther));
    backend.updateUrlState(QUrl(QStringLiteral("about:blank")));
    QVERIFY(sends(backend));
    QVERIFY(g_lastCreatedPrivate->messageRecipient().isEmpty());
}

void MobileWebViewBackendCommonTest::hostBridgeSurvivesStoreRecreate()
{
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(backend.installMessageBridge(QStringLiteral("ns"), {kListed}, QStringLiteral("key"),
                                         QStringLiteral(":/qwebchannel.js")));
    d->m_nativeViewSetup = true;
    const int installs = d->installBridgeCalls;

    backend.setOffTheRecord(true);

    QCOMPARE(d->installBridgeCalls, installs + 1);
    QCOMPARE(d->lastBridgeNs, QStringLiteral("ns"));
    QCOMPARE(d->lastBridgeInvokeKey, QStringLiteral("key"));
    QCOMPARE(d->lastBridgeScriptPath, QStringLiteral(":/qwebchannel.js"));
    QVERIFY(hears(backend, kListed));
    QVERIFY(!hears(backend, kOther));
}

void MobileWebViewBackendCommonTest::hostBridgeWaitsForTheNativeView()
{
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    d->installBridgeResult = false;
    QVERIFY(!backend.installMessageBridge(QStringLiteral("ns"), {kListed}, QStringLiteral("key"),
                                          QStringLiteral(":/qwebchannel.js")));

    d->installBridgeResult = true;
    backend.setUrl(QUrl(kOther + QStringLiteral("/page")));

    QVERIFY(d->m_bridgeInstalled);
    QCOMPARE(d->lastBridgeNs, QStringLiteral("ns"));
    QCOMPARE(d->lastBridgeInvokeKey, QStringLiteral("key"));
    QCOMPARE(d->lastBridgeScriptPath, QStringLiteral(":/qwebchannel.js"));
    QVERIFY(hears(backend, kListed));
    QVERIFY(!hears(backend, kOther));
}

void MobileWebViewBackendCommonTest::newHostOriginsReachTheNativeView()
{
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(backend.installMessageBridge(QStringLiteral("ns"), {kListed}, QStringLiteral("key")));

    backend.updateAllowedOrigins({QStringLiteral("myapp://ui")});

    QVERIFY(d->lastBridgeOrigins.contains(QStringLiteral("myapp://ui")));
    QCOMPARE(d->lastBridgeNs, QStringLiteral("ns"));
    QCOMPARE(d->lastBridgeInvokeKey, QStringLiteral("key"));
}

void MobileWebViewBackendCommonTest::pageOffTheHostOriginsCanStillSave()
{
    MobileWebViewBackend backend;
    QVERIFY(backend.installMessageBridge(QStringLiteral("qt"), {kListed}, QStringLiteral("key")));
    QSignalSpy downloads(&backend, &MobileWebViewBackend::downloadRequested);
    QSignalSpy messages(&backend, &MobileWebViewBackend::webMessageReceived);

    backend.receivePageMessage(QStringLiteral("{\"mwvDownload\":true,\"url\":\"data:text/plain,hi\","
                                              "\"fileName\":\"note.txt\",\"mimeType\":\"text/plain\","
                                              "\"base64\":\"aGk=\"}"),
                               kOther, true);

    QCOMPARE(downloads.count(), 1);
    QCOMPARE(messages.count(), 0);
}

void MobileWebViewBackendCommonTest::messagesReachOnlyPagesOfHostOrigins()
{
    MobileWebViewBackend backend;
    QVERIFY(backend.installMessageBridge(QStringLiteral("qt"), {kListed}, QStringLiteral("key")));
    QVERIFY(!sends(backend));

    // A page is known by its load or by its first message, whichever comes first.
    backend.updateUrlState(QUrl(kListed + QStringLiteral("/page")));
    QVERIFY(sends(backend));
    QCOMPARE(g_lastCreatedPrivate->messageRecipient(), kListed);

    hears(backend, kOther);
    QVERIFY(!sends(backend));
    hears(backend, kListed);
    QVERIFY(sends(backend));
    backend.updateUrlState(QUrl(kOther + QStringLiteral("/page")));
    QVERIFY(!sends(backend));

    // A page goes by the one that made it.
    backend.updateUrlState(QUrl(QStringLiteral("blob:") + kListed + QStringLiteral("/9c4a")));
    QVERIFY(sends(backend));
    QCOMPARE(g_lastCreatedPrivate->messageRecipient(), kListed);
    backend.updateUrlState(QUrl(QStringLiteral("blob:") + kOther + QStringLiteral("/9c4a")));
    QVERIFY(!sends(backend));

    // Asking for a page does not put it on show.
    backend.loadUrl(QUrl(kListed + QStringLiteral("/page")));
    QVERIFY(!sends(backend));
}

void MobileWebViewBackendCommonTest::messagesReachListedLocalPages()
{
    const QUrl file(QStringLiteral("file:///tmp/page.html"));
    const QUrl own(QStringLiteral("myapp://ui/page.html"));
    MobileWebViewBackend backend;
    QVERIFY(backend.installMessageBridge(QStringLiteral("qt"),
                                         {QStringLiteral("file://"), QStringLiteral("myapp://ui")},
                                         QStringLiteral("key")));

    backend.updateUrlState(file);
    QVERIFY(sends(backend));
    QCOMPARE(g_lastCreatedPrivate->messageRecipient(), QStringLiteral("file://"));
    backend.updateUrlState(own);
    QVERIFY(sends(backend));
    QCOMPARE(g_lastCreatedPrivate->messageRecipient(), QStringLiteral("myapp://"));
    backend.updateUrlState(QUrl(QStringLiteral("myapp://other/page.html")));
    QVERIFY(!sends(backend));

    backend.updateAllowedOrigins({kListed});
    for (const QUrl &page : {file, own, QUrl(QStringLiteral("about:blank"))}) {
        backend.updateUrlState(page);
        QVERIFY2(!sends(backend), qPrintable(page.toString()));
    }
}

void MobileWebViewBackendCommonTest::withoutHostOriginsThePageOnShowUsesTheBridge()
{
    MobileWebViewBackend backend;
    QWebChannel channel;
    backend.setWebChannel(&channel);
    QVERIFY(hears(backend, kOther));
    QVERIFY(sends(backend));

    backend.setUrl(QUrl(kListed + QStringLiteral("/page")));
    QVERIFY(hears(backend, kListed));

    // A link or a redirect.
    backend.updateUrlState(QUrl(kOther + QStringLiteral("/page")));
    QVERIFY(hears(backend, kOther));
    QVERIFY(!hears(backend, kListed));
    QVERIFY(sends(backend));
    QVERIFY(g_lastCreatedPrivate->messageRecipient().isEmpty());

    // A page the one before it made has the same origin.
    backend.updateUrlState(QUrl(QStringLiteral("blob:") + kOther + QStringLiteral("/9c4a")));
    QVERIFY(hears(backend, kOther));

    // One without an origin leaves nobody to hear.
    for (const char *page : {"about:blank", "blob:null/9c4a"}) {
        backend.updateUrlState(QUrl(QString::fromLatin1(page)));
        QVERIFY2(!hears(backend, kOther), page);
        QVERIFY2(sends(backend), page);
    }
}

void MobileWebViewBackendCommonTest::withoutHostOriginsTheChannelFollowsThePage()
{
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    const auto calls = [&](const QString &origin) {
        QSignalSpy delivered(d->m_transport, &WebChannelTransport::messageReceived);
        backend.receivePageMessage(QStringLiteral("{\"invokeKey\":\"%1\",\"data\":\"{}\"}").arg(d->m_invokeKey),
                                   origin, true);
        return delivered.count();
    };

    // The native view and the channel come after the host has asked for a page.
    d->installBridgeResult = false;
    backend.setUrl(QUrl(kOther + QStringLiteral("/before")));
    backend.loadHtml(QStringLiteral("<html/>"), QUrl(kListed + QStringLiteral("/page")));
    d->installBridgeResult = true;
    QWebChannel channel;
    backend.setWebChannel(&channel);
    QCOMPARE(d->lastBridgeOrigins, QStringList{kListed});

    backend.updateUrlState(QUrl(kListed + QStringLiteral("/page")));
    QCOMPARE(calls(kListed), 1);
    QCOMPARE(calls(kOther), 0);
    backend.updateUrlState(QUrl(kOther + QStringLiteral("/page")));
    QCOMPARE(calls(kOther), 1);
    QCOMPARE(calls(kListed), 0);

    // The host asks for a text of its own, and the page that url still names comes first.
    backend.loadHtml(QStringLiteral("<html/>"), QUrl(kListed + QStringLiteral("/page")));
    QCOMPARE(calls(kOther), 0);
    backend.updateUrlState(QUrl(kOther + QStringLiteral("/page")));
    QCOMPARE(calls(kOther), 1);
}

void MobileWebViewBackendCommonTest::updateUrlStateKeepsAllowedOriginsOnSameOriginNavigation()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);

    auto *d = g_lastCreatedPrivate;

    backend.setUrl(QUrl(QStringLiteral("https://a.example/path")));
    const int originsCallsAfterSetUrl = d->updateAllowedOriginsCalls;
    const QStringList originsAfterSetUrl = d->lastAllowedOrigins;

    backend.updateUrlState(QUrl(QStringLiteral("https://a.example/other")));
    QCOMPARE(d->updateAllowedOriginsCalls, originsCallsAfterSetUrl);
    QCOMPARE(d->lastAllowedOrigins, originsAfterSetUrl);
    QCOMPARE(backend.url().toString(), QStringLiteral("https://a.example/other"));

    const int originsCallsBeforeRepeat = d->updateAllowedOriginsCalls;
    backend.updateUrlState(QUrl(QStringLiteral("https://a.example/other")));
    QCOMPARE(d->updateAllowedOriginsCalls, originsCallsBeforeRepeat);
}

void MobileWebViewBackendCommonTest::parseUserScriptsCoversVariants()
{
    QVariantMap mapScript;
    mapScript.insert(QStringLiteral("path"), QUrl(QStringLiteral("qrc:/CustomWebView/js/bootstrap_page.js")));
    mapScript.insert(QStringLiteral("runOnSubFrames"), true);

    QVariantMap emptyPath;
    emptyPath.insert(QStringLiteral("path"), QString());

    QVariantList scripts{
        mapScript,
        QStringLiteral(":/CustomWebView/js/bootstrap_bridge.js"),
        emptyPath
    };

    const QList<UserScriptInfo> parsed = parseUserScripts(scripts);
    QCOMPARE(parsed.size(), 2);
    QCOMPARE(parsed[0].path, QStringLiteral(":/CustomWebView/js/bootstrap_page.js"));
    QCOMPARE(parsed[0].runOnSubFrames, true);
    QCOMPARE(parsed[1].path, QStringLiteral(":/CustomWebView/js/bootstrap_bridge.js"));
    QCOMPARE(parsed[1].runOnSubFrames, false);
}

void MobileWebViewBackendCommonTest::escapeJsonForJsEscapesRequiredCharacters()
{
    const QString input = QStringLiteral("{\"k\":\"line1\\nline2\\rquote'\\\\\"}");
    const QString escaped = escapeJsonForJs(input);

    QVERIFY(escaped.contains(QStringLiteral("\\\\n")));
    QVERIFY(escaped.contains(QStringLiteral("\\\\r")));
    QVERIFY(escaped.contains(QStringLiteral("\\'")));
    QVERIFY(escaped.contains(QStringLiteral("\\\\\\\\")));
}

void MobileWebViewBackendCommonTest::extractOriginFromFrameInfoHandlesNull()
{
    NSString *origin = extractOriginFromFrameInfo(nil);
    QVERIFY([origin isEqualToString:@""]);
}

void MobileWebViewBackendCommonTest::requestSnapshotCompletesAndRegistersProviderImage()
{
    g_lastCreatedPrivate = nullptr;
    QQuickView view;
    view.resize(320, 240);

    MobileWebViewBackend backend;
    backend.setParentItem(view.contentItem());
    view.show();
    QCoreApplication::processEvents();

    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);

    QSignalSpy snapshotSpy(&backend, &MobileWebViewBackend::snapshotReady);

    backend.requestSnapshot(QSize());
    QCOMPARE(d->freezeCaptureCalls, 1);
    const quint64 rid = d->lastFreezeCaptureRequestId;

    QImage img(3, 3, QImage::Format_ARGB32);
    img.fill(QColor(Qt::green));
    d->notifySnapshotReady(rid, img);

    QCOMPARE(snapshotSpy.count(), 1);
    const QList<QVariant> args = snapshotSpy.takeFirst();
    QVERIFY(args.at(1).toBool());
    QString key = args.at(0).toUrl().path();
    if (key.startsWith(QLatin1Char('/'))) {
        key = key.mid(1);
    }
    QVERIFY(!key.isEmpty());

    auto *provider = static_cast<QQuickImageProvider *>(
        view.engine()->imageProvider(QStringLiteral("mobilewebview-snapshot")));
    QVERIFY(provider != nullptr);
    QSize sz;
    const QImage got = provider->requestImage(key, &sz, QSize());
    QCOMPARE(got.size(), img.size());
}

void MobileWebViewBackendCommonTest::requestSnapshotNullImageFails()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);

    QSignalSpy snapshotSpy(&backend, &MobileWebViewBackend::snapshotReady);
    backend.requestSnapshot(QSize());
    d->notifySnapshotReady(d->lastFreezeCaptureRequestId, QImage());

    QCOMPARE(snapshotSpy.count(), 1);
    QVERIFY(!snapshotSpy.at(0).at(1).toBool());
    QVERIFY(snapshotSpy.at(0).at(0).toUrl().isEmpty());
    QVERIFY(!d->m_freeze->publicSnapshotPending());
}

void MobileWebViewBackendCommonTest::requestSnapshotScalesToTargetSize()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);

    // No QQuickWindow: DPR is 1.0, so logical 10x10 => 10px output.
    QSignalSpy snapshotSpy(&backend, &MobileWebViewBackend::snapshotReady);
    backend.requestSnapshot(QSize(10, 10));

    QImage img(40, 30, QImage::Format_ARGB32);
    img.fill(QColor(Qt::red));
    d->notifySnapshotReady(d->lastFreezeCaptureRequestId, img);

    QCOMPARE(snapshotSpy.count(), 1);
    QString key = snapshotSpy.at(0).at(0).toUrl().path();
    if (key.startsWith(QLatin1Char('/'))) {
        key = key.mid(1);
    }

    MobileWebViewSnapshotImageProvider provider;
    const QImage got = provider.requestImage(key, nullptr, QSize());
    QCOMPARE(got.width(), 10);
    // 40x30 scaled to width 10 (KeepAspectRatio) -> height 7 or 8 depending on rounding
    QVERIFY(got.height() >= 7 && got.height() <= 8);
}

void MobileWebViewBackendCommonTest::requestSnapshotScalesLogicalSizeByWindowDevicePixelRatio()
{
    g_lastCreatedPrivate = nullptr;
    QQuickView view;
    view.resize(320, 240);
    MobileWebViewBackend backend;
    backend.setParentItem(view.contentItem());
    view.show();
    QCoreApplication::processEvents();

    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);

    QSignalSpy snapshotSpy(&backend, &MobileWebViewBackend::snapshotReady);
    backend.requestSnapshot(QSize(10, 10));
    const qreal dpr = d->m_freeze->publicSnapshotDpr();
    const int expectW = qRound(10 * dpr);

    QImage img(400, 300, QImage::Format_ARGB32);
    img.fill(QColor(Qt::red));
    d->notifySnapshotReady(d->lastFreezeCaptureRequestId, img);

    QCOMPARE(snapshotSpy.count(), 1);
    QString key = snapshotSpy.at(0).at(0).toUrl().path();
    if (key.startsWith(QLatin1Char('/'))) {
        key = key.mid(1);
    }

    MobileWebViewSnapshotImageProvider provider;
    const QImage got = provider.requestImage(key, nullptr, QSize());
    QCOMPARE(got.width(), expectW);
    const int expectTarget = qRound(10 * dpr);
    const QSize expected = img.size().scaled(QSize(expectTarget, expectTarget), Qt::KeepAspectRatio);
    QCOMPARE(got.size(), expected);
}

void MobileWebViewBackendCommonTest::freezeAndRequestSnapshotAreIndependent()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);

    using FS = MobileWebViewBackendPrivate::FreezeState;
    QSignalSpy snapshotSpy(&backend, &MobileWebViewBackend::snapshotReady);

    backend.setFreeze(true);
    QCOMPARE(d->m_freeze->freezeRequestId(), quint64(1));
    backend.requestSnapshot(QSize());
    QCOMPARE(d->lastFreezeCaptureRequestId, quint64(2));
    QCOMPARE(d->freezeCaptureCalls, 2);

    QImage snapImg(3, 3, QImage::Format_ARGB32);
    snapImg.fill(QColor(Qt::blue));
    d->notifySnapshotReady(2, snapImg);

    QCOMPARE(snapshotSpy.count(), 1);
    QCOMPARE(d->m_freeze->state(), FS::Capturing);

    QImage freezeImg(2, 2, QImage::Format_ARGB32);
    freezeImg.fill(QColor(Qt::red));
    d->notifySnapshotReady(1, freezeImg);

    QVERIFY(d->m_snapshotItem != nullptr);
    QTRY_COMPARE(d->m_freeze->state(), FS::Frozen);
    QCOMPARE(snapshotSpy.count(), 1);
}

void MobileWebViewBackendCommonTest::offTheRecordChangeRecreatesNativeViewAndReloadsCurrentUrl()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;

    const QUrl pageUrl(QStringLiteral("https://example.com/page"));
    backend.setUrl(pageUrl);
    d->m_nativeViewSetup = true;

    const int loadUrlBefore = d->loadUrlCalls;
    const int initBefore = d->initNativeViewCalls;
    const int destroyBefore = d->destroyNativeViewCalls;

    backend.setOffTheRecord(true);

    QCOMPARE(backend.offTheRecord(), true);
    QCOMPARE(d->destroyNativeViewCalls, destroyBefore + 1);
    QCOMPARE(d->initNativeViewCalls, initBefore + 1);
    QCOMPARE(d->loadUrlCalls, loadUrlBefore + 1);
    QCOMPARE(d->lastLoadedUrl, pageUrl);
}

void MobileWebViewBackendCommonTest::loadUrlContentSurvivesStoreRecreate()
{
    // A page loaded via the imperative loadUrl() must be reloaded after an internal
    // store recreate, exactly like one set via setUrl(). Currently loadUrl() never
    // records the URL for replay, so the page is lost on store switch.
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;

    const QUrl pageUrl(QStringLiteral("https://example.com/page"));
    backend.loadUrl(pageUrl);
    d->m_nativeViewSetup = true;

    const int loadUrlBefore = d->loadUrlCalls;

    backend.setOffTheRecord(true);

    QCOMPARE(d->loadUrlCalls, loadUrlBefore + 1);
    QCOMPARE(d->lastLoadedUrl, pageUrl);
}

void MobileWebViewBackendCommonTest::loadFileUrlRejectsNonFileUrls()
{
    // loadFileUrl() is the local-file entry point only; a remote URL must not
    // silently fall through to a normal load (it would bypass the caller's
    // intent and, on Darwin, hand a non-file URL to
    // -loadFileURL:allowingReadAccessToURL:, which throws).
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;

    backend.loadFileUrl(QUrl(QStringLiteral("https://example.com/report.pdf")));
    QCOMPARE(d->loadFileUrlCalls, 0);
    QCOMPARE(d->loadUrlCalls, 0);
    QVERIFY(backend.url().isEmpty());

    backend.loadFileUrl(QUrl());
    QCOMPARE(d->loadFileUrlCalls, 0);
    QCOMPARE(d->loadUrlCalls, 0);

    // content:// is Android's "Open with" hand-over; a platform that does not
    // read content URIs gets none.
    backend.loadFileUrl(QUrl(QStringLiteral("content://com.example.provider/1")));
    QCOMPARE(d->loadFileUrlCalls, 0);
    QCOMPARE(d->loadUrlCalls, 0);

    // A read-access URL that is not a local directory URL is rejected too, so a
    // bad grant can never reach the platform.
    backend.loadFileUrl(QUrl::fromLocalFile(QStringLiteral("/tmp/mwv/report.pdf")),
                        QUrl(QStringLiteral("https://example.com/")));
    QCOMPARE(d->loadFileUrlCalls, 0);
    QCOMPARE(d->loadUrlCalls, 0);
}

void MobileWebViewBackendCommonTest::loadFileUrlDefaultsReadAccessToOwnDirectory()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString filePath = dir.filePath(QStringLiteral("clip.mp4"));
    const QUrl fileUrl = QUrl::fromLocalFile(filePath);

    QSignalSpy urlSpy(&backend, &MobileWebViewBackend::urlChanged);
    backend.loadFileUrl(fileUrl);

    QCOMPARE(d->loadFileUrlCalls, 1);
    QCOMPARE(d->loadUrlCalls, 0);
    QCOMPARE(d->lastLoadedFileUrl, fileUrl);
    // Empty read access resolves to the file's own directory, not to the file.
    QCOMPARE(d->lastFileReadAccessUrl,
             QUrl::fromLocalFile(QFileInfo(filePath).absolutePath()));
    QCOMPARE(backend.url(), fileUrl);
    QCOMPARE(urlSpy.count(), 1);

    // An explicit directory is passed through untouched.
    const QUrl explicitDir = QUrl::fromLocalFile(dir.path());
    backend.loadFileUrl(fileUrl, explicitDir);
    QCOMPARE(d->loadFileUrlCalls, 2);
    QCOMPARE(d->lastFileReadAccessUrl, explicitDir);

    // So is the file itself: a one-file Read Grant.
    backend.loadFileUrl(fileUrl, fileUrl);
    QCOMPARE(d->loadFileUrlCalls, 3);
    QCOMPARE(d->lastFileReadAccessUrl, fileUrl);
}

void MobileWebViewBackendCommonTest::loadFileUrlContentSurvivesStoreRecreateAsFileLoad()
{
    // A local file opened in the tab must be replayed through the file path
    // after a store recreate. Degrading to loadUrlImpl() would blank the tab on
    // iOS, where -loadRequest: ignores file:// URLs.
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;

    const QUrl fileUrl = QUrl::fromLocalFile(QStringLiteral("/tmp/mwv-downloads/clip.mp4"));
    const QUrl readAccessDir = QUrl::fromLocalFile(QStringLiteral("/tmp/mwv-downloads"));
    backend.loadFileUrl(fileUrl, readAccessDir);
    d->m_nativeViewSetup = true;

    const int loadFileUrlBefore = d->loadFileUrlCalls;
    const int loadUrlBefore = d->loadUrlCalls;

    backend.setOffTheRecord(true);

    QCOMPARE(d->loadFileUrlCalls, loadFileUrlBefore + 1);
    QCOMPARE(d->loadUrlCalls, loadUrlBefore);
    QCOMPARE(d->lastLoadedFileUrl, fileUrl);
    QCOMPARE(d->lastFileReadAccessUrl, readAccessDir);
}

void MobileWebViewBackendCommonTest::loadFileUrlReplayDroppedAfterNavigatingAwayFromFile()
{
    // Once the view leaves file://, the recorded file load is stale: a recreate
    // must replay the live URL instead of reopening the old file.
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;

    backend.loadFileUrl(QUrl::fromLocalFile(QStringLiteral("/tmp/mwv-downloads/page.html")));
    d->m_nativeViewSetup = true;

    const QUrl webUrl(QStringLiteral("https://example.com/after"));
    backend.updateUrlState(webUrl);

    const int loadFileUrlBefore = d->loadFileUrlCalls;
    const int loadUrlBefore = d->loadUrlCalls;

    backend.setOffTheRecord(true);

    QCOMPARE(d->loadFileUrlCalls, loadFileUrlBefore);
    QCOMPARE(d->loadUrlCalls, loadUrlBefore + 1);
    QCOMPARE(d->lastLoadedUrl, webUrl);
}

void MobileWebViewBackendCommonTest::loadFileUrlReplayedWhenTheViewIsBackAtTheFile_data()
{
    QTest::addColumn<QUrl>("next");
    QTest::addColumn<bool>("stopped");

    QTest::newRow("a page did not open") << QUrl(QStringLiteral("https://example.com/report.zip")) << false;
    const QUrl other = QUrl::fromLocalFile(QStringLiteral("/tmp/mwv-other/report.pdf"));
    QTest::newRow("another file did not open") << other << false;
    QTest::newRow("another file was stopped") << other << true;
}

void MobileWebViewBackendCommonTest::loadFileUrlReplayedWhenTheViewIsBackAtTheFile()
{
    // The host asked for something else, nothing opened, and the file is still on show.
    QFETCH(QUrl, next);
    QFETCH(bool, stopped);

    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;

    const QUrl fileUrl = QUrl::fromLocalFile(QStringLiteral("/tmp/mwv-downloads/page.html"));
    const QUrl readAccessDir = QUrl::fromLocalFile(QStringLiteral("/tmp/mwv-downloads"));
    backend.loadFileUrl(fileUrl, readAccessDir);
    d->m_nativeViewSetup = true;
    backend.updateUrlState(fileUrl);
    if (next.isLocalFile())
        backend.loadFileUrl(next, next);
    else
        backend.loadUrl(next);
    if (stopped)
        backend.stop();
    else
        backend.updateUrlState(fileUrl);
    QCOMPARE(backend.url(), fileUrl);

    const int loadFileUrlBefore = d->loadFileUrlCalls;
    const int loadUrlBefore = d->loadUrlCalls;

    backend.setOffTheRecord(true);

    QCOMPARE(d->loadFileUrlCalls, loadFileUrlBefore + 1);
    QCOMPARE(d->loadUrlCalls, loadUrlBefore);
    QCOMPARE(d->lastLoadedFileUrl, fileUrl);
    QCOMPARE(d->lastFileReadAccessUrl, readAccessDir);
}

void MobileWebViewBackendCommonTest::loadFileUrlReplayedUnderTheGrantOfTheFileOnShow()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;
    d->readsContentUrisValue = true;

    // As the host named them: the grant for a content:// URI is the URI itself.
    const QString first = QStringLiteral("content://com.Example.Files/doc/1");
    const QString second = QStringLiteral("content://com.Example.Files/doc/2");
    backend.loadFileUrl(first, first);
    d->m_nativeViewSetup = true;
    backend.updateUrlState(QUrl(first));
    backend.loadFileUrl(second, second);

    // The second file opens, the user goes back to the first one, and on to the second again.
    for (const QString &shown : {second, first, second}) {
        backend.updateUrlState(QUrl(shown));
        const int loadsBefore = d->loadFileUrlCalls;
        backend.setOffTheRecord(!backend.offTheRecord());
        QCOMPARE(d->loadFileUrlCalls, loadsBefore + 1);
        QCOMPARE(d->lastLoadedFileText, shown);
        QCOMPARE(d->lastFileReadAccessUrl, QUrl(shown));
    }

    // A file opened anew is under the grant given last, on the way back to it as well.
    const QUrl file = QUrl::fromLocalFile(QStringLiteral("/tmp/mwv-downloads/page.html"));
    for (const QUrl &grant : {QUrl::fromLocalFile(QStringLiteral("/tmp/mwv-downloads")), file}) {
        backend.loadFileUrl(file, grant);
        for (const QUrl &shown : {file, QUrl(first), file})
            backend.updateUrlState(shown);
        backend.setOffTheRecord(!backend.offTheRecord());
        QCOMPARE(d->lastLoadedFileUrl, file);
        QCOMPARE(d->lastFileReadAccessUrl, grant);
    }
}

void MobileWebViewBackendCommonTest::loadFileUrlRefusesAGrantThatDoesNotCoverTheFile()
{
    // A grant that misses the file is refused before the view's URL changes,
    // so the host never sees a URL the view does not show.
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;
    QSignalSpy urlSpy(&backend, &MobileWebViewBackend::urlChanged);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl fileUrl = QUrl::fromLocalFile(dir.filePath(QStringLiteral("a/report.pdf")));
    const QUrl refused[] = {
        QUrl::fromLocalFile(dir.filePath(QStringLiteral("b"))),             // a sibling directory
        QUrl::fromLocalFile(dir.filePath(QStringLiteral("a/other.pdf"))),   // another file
        QUrl::fromLocalFile(dir.filePath(QStringLiteral("a/report.pdf/x"))),
    };
    for (const QUrl &readAccess : refused) {
        backend.loadFileUrl(fileUrl, readAccess);
        QCOMPARE(d->loadFileUrlCalls, 0);
    }
    // Neither dot segments nor a lookalike directory get past a grant.
    const QUrl grantA = QUrl::fromLocalFile(dir.filePath(QStringLiteral("a")));
    backend.loadFileUrl(QUrl::fromLocalFile(dir.path() + QStringLiteral("/a/../b/x.pdf")), grantA);
    backend.loadFileUrl(QUrl::fromLocalFile(dir.filePath(QStringLiteral("ab/x.pdf"))), grantA);
    QCOMPARE(d->loadFileUrlCalls, 0);
    QVERIFY(backend.url().isEmpty());
    QCOMPARE(urlSpy.count(), 0);

    // The same directory spelled through a symlink still covers the file.
    QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("a")));
    QVERIFY(QFile::link(dir.filePath(QStringLiteral("a")), dir.filePath(QStringLiteral("link"))));
    backend.loadFileUrl(fileUrl, QUrl::fromLocalFile(dir.filePath(QStringLiteral("link"))));
    QCOMPARE(d->loadFileUrlCalls, 1);
}

void MobileWebViewBackendCommonTest::loadFileUrlTakesContentUrisWhereThePlatformReadsThem()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;
    d->readsContentUrisValue = true;

    // The grant for a content:// URI is the URI itself; nothing else may be named.
    const QUrl contentUrl(QStringLiteral("content://com.example.provider/1"));
    backend.loadFileUrl(contentUrl, QUrl(QStringLiteral("content://com.example.provider/2")));
    backend.loadFileUrl(contentUrl, QUrl::fromLocalFile(QStringLiteral("/tmp")));
    backend.loadFileUrl(QUrl(QStringLiteral("content:///1")));
    QCOMPARE(d->loadFileUrlCalls, 0);

    backend.loadFileUrl(contentUrl);
    QCOMPARE(d->loadFileUrlCalls, 1);
    QCOMPARE(d->lastLoadedFileUrl, contentUrl);
    QCOMPARE(d->lastFileReadAccessUrl, contentUrl);
    QCOMPARE(backend.url(), contentUrl);

    backend.loadFileUrl(contentUrl, contentUrl);
    QCOMPARE(d->loadFileUrlCalls, 2);
}

void MobileWebViewBackendCommonTest::loadFileUrlContentPreviewReplaysAsFileLoadAfterAFragmentChange()
{
    // A content:// preview stays a file load while the view shows that URI, so
    // a recreated view gets its Read Grant back instead of a plain load.
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;
    d->readsContentUrisValue = true;

    const QUrl contentUrl(QStringLiteral("content://com.example.provider/1"));
    backend.loadFileUrl(contentUrl);
    d->m_nativeViewSetup = true;
    backend.updateUrlState(QUrl(QStringLiteral("content://com.example.provider/1#part")));

    const int loadFileUrlBefore = d->loadFileUrlCalls;
    const int loadUrlBefore = d->loadUrlCalls;

    backend.setOffTheRecord(true);

    QCOMPARE(d->loadFileUrlCalls, loadFileUrlBefore + 1);
    QCOMPARE(d->loadUrlCalls, loadUrlBefore);
    QCOMPARE(d->lastFileReadAccessUrl, contentUrl);
}

// A content:// authority is case-sensitive to Android, and QUrl lowercases it.
void MobileWebViewBackendCommonTest::loadFileUrlHandsTheContentUriOverAsItWasNamed()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;
    d->readsContentUrisValue = true;

    const QString contentUrl = QStringLiteral("content://com.Example.Files/doc/A%20b");
    backend.loadFileUrl(contentUrl, contentUrl);
    QCOMPARE(d->loadFileUrlCalls, 1);
    QCOMPARE(d->lastLoadedFileText, contentUrl);

    // So does the replay after a recreate, even once the view reported a fragment.
    d->m_nativeViewSetup = true;
    backend.updateUrlState(QUrl(contentUrl + QStringLiteral("#p2")));
    backend.setOffTheRecord(true);
    QCOMPARE(d->loadFileUrlCalls, 2);
    QCOMPARE(d->lastLoadedFileText, contentUrl);
}

void MobileWebViewBackendCommonTest::loadFileUrlAgreesWithTheSharedReadGrantCases()
{
    const QString casesPath = QFINDTESTDATA("read_grant_cases.txt");
    QFile cases(casesPath);
    QVERIFY2(cases.open(QIODevice::ReadOnly | QIODevice::Text), "read_grant_cases.txt not found");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("a")));
    QVERIFY(QFile::link(dir.filePath(QStringLiteral("a")), dir.filePath(QStringLiteral("link"))));

    int checked = 0;
    for (const QString &line : QString::fromUtf8(cases.readAll()).split(QLatin1Char('\n'))) {
        if (line.trimmed().isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        const QStringList fields = line.split(QLatin1Char('|'));
        QCOMPARE(fields.size(), 3);
        const bool granted = fields[0].trimmed() == QLatin1String("yes");
        const QString fileUrl = fields[1].trimmed().replace(QLatin1String("{dir}"), dir.path());
        const QString readAccess = fields[2].trimmed().replace(QLatin1String("{dir}"), dir.path());

        g_lastCreatedPrivate = nullptr;
        MobileWebViewBackend backend;
        auto *d = g_lastCreatedPrivate;
        d->readsContentUrisValue = true;
        backend.loadFileUrl(fileUrl, readAccess);
        QVERIFY2((d->loadFileUrlCalls == 1) == granted, qPrintable(line));
        ++checked;
    }
    QVERIFY(checked > 10);
}

void MobileWebViewBackendCommonTest::loadHtmlContentSurvivesStoreRecreate()
{
    // Contrast to loadUrlContentSurvivesStoreRecreate: loadHtml() content is replayed
    // after a store recreate because m_lastHtml is preserved.
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;

    backend.loadHtml(QStringLiteral("<html/>"), QUrl(QStringLiteral("https://example.com/")));
    d->m_nativeViewSetup = true;

    const int loadHtmlBefore = d->loadHtmlCalls;

    backend.setOffTheRecord(true);

    QCOMPARE(d->loadHtmlCalls, loadHtmlBefore + 1);
    QCOMPARE(d->lastHtml, QStringLiteral("<html/>"));
}

void MobileWebViewBackendCommonTest::offTheRecordSameValueDoesNotRecreateNativeView()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;

    backend.setUrl(QUrl(QStringLiteral("https://example.com/page")));
    d->m_nativeViewSetup = true;

    const int destroyBefore = d->destroyNativeViewCalls;
    const int initBefore = d->initNativeViewCalls;
    const int loadUrlBefore = d->loadUrlCalls;

    backend.setOffTheRecord(false);

    QCOMPARE(d->destroyNativeViewCalls, destroyBefore);
    QCOMPARE(d->initNativeViewCalls, initBefore);
    QCOMPARE(d->loadUrlCalls, loadUrlBefore);
}

void MobileWebViewBackendCommonTest::storageNameChangeRecreatesNativeViewInStandardMode()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;

    const QUrl pageUrl(QStringLiteral("https://example.com/page"));
    backend.setUrl(pageUrl);
    backend.setStorageName(QStringLiteral("Profile_A"));
    d->m_nativeViewSetup = true;

    const int destroyBefore = d->destroyNativeViewCalls;
    const int initBefore = d->initNativeViewCalls;
    const int loadUrlBefore = d->loadUrlCalls;

    backend.setStorageName(QStringLiteral("Profile_B"));

    QCOMPARE(backend.storageName(), QStringLiteral("Profile_B"));
    QCOMPARE(d->destroyNativeViewCalls, destroyBefore + 1);
    QCOMPARE(d->initNativeViewCalls, initBefore + 1);
    QCOMPARE(d->loadUrlCalls, loadUrlBefore + 1);
    QCOMPARE(d->lastLoadedUrl, pageUrl);
}

void MobileWebViewBackendCommonTest::storageNameChangeIgnoredInIncognitoMode()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;

    backend.setUrl(QUrl(QStringLiteral("https://example.com/page")));
    backend.setOffTheRecord(true);
    backend.setStorageName(QStringLiteral("Profile_A"));
    d->m_nativeViewSetup = true;

    const int destroyBefore = d->destroyNativeViewCalls;
    const int initBefore = d->initNativeViewCalls;
    const int loadUrlBefore = d->loadUrlCalls;

    backend.setStorageName(QStringLiteral("Profile_B"));

    QCOMPARE(backend.storageName(), QStringLiteral("Profile_B"));
    QCOMPARE(d->destroyNativeViewCalls, destroyBefore);
    QCOMPARE(d->initNativeViewCalls, initBefore);
    QCOMPARE(d->loadUrlCalls, loadUrlBefore);
}

void MobileWebViewBackendCommonTest::recreateReinstallsBridgeAndPreservesUserScripts()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;

    const QVariantList scripts{QVariantMap{
        {QStringLiteral("path"), QStringLiteral(":/script1.js")}}};
    backend.setUserScripts(scripts);
    backend.setUrl(QUrl(QStringLiteral("https://example.com/page")));
    d->m_nativeViewSetup = true;

    const int bridgeCallsBefore = d->installBridgeCalls;
    QVERIFY(d->m_bridgeInstalled);

    backend.setOffTheRecord(true);

    QCOMPARE(backend.userScripts(), scripts);
    QCOMPARE(d->installBridgeCalls, bridgeCallsBefore + 1);
    QVERIFY(d->m_bridgeInstalled);
}

void MobileWebViewBackendCommonTest::httpUserAgentDefaultsEmptyAndAppliesWithoutRecreate()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;

    QCOMPARE(backend.httpUserAgent(), QString());

    d->m_nativeViewSetup = true;
    const int destroyBefore = d->destroyNativeViewCalls;
    const int initBefore = d->initNativeViewCalls;
    const int applyBefore = d->setHttpUserAgentCalls;

    QSignalSpy spy(&backend, &MobileWebViewBackend::httpUserAgentChanged);
    const QString ua = QStringLiteral("StatusMobile/1.0");
    backend.setHttpUserAgent(ua);

    QCOMPARE(backend.httpUserAgent(), ua);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(d->setHttpUserAgentCalls, applyBefore + 1);
    QCOMPARE(d->lastHttpUserAgent, ua);
    QCOMPARE(d->destroyNativeViewCalls, destroyBefore);
    QCOMPARE(d->initNativeViewCalls, initBefore);

    backend.setHttpUserAgent(ua);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(d->setHttpUserAgentCalls, applyBefore + 1);

    backend.setHttpUserAgent(QString());
    QCOMPARE(backend.httpUserAgent(), QString());
    QCOMPARE(spy.count(), 2);
    QCOMPARE(d->lastHttpUserAgent, QString());
}

void MobileWebViewBackendCommonTest::defaultHttpUserAgentComesFromPlatformNotOverride()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;

    QCOMPARE(backend.defaultHttpUserAgent(), QString());

    QSignalSpy spy(&backend, &MobileWebViewBackend::defaultHttpUserAgentChanged);
    const QString engineDefault = QStringLiteral("Mozilla/5.0 Engine/1.0");
    d->setDefaultHttpUserAgent(engineDefault);
    QCOMPARE(backend.defaultHttpUserAgent(), engineDefault);
    QCOMPARE(spy.count(), 1);

    d->setDefaultHttpUserAgent(engineDefault);
    QCOMPARE(spy.count(), 1);

    // The override never changes what the engine would send on its own.
    backend.setHttpUserAgent(QStringLiteral("StatusMobile/1.0"));
    QCOMPARE(backend.defaultHttpUserAgent(), engineDefault);
    QCOMPARE(spy.count(), 1);
}

void MobileWebViewBackendCommonTest::httpUserAgentSurvivesStoreRecreate()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    QVERIFY(g_lastCreatedPrivate != nullptr);
    auto *d = g_lastCreatedPrivate;

    const QString ua = QStringLiteral("StatusMobile/1.0");
    backend.setHttpUserAgent(ua);
    backend.setUrl(QUrl(QStringLiteral("https://example.com/page")));
    d->m_nativeViewSetup = true;

    const int applyBefore = d->setHttpUserAgentCalls;
    backend.setOffTheRecord(true);

    QCOMPARE(backend.httpUserAgent(), ua);
    QCOMPARE(d->setHttpUserAgentCalls, applyBefore + 1);
    QCOMPARE(d->lastHttpUserAgent, ua);
}

void MobileWebViewBackendCommonTest::downloadUrlEmitsRequestedAndAcceptStartsTransfer()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d);

    QSignalSpy requestedSpy(&backend, &MobileWebViewBackend::downloadRequested);
    backend.downloadUrl(QUrl(QStringLiteral("https://example.com/file.pdf")),
                        QStringLiteral("report.pdf"));

    QCOMPARE(requestedSpy.count(), 1);
    auto *download = qvariant_cast<MobileWebViewDownload *>(requestedSpy.at(0).at(0));
    QVERIFY(download);
    QCOMPARE(download->url().toString(), QStringLiteral("https://example.com/file.pdf"));
    QCOMPARE(download->suggestedFileName(), QStringLiteral("report.pdf"));
    QCOMPARE(download->state(), MobileWebViewDownload::State::Requested);
    QCOMPARE(d->startDownloadCalls, 0);

    QSignalSpy stateSpy(download, &MobileWebViewDownload::stateChanged);
    download->accept(QStringLiteral("/tmp/report.pdf"));

    QCOMPARE(download->state(), MobileWebViewDownload::State::InProgress);
    QCOMPARE(download->destinationPath(), QStringLiteral("/tmp/report.pdf"));
    QCOMPARE(d->startDownloadCalls, 1);
    QCOMPARE(d->lastStartDownloadId, download->downloadId());
    QCOMPARE(d->lastStartDownloadUrl, download->url());
    QCOMPARE(d->lastStartDownloadDestination, QStringLiteral("/tmp/report.pdf"));
    QVERIFY(stateSpy.count() >= 1);
}

// The Backend never interprets the token — it comes back with the Download
// Request so the host can correlate its own retry by identity, not by URL.
void MobileWebViewBackendCommonTest::downloadUrlEchoesTokenOnRequested()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;

    QSignalSpy requestedSpy(&backend, &MobileWebViewBackend::downloadRequested);
    backend.downloadUrl(QUrl(QStringLiteral("https://example.com/a.bin")),
                        QStringLiteral("a.bin"),
                        QStringLiteral("retry-42"));
    QCOMPARE(requestedSpy.count(), 1);
    QCOMPARE(requestedSpy.at(0).at(1).toString(), QStringLiteral("retry-42"));

    // No token passed → empty, the page-initiated shape.
    backend.downloadUrl(QUrl(QStringLiteral("https://example.com/b.bin")),
                        QStringLiteral("b.bin"));
    QCOMPARE(requestedSpy.count(), 2);
    QVERIFY(requestedSpy.at(1).at(1).toString().isEmpty());
}

void MobileWebViewBackendCommonTest::downloadCancelFromRequestedDoesNotStartTransfer()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;

    QSignalSpy requestedSpy(&backend, &MobileWebViewBackend::downloadRequested);
    backend.downloadUrl(QUrl(QStringLiteral("https://example.com/a.bin")));
    auto *download = qvariant_cast<MobileWebViewDownload *>(requestedSpy.at(0).at(0));
    QVERIFY(download);

    QSignalSpy finishedSpy(download, &MobileWebViewDownload::finished);
    QPointer<MobileWebViewDownload> guard(download);
    download->cancel();

    QCOMPARE(download->state(), MobileWebViewDownload::State::Cancelled);
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(d->startDownloadCalls, 0);
    // Platform is notified so pending destination handlers can be released.
    QCOMPARE(d->cancelDownloadCalls, 1);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(guard.isNull());
}

void MobileWebViewBackendCommonTest::downloadProgressAndCompletionReachTerminalState()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;

    QSignalSpy requestedSpy(&backend, &MobileWebViewBackend::downloadRequested);
    backend.downloadUrl(QUrl(QStringLiteral("https://example.com/big.bin")),
                        QStringLiteral("big.bin"));
    auto *download = qvariant_cast<MobileWebViewDownload *>(requestedSpy.at(0).at(0));
    QVERIFY(download);
    download->accept(QStringLiteral("/tmp/big.bin"));

    QSignalSpy progressSpy(download, &MobileWebViewDownload::receivedBytesChanged);
    QSignalSpy finishedSpy(download, &MobileWebViewDownload::finished);
    QPointer<MobileWebViewDownload> guard(download);

    backend.reportDownloadProgress(download->downloadId(), 50, 100);
    QCOMPARE(download->receivedBytes(), 50);
    QCOMPARE(download->totalBytes(), 100);
    QCOMPARE(progressSpy.count(), 1);

    backend.reportDownloadFinished(download->downloadId(), true);
    QCOMPARE(download->state(), MobileWebViewDownload::State::Completed);
    QCOMPARE(finishedSpy.count(), 1);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(guard.isNull());
}

void MobileWebViewBackendCommonTest::downloadRejectsBlobAndDataSchemes()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;

    QSignalSpy requestedSpy(&backend, &MobileWebViewBackend::downloadRequested);
    backend.downloadUrl(QUrl(QStringLiteral("blob:https://example.com/uuid")));
    backend.downloadUrl(QUrl(QStringLiteral("data:text/plain,hello")));
    QCOMPARE(requestedSpy.count(), 0);

    QVERIFY(backend.beginDownload(QUrl(QStringLiteral("blob:https://example.com/x")),
                                  QStringLiteral("x.bin"),
                                  QStringLiteral("application/octet-stream"),
                                  10)
            == nullptr);
}

void MobileWebViewBackendCommonTest::downloadCancelledOnProfileSwitch()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;

    QSignalSpy requestedSpy(&backend, &MobileWebViewBackend::downloadRequested);
    backend.downloadUrl(QUrl(QStringLiteral("https://example.com/keep.bin")),
                        QStringLiteral("keep.bin"));
    auto *download = qvariant_cast<MobileWebViewDownload *>(requestedSpy.at(0).at(0));
    QVERIFY(download);
    download->accept(QStringLiteral("/tmp/keep.bin"));
    QCOMPARE(download->state(), MobileWebViewDownload::State::InProgress);

    QSignalSpy finishedSpy(download, &MobileWebViewDownload::finished);
    QPointer<MobileWebViewDownload> guard(download);
    d->m_nativeViewSetup = true;
    backend.setOffTheRecord(true);

    QCOMPARE(download->state(), MobileWebViewDownload::State::Cancelled);
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(d->cancelDownloadCalls, 1);
    QCOMPARE(d->lastCancelDownloadId, download->downloadId());
    // deleteLater is posted; may not flush while nested in recreate — state is the contract.
    Q_UNUSED(guard);
}

void MobileWebViewBackendCommonTest::beginInlineDownloadAcceptWritesFile()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d);

    QSignalSpy requestedSpy(&backend, &MobileWebViewBackend::downloadRequested);
    // "hello" in base64
    auto *download = backend.beginInlineDownload(
        QUrl(QStringLiteral("blob:https://example.com/uuid")),
        QStringLiteral("hello.txt"),
        QStringLiteral("text/plain"),
        QStringLiteral("aGVsbG8="));
    QVERIFY(download);
    QCOMPARE(requestedSpy.count(), 1);
    QVERIFY(download->isInline());

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("hello.txt"));
    QSignalSpy finishedSpy(download, &MobileWebViewDownload::finished);
    download->accept(path);

    QCOMPARE(d->startDownloadCalls, 0);
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(download->state(), MobileWebViewDownload::State::Completed);
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("hello"));

    QVERIFY(backend.beginInlineDownload(
                QUrl(QStringLiteral("https://example.com/x")),
                QStringLiteral("x.bin"),
                QStringLiteral("application/octet-stream"),
                QStringLiteral("aGVsbG8="))
            == nullptr);
    QVERIFY(backend.beginInlineDownload(
                QUrl(QStringLiteral("blob:https://example.com/x")),
                QStringLiteral("x.bin"),
                QStringLiteral("application/octet-stream"),
                QString())
            == nullptr);
}

void MobileWebViewBackendCommonTest::downloadPauseResumeInvokesPlatform()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;

    QSignalSpy requestedSpy(&backend, &MobileWebViewBackend::downloadRequested);
    backend.downloadUrl(QUrl(QStringLiteral("https://example.com/p.bin")),
                        QStringLiteral("p.bin"));
    auto *download = qvariant_cast<MobileWebViewDownload *>(requestedSpy.at(0).at(0));
    QVERIFY(download);
    download->accept(QStringLiteral("/tmp/p.bin"));
    QCOMPARE(download->state(), MobileWebViewDownload::State::InProgress);

    download->pause();
    QCOMPARE(download->state(), MobileWebViewDownload::State::Paused);
    QVERIFY(download->isPaused());
    QCOMPARE(d->pauseDownloadCalls, 1);
    QCOMPARE(d->lastPauseDownloadId, download->downloadId());

    download->resume();
    QCOMPARE(download->state(), MobileWebViewDownload::State::InProgress);
    QVERIFY(!download->isPaused());
    QCOMPARE(d->resumeDownloadCalls, 1);
    QCOMPARE(d->lastResumeDownloadId, download->downloadId());
}

void MobileWebViewBackendCommonTest::downloadPauseUnsupportedInterrupts()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    d->pauseSupported = false;

    QSignalSpy requestedSpy(&backend, &MobileWebViewBackend::downloadRequested);
    backend.downloadUrl(QUrl(QStringLiteral("https://example.com/u.bin")),
                        QStringLiteral("u.bin"));
    auto *download = qvariant_cast<MobileWebViewDownload *>(requestedSpy.at(0).at(0));
    QVERIFY(download);
    download->accept(QStringLiteral("/tmp/u.bin"));
    QCOMPARE(download->state(), MobileWebViewDownload::State::InProgress);

    // Capture at finished emit — deleteLater may flush during QTRY event processing.
    auto terminal = MobileWebViewDownload::State::Requested;
    QString error;
    QObject::connect(download, &MobileWebViewDownload::finished, download, [&]() {
        terminal = download->state();
        error = download->errorString();
    });
    download->pause();
    QTRY_COMPARE(terminal, MobileWebViewDownload::State::Interrupted);
    QCOMPARE(error, QStringLiteral("Pause not supported"));
}

void MobileWebViewBackendCommonTest::downloadRetryEmitsNewRequest()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;

    QSignalSpy requestedSpy(&backend, &MobileWebViewBackend::downloadRequested);
    backend.downloadUrl(QUrl(QStringLiteral("https://example.com/r.bin")),
                        QStringLiteral("r.bin"));
    auto *download = qvariant_cast<MobileWebViewDownload *>(requestedSpy.at(0).at(0));
    QVERIFY(download);
    download->accept(QStringLiteral("/tmp/r.bin"));
    backend.reportDownloadFinished(download->downloadId(), false, QStringLiteral("fail"));
    QCOMPARE(download->state(), MobileWebViewDownload::State::Interrupted);

    download->retry();
    QCOMPARE(requestedSpy.count(), 2);
    auto *retryDownload = qvariant_cast<MobileWebViewDownload *>(requestedSpy.at(1).at(0));
    QVERIFY(retryDownload);
    QVERIFY(retryDownload != download);
    QCOMPARE(retryDownload->url(), QUrl(QStringLiteral("https://example.com/r.bin")));
    QCOMPARE(retryDownload->suggestedFileName(), QStringLiteral("r.bin"));
    QCOMPARE(retryDownload->state(), MobileWebViewDownload::State::Requested);
}

void MobileWebViewBackendCommonTest::downloadRetryInlineEmitsNewRequest()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;

    QSignalSpy requestedSpy(&backend, &MobileWebViewBackend::downloadRequested);
    auto *download = backend.beginInlineDownload(
        QUrl(QStringLiteral("blob:https://example.com/uuid")),
        QStringLiteral("hello.txt"),
        QStringLiteral("text/plain"),
        QStringLiteral("aGVsbG8="));
    QVERIFY(download);
    QVERIFY(download->isInline());
    QCOMPARE(requestedSpy.count(), 1);

    // Interrupt without writing so payload remains for retry.
    backend.reportDownloadFinished(download->downloadId(), false, QStringLiteral("fail"));
    QCOMPARE(download->state(), MobileWebViewDownload::State::Interrupted);

    download->retry();
    QCOMPARE(requestedSpy.count(), 2);
    auto *retryDownload = qvariant_cast<MobileWebViewDownload *>(requestedSpy.at(1).at(0));
    QVERIFY(retryDownload);
    QVERIFY(retryDownload != download);
    QVERIFY(retryDownload->isInline());
    QCOMPARE(retryDownload->suggestedFileName(), QStringLiteral("hello.txt"));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("hello.txt"));
    retryDownload->accept(path);
    QCOMPARE(retryDownload->state(), MobileWebViewDownload::State::Completed);
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("hello"));
}

void MobileWebViewBackendCommonTest::inPageMediaPlaybackSupportedReflectsPlatformImpl()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d);

    // The property is a pure read of the platform private, both ways round —
    // a Backend that cannot play media in a page must be able to say so.
    d->inPageMediaPlaybackSupportedValue = true;
    QVERIFY(backend.inPageMediaPlaybackSupported());
    QCOMPARE(backend.property("inPageMediaPlaybackSupported").toBool(), true);

    d->inPageMediaPlaybackSupportedValue = false;
    QVERIFY(!backend.inPageMediaPlaybackSupported());
    QCOMPARE(backend.property("inPageMediaPlaybackSupported").toBool(), false);
}

void MobileWebViewBackendCommonTest::inPageMediaPlaybackSupportedIsReadableWithoutABackend()
{
    // The point of the static: a host answers the question with no instance,
    // and no platform check of its own.
    const bool supported = MobileWebViewCapabilities::isInPageMediaPlaybackSupported();

    // macOS and iOS 17.4+ play WebM in a page; the Darwin build is only ever
    // false below that iOS floor, which this suite cannot be run on.
    QVERIFY(supported);

    // Same answer through the QML-facing singleton object.
    MobileWebViewCapabilities capabilities;
    QCOMPARE(capabilities.inPageMediaPlaybackSupported(), supported);
    QCOMPARE(capabilities.property("inPageMediaPlaybackSupported").toBool(), supported);
}

void MobileWebViewBackendCommonTest::pdfViewerSupportedReflectsPlatformImpl()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d);

    d->pdfViewerSupportedValue = true;
    QVERIFY(backend.pdfViewerSupported());
    QCOMPARE(backend.property("pdfViewerSupported").toBool(), true);

    d->pdfViewerSupportedValue = false;
    QVERIFY(!backend.pdfViewerSupported());
    QCOMPARE(backend.property("pdfViewerSupported").toBool(), false);
}

void MobileWebViewBackendCommonTest::pdfViewerSupportedIsReadableWithoutABackend()
{
    // WKWebView renders PDF in the view; a host asks this instead of keeping a
    // platform table of its own.
    const bool supported = MobileWebViewCapabilities::isPdfViewerSupported();
    QVERIFY(supported);

    MobileWebViewCapabilities capabilities;
    QCOMPARE(capabilities.pdfViewerSupported(), supported);
    QCOMPARE(capabilities.property("pdfViewerSupported").toBool(), supported);
}

void MobileWebViewBackendCommonTest::findCapabilitiesReflectPlatformImpl()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d);

    // Both properties are pure reads of the platform private, and they vary
    // independently — a Backend can search a page without owning find UI.
    d->findSupportedValue = true;
    d->hasNativeFindPanelValue = false;
    QVERIFY(backend.findSupported());
    QVERIFY(!backend.hasNativeFindPanel());
    QCOMPARE(backend.property("findSupported").toBool(), true);
    QCOMPARE(backend.property("hasNativeFindPanel").toBool(), false);

    d->findSupportedValue = false;
    d->hasNativeFindPanelValue = true;
    QVERIFY(!backend.findSupported());
    QVERIFY(backend.hasNativeFindPanel());
    QCOMPARE(backend.property("findSupported").toBool(), false);
    QCOMPARE(backend.property("hasNativeFindPanel").toBool(), true);
}

void MobileWebViewBackendCommonTest::findCapabilitiesAreReadableWithoutABackend()
{
    // The point of the statics: a host answers with no instance and no
    // platform check of its own.
    const bool findSupported = MobileWebViewCapabilities::isFindSupported();
    const bool nativePanel = MobileWebViewCapabilities::hasNativeFindPanel();

    // WKWebView's find interaction is iOS-only; this suite runs on macOS.
    QVERIFY(!findSupported);
    QVERIFY(!nativePanel);

    // Same answers through the QML-facing singleton object.
    MobileWebViewCapabilities capabilities;
    QCOMPARE(capabilities.findSupported(), findSupported);
    QCOMPARE(capabilities.property("findSupported").toBool(), findSupported);
    QCOMPARE(capabilities.hasNativeFindPanel(), nativePanel);
    QCOMPARE(capabilities.property("hasNativeFindPanel").toBool(), nativePanel);
}

void MobileWebViewBackendCommonTest::clearSiteDataSupportedReflectsPlatformImpl()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d);

    d->clearSiteDataSupportedValue = true;
    QVERIFY(backend.clearSiteDataSupported());
    QCOMPARE(backend.property("clearSiteDataSupported").toBool(), true);

    d->clearSiteDataSupportedValue = false;
    QVERIFY(!backend.clearSiteDataSupported());
    QCOMPARE(backend.property("clearSiteDataSupported").toBool(), false);
}

void MobileWebViewBackendCommonTest::clearSiteDataSupportedIsReadableWithoutABackend()
{
    const bool supported = MobileWebViewCapabilities::isClearSiteDataSupported();

    // WKWebsiteDataStore removes per-origin records on every Darwin version
    // this library supports.
    QVERIFY(supported);

    MobileWebViewCapabilities capabilities;
    QCOMPARE(capabilities.clearSiteDataSupported(), supported);
    QCOMPARE(capabilities.property("clearSiteDataSupported").toBool(), supported);
}

void MobileWebViewBackendCommonTest::restoreStateBeforeSetupReplacesInitialLoad()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);

    backend.setUrl(QUrl(QStringLiteral("https://example.com/b")));
    backend.restoreState(QByteArrayLiteral("history"));
    QCOMPARE(d->restoreStateCalls, 0);

    const int loadsBefore = d->loadUrlCalls;
    d->loadInitialContent();
    QCOMPARE(d->restoreStateCalls, 1);
    QCOMPARE(d->lastRestoredState, QByteArrayLiteral("history"));
    QCOMPARE(d->loadUrlCalls, loadsBefore);

    // Restored once; a later rebuild loads the url again.
    d->loadInitialContent();
    QCOMPARE(d->restoreStateCalls, 1);
    QCOMPARE(d->loadUrlCalls, loadsBefore + 1);
}

void MobileWebViewBackendCommonTest::restoreStateOnLiveViewAppliesNow()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);
    d->m_nativeViewSetup = true;

    backend.restoreState(QByteArray());
    QCOMPARE(d->restoreStateCalls, 0);

    backend.restoreState(QByteArrayLiteral("history"));
    QCOMPARE(d->restoreStateCalls, 1);
}

void MobileWebViewBackendCommonTest::saveStateReturnsNewestState()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);

    QVERIFY(backend.saveState().isEmpty());

    d->setSavedState(QByteArrayLiteral("captured"));
    QCOMPARE(backend.saveState(), QByteArrayLiteral("captured"));

    // Handed on before the platform captured anything of its own.
    backend.restoreState(QByteArrayLiteral("restored"));
    QCOMPARE(backend.saveState(), QByteArrayLiteral("restored"));
}

void MobileWebViewBackendCommonTest::restoreStateOnLiveViewWaitsForPlatform()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);
    d->m_nativeViewSetup = true;
    d->setSavedState(QByteArrayLiteral("own"));

    // The platform may ignore it (the view has history of its own).
    backend.restoreState(QByteArrayLiteral("handed"));
    QCOMPARE(backend.saveState(), QByteArrayLiteral("own"));

    d->setSavedState(QByteArrayLiteral("handed"));
    QCOMPARE(backend.saveState(), QByteArrayLiteral("handed"));
}

void MobileWebViewBackendCommonTest::clearHistoryDropsSavedState()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);

    d->setSavedState(QByteArrayLiteral("captured"));
    backend.clearHistory();
    QVERIFY(backend.saveState().isEmpty());

    backend.restoreState(QByteArrayLiteral("pending"));
    backend.clearHistory();
    QVERIFY(backend.saveState().isEmpty());
    d->loadInitialContent();
    QCOMPARE(d->restoreStateCalls, 0);
}

void MobileWebViewBackendCommonTest::loadAfterPendingRestoreWins()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);

    backend.restoreState(QByteArrayLiteral("history"));
    backend.loadHtml(QStringLiteral("<p>hi</p>"), QUrl(QStringLiteral("https://example.com/")));
    const int htmlBefore = d->loadHtmlCalls;
    d->loadInitialContent();
    QCOMPARE(d->restoreStateCalls, 0);
    QCOMPARE(d->loadHtmlCalls, htmlBefore + 1);
}

void MobileWebViewBackendCommonTest::renderProcessGoneEmitsAndEndsPageActivity()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);
    QSignalSpy goneSpy(&backend, &MobileWebViewBackend::renderProcessGone);

    d->setLoading(true);
    d->setPlayingAudio(true);
    d->notifyRenderProcessGone(true, false);

    QCOMPARE(goneSpy.count(), 1);
    QCOMPARE(goneSpy.at(0).at(0).toBool(), true);
    QCOMPARE(goneSpy.at(0).at(1).toBool(), false);
    QVERIFY(!backend.loading());
    QVERIFY(!backend.playingAudio());
}

void MobileWebViewBackendCommonTest::playingAudioNotifiesOnChangeOnly()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);
    QSignalSpy spy(&backend, &MobileWebViewBackend::playingAudioChanged);

    QVERIFY(!backend.playingAudio());
    d->setPlayingAudio(true);
    d->setPlayingAudio(true);
    QVERIFY(backend.playingAudio());
    d->setPlayingAudio(false);
    QCOMPARE(spy.count(), 2);
}

void MobileWebViewBackendCommonTest::terminateRendererReachesThePlatform()
{
    g_lastCreatedPrivate = nullptr;
    MobileWebViewBackend backend;
    auto *d = g_lastCreatedPrivate;
    QVERIFY(d != nullptr);

    backend.terminateRenderer();

    QCOMPARE(d->terminateRendererCalls, 1);
}

// Darwin wires none of them up; the answer must say so, not assume Android.
void MobileWebViewBackendCommonTest::dropCapabilitiesAreReadableWithoutABackend()
{
    QVERIFY(!MobileWebViewCapabilities::isPlayingAudioSupported());
    QVERIFY(!MobileWebViewCapabilities::isStateRestoreSupported());
    QVERIFY(!MobileWebViewCapabilities::isTerminateRendererSupported());

    MobileWebViewCapabilities capabilities;
    QCOMPARE(capabilities.property("playingAudioSupported").toBool(), false);
    QCOMPARE(capabilities.property("stateRestoreSupported").toBool(), false);
    QCOMPARE(capabilities.property("terminateRendererSupported").toBool(), false);
}

QTEST_MAIN(MobileWebViewBackendCommonTest)
#include "tst_mobilewebviewbackend_common.moc"

#endif
