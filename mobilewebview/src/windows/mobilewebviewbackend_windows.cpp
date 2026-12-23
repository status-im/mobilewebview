#include "hostwindow.h"
#include "webview2bridge.h"
#include "webview2content.h"
#include "webview2devtools.h"
#include "webview2downloads.h"
#include "webview2find.h"
#include "webview2navigation.h"
#include "webview2runtime.h"
#include "webview2sitedata.h"
#include "webview2view.h"

#include "MobileWebView/mobilewebviewbackend.h"
#include "MobileWebView/mobilewebviewcapabilities.h"
#include "common/bridgemessage.h"
#include "common/inlinedownloadmessage.h"
#include "common/mobilewebviewbackend_p.h"
#include "common/origin_utils.h"
#include "common/storage_profile_utils.h"
#include "unavailable/unavailablebackend.h"

#include <QDebug>
#include <QImage>
#include <QQuickWindow>
#include <QTimer>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

// A view of its own is only made for the User-Agent when no other comes up.
constexpr int kUserAgentDelayMs = 200;
constexpr int kSnapshotTimeoutMs = 3000;

// What there is only as long as a view is.
struct Page
{
    Page(MobileWebViewBackendPrivate *backend, std::shared_ptr<WebView2View> created, const ViewGuard &guard)
        : view(std::move(created))
        , devTools(view->web.Get())
        , bridge(view->web.Get(), &devTools, guard)
        , content(view->environment.Get(), view->web.Get(), &devTools, guard)
        , navigation(backend, view->web.Get(), &devTools, &bridge, &content, guard)
        , downloads(backend, view->web.Get(), guard)
        , find(WebView2Find::create(*view, guard))
    {
    }

    std::shared_ptr<WebView2View> view;
    WebView2DevTools devTools;
    WebView2Bridge bridge;
    WebView2Content content;
    WebView2Navigation navigation;
    WebView2Downloads downloads;
    std::unique_ptr<WebView2Find> find;
    bool empty = true; // until the first load
    int snapshots = 0; // being taken
};

QImage imageFrom(IStream *stream)
{
    STATSTG info = {};
    if (FAILED(stream->Stat(&info, STATFLAG_NONAME)))
        return {};
    QByteArray bytes(qsizetype(info.cbSize.QuadPart), Qt::Uninitialized);
    ULONG read = 0;
    stream->Seek({}, STREAM_SEEK_SET, nullptr);
    stream->Read(bytes.data(), ULONG(bytes.size()), &read);
    return QImage::fromData(bytes.left(qsizetype(read)));
}

/// The engine of Windows. A view comes up asynchronously: what the host asks
/// for before is kept and done then. Only a Snapshot fails at once.
class WindowsWebViewPrivate final : public MobileWebViewBackendPrivate
{
public:
    explicit WindowsWebViewPrivate(MobileWebViewBackend *q);
    ~WindowsWebViewPrivate() override;

    bool initNativeView() override;
    void destroyNativeView() override;
    void setupNativeViewImpl() override;
    void detachNativeViewFromSceneImpl() override;
    void updateNativeGeometry(const QRectF &rect) override;
    void updateNativeVisibility(bool visible) override;
    void updateInteractionEnabled(bool enabled) override;

    void loadUrlImpl(const QUrl &url) override;
    void loadHtmlImpl(const QString &html, const QUrl &baseUrl) override;
    void loadFileUrlImpl(const QString &fileUrl, const QString &readAccessUrl) override;
    void goBackImpl() override;
    void goForwardImpl() override;
    void goBackOrForwardImpl(int offset) override;
    void reloadImpl() override;
    void reloadAndBypassCacheImpl() override;
    void stopImpl() override;
    void clearHistoryImpl() override;

    bool installBridgeImpl(const QString &ns, const QStringList &origins, const QString &invokeKey,
                           const QString &webChannelScriptPath) override;
    void updateAllowedOriginsImpl(const QStringList &origins) override;
    void postMessageToJavaScript(const QString &json) override;
    void evaluateJavaScript(const QString &script) override;

    void clearHttpCacheImpl(std::function<void()> completion) override;
    void deleteAllCookiesImpl(std::function<void()> completion) override;
    void clearDomStorageImpl(std::function<void()> completion) override;
    void clearSiteDataImpl(const QString &origin, std::function<void()> completion) override;

    void startDownloadImpl(quint64 id, const QUrl &url, const QString &path) override;
    void cancelDownloadImpl(quint64 id) override;
    void pauseDownloadImpl(quint64 id) override;
    void resumeDownloadImpl(quint64 id) override;

    void captureSnapshotImpl(quint64 requestId) override;
    void findTextImpl(const QString &text, int flags) override;
    void stopFindImpl() override;
    void setZoomFactorImpl(qreal factor) override;
    void setHttpUserAgentImpl(const QString &userAgent) override;

    bool clearSiteDataSupportedImpl() const override { return MobileWebViewCapabilities::isClearSiteDataSupported(); }
    bool findSupportedImpl() const override { return MobileWebViewCapabilities::isFindSupported(); }
    bool hasNativeFindPanelImpl() const override { return MobileWebViewCapabilities::hasNativeFindPanel(); }
    bool inPageMediaPlaybackSupportedImpl() const override { return MobileWebViewCapabilities::isInPageMediaPlaybackSupported(); }
    bool pdfViewerSupportedImpl() const override { return MobileWebViewCapabilities::isPdfViewerSupported(); }

private:
    using Work = std::function<void(Page &)>;
    using Load = std::function<bool(Page &)>;
    using Clear = std::function<void(Page &, const std::shared_ptr<void> &done)>;

    void onViewCreated(HRESULT code, const std::shared_ptr<WebView2View> &view);
    void connectView();
    void onProcessFailed(COREWEBVIEW2_PROCESS_FAILED_KIND kind);
    void onBridgeMessage(const QString &message);
    void whenReady(Work work);
    void startLoad(Load load);
    void startWaitingLoad();
    void reload(bool pastCache);
    void installScripts();
    void place();
    void clear(Clear work, std::function<void()> completion);
    void clearKinds(COREWEBVIEW2_BROWSING_DATA_KINDS kinds, std::function<void()> completion);
    std::shared_ptr<void> atEndOnQtLoop(std::function<void()> completion);
    void failDownload(quint64 id, const QString &reason);

    ViewGuard m_life; // of the backend
    ViewGuard m_guard; // of the view
    std::unique_ptr<Page> m_page;
    bool m_viewExists = false; // or is being created
    WebView2Profile m_profile;
    QList<Work> m_waiting;
    Load m_load;

    QList<PageScript> m_scripts;
    bool m_scriptsInstalled = true;
    QStringList m_bridgeOrigins;

    std::unique_ptr<HostWindow> m_host;
    HWND m_parent = nullptr;
    QRect m_bounds;
    UINT m_dpi = 0;
};

} // namespace

WindowsWebViewPrivate::WindowsWebViewPrivate(MobileWebViewBackend *q)
    : MobileWebViewBackendPrivate(q)
    , m_life(q)
{
    m_defaultHttpUserAgent = knownDefaultUserAgent();
    if (!m_defaultHttpUserAgent.isEmpty())
        return;
    QTimer::singleShot(kUserAgentDelayMs, q, [this, q]() {
        if (m_viewExists)
            return;
        withDefaultUserAgent([this, life = m_life](const QString &userAgent) {
            if (life.alive())
                setDefaultHttpUserAgent(userAgent);
        });
    });
}

WindowsWebViewPrivate::~WindowsWebViewPrivate()
{
    destroyNativeView();
    m_life.end();
}

// ---------------------------------------------------------------------------
// The view
// ---------------------------------------------------------------------------

bool WindowsWebViewPrivate::initNativeView()
{
    m_profile = {};
    if (m_offTheRecord) {
        // Views with one name would share their data.
        m_profile.name = WebView2Runtime::newPrivateProfile();
        m_profile.offTheRecord = true;
        m_profile.endsWithView = true;
    } else if (!m_storageName.isEmpty()) {
        m_profile.name = storageProfileIdentifier(m_storageName).toString(QUuid::WithoutBraces);
    }
    m_viewStoreOffTheRecord = m_offTheRecord;
    m_viewStoreName = m_storageName;

    m_viewExists = true;
    m_guard = ViewGuard(q_ptr);
    // The page went with the view before.
    m_guard.post([this]() {
        setTitle({});
        setFavicon({});
        setCanGoBack(false);
        setCanGoForward(false);
        setHistoryState({}, -1);
    });
    const auto start = [this, guard = m_guard, profile = m_profile]() {
        createWebView2(profile, [this, guard](HRESULT code, const std::shared_ptr<WebView2View> &view) {
            if (guard.alive())
                onViewCreated(code, view);
            else if (qEnvironmentVariable("MWV_VARIANT") == QLatin1String("late"))
                QTimer::singleShot(1000, QCoreApplication::instance(), [view]() {});
        });
    };
    if (qEnvironmentVariable("MWV_VARIANT") == QLatin1String("coalesce"))
        m_guard.post(start);
    else
        start();
    return true;
}

void WindowsWebViewPrivate::destroyNativeView()
{
    trace(QStringLiteral("backend: destroy, page %1").arg(bool(m_page)));
    m_guard.end();
    if (m_page && m_host)
        m_host->takeKeyboard();
    if (m_page && m_page->empty && qEnvironmentVariable("MWV_VARIANT") != QLatin1String("takenclosesatonce"))
        closeLater(m_page->view);
    m_page.reset();
    m_viewExists = false;
    m_waiting.clear();
    m_load = nullptr;
    m_parent = nullptr;
    m_bounds = {};
}

void WindowsWebViewPrivate::onViewCreated(HRESULT code, const std::shared_ptr<WebView2View> &view)
{
    if (!view) {
        qWarning() << "MobileWebViewBackend: cannot create a WebView2:" << errorText(code);
        destroyNativeView();
        setLoading(false);
        return;
    }

    // The host may answer with an override, which the first request carries, or
    // by asking for another profile.
    const ViewGuard guard = m_guard;
    setDefaultHttpUserAgent(knownDefaultUserAgent());
    if (!guard.alive())
        return;

    m_page = std::make_unique<Page>(this, view, m_guard);
    connectView();
    setHttpUserAgentImpl(m_httpUserAgent);
    setZoomFactorImpl(m_zoomFactor);
    place();
    installScripts();
    const QList<Work> waiting = std::exchange(m_waiting, {});
    for (const Work &work : waiting)
        work(*m_page);
}

void WindowsWebViewPrivate::connectView()
{
    ICoreWebView2_27 *web = m_page->view->web.Get();
    m_page->bridge.onMessage = [this](const QString &message) { onBridgeMessage(message); };
    if (m_page->find)
        m_page->find->onResult = [this](int active, int count) { emit q_ptr->findTextResult(active, count); };

    on(web, &ICoreWebView2::add_NewWindowRequested, m_guard, [this](ICoreWebView2NewWindowRequestedEventArgs *args) {
        args->put_Handled(TRUE);
        const QUrl url(textOf(args, &ICoreWebView2NewWindowRequestedEventArgs::get_Uri));
        const bool byUser = valueOf(args, &ICoreWebView2NewWindowRequestedEventArgs::get_IsUserInitiated);
        m_guard.post([this, url, byUser]() { q_ptr->emitNewWindowRequested(url, byUser); });
    });
    on(web, &ICoreWebView2_8::add_IsDocumentPlayingAudioChanged, m_guard, [this, web](IUnknown *) {
        const bool playing = valueOf(web, &ICoreWebView2_8::get_IsDocumentPlayingAudio);
        m_guard.post([this, playing]() { setPlayingAudio(playing); });
    });
    ICoreWebView2Controller *controller = m_page->view->controller.Get();
    on(controller, &ICoreWebView2Controller::add_GotFocus, m_guard, [this, controller](IUnknown *) {
        if (m_host)
            m_host->pageGotKeyboard();
        if (!valueOf(controller, &ICoreWebView2Controller::get_IsVisible))
            m_guard.post([this]() { place(); }); // hidden in between, so it gives the keyboard away
    });
    on(web, &ICoreWebView2::add_ProcessFailed, m_guard, [this](ICoreWebView2ProcessFailedEventArgs *args) {
        const auto kind = valueOf(args, &ICoreWebView2ProcessFailedEventArgs::get_ProcessFailedKind);
        ComPtr<ICoreWebView2ProcessFailedEventArgs2> more;
        args->QueryInterface(IID_PPV_ARGS(&more));
        trace(QStringLiteral("process failed, kind %1 reason %2 exit code %3").arg(int(kind))
                  .arg(int(valueOf(more.Get(), &ICoreWebView2ProcessFailedEventArgs2::get_Reason)))
                  .arg(quint32(valueOf(more.Get(), &ICoreWebView2ProcessFailedEventArgs2::get_ExitCode)), 0, 16));
        m_guard.post([this, kind]() { onProcessFailed(kind); });
    });
}

void WindowsWebViewPrivate::onProcessFailed(COREWEBVIEW2_PROCESS_FAILED_KIND kind)
{
    switch (kind) {
    case COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED:
        m_page->navigation.rendererGone();
        m_page->bridge.rendererGone();
        break;
    case COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED:
        // Nothing works in this view any more: the next load makes a new one.
        WebView2Runtime::dropEnvironment(m_page->view->environment.Get());
        for (quint64 id : m_page->downloads.accepted())
            failDownload(id, QStringLiteral("The engine ended"));
        destroyNativeView();
        break;
    default:
        return;
    }
    notifyRenderProcessGone(true, false);
}

void WindowsWebViewPrivate::whenReady(Work work)
{
    if (m_page)
        work(*m_page);
    else if (m_viewExists)
        m_waiting.append(std::move(work));
}

// ---------------------------------------------------------------------------
// Its place in the window
// ---------------------------------------------------------------------------

void WindowsWebViewPrivate::setupNativeViewImpl()
{
    QQuickWindow *window = q_ptr->window();
    if (!window)
        return;
    if (!m_host || m_host->window() != window) {
        m_host = std::make_unique<HostWindow>(
            window, [this]() { place(); },
            [this]() {
                if (m_page)
                    m_page->view->controller->NotifyParentWindowPositionChanged();
            });
    }
    const bool createdNow = !m_viewExists;
    if (createdNow)
        initNativeView();
    m_nativeViewSetup = true;
    place();
    if (createdNow) {
        ensureBridgeInstalled();
        m_pendingRestoreState.clear();
        loadInitialContent();
    }
}

void WindowsWebViewPrivate::detachNativeViewFromSceneImpl()
{
    m_host.reset();
    place();
}

void WindowsWebViewPrivate::place()
{
    updateNativeVisibility(q_ptr->isVisible());
}

void WindowsWebViewPrivate::updateNativeGeometry(const QRectF &rect)
{
    const HWND host = m_host ? m_host->handle() : nullptr;
    if (!m_page || !host || rect.width() <= 0 || rect.height() <= 0)
        return;

    const qreal ratio = m_host->window()->devicePixelRatio();
    const QPointF corner = q_ptr->mapToScene(QPointF(0, 0));
    const QPoint topLeft = (corner * ratio).toPoint();
    const QPoint end = ((corner + QPointF(rect.width(), rect.height())) * ratio).toPoint();
    const QRect bounds(topLeft, end - QPoint(1, 1));
    const UINT dpi = GetDpiForWindow(host);
    if (bounds == m_bounds && dpi == m_dpi)
        return;
    m_bounds = bounds;
    m_dpi = dpi;
    // The page is as large as in other programs, whatever QT_SCALE_FACTOR says.
    // The text size that the user sets in Windows is left out.
    m_page->view->controller->put_RasterizationScale(dpi / 96.0);
    m_page->view->controller->put_Bounds({topLeft.x(), topLeft.y(), end.x(), end.y()});
}

// Puts the view into the window of the item, or out of sight without one.
void WindowsWebViewPrivate::updateNativeVisibility(bool visible)
{
    if (!m_page)
        return;
    const HWND host = m_host ? m_host->handle() : nullptr;
    const bool shown = host && m_host->isShown() && shouldShowNativeWebView(visible);
    // WebView2 draws only a visible view, so a hidden one is visible out of
    // sight while its picture is taken.
    const bool drawnApart = !shown && m_page->snapshots > 0;
    const HWND parent = host && !drawnApart ? host : parkingWindow();
    ICoreWebView2Controller3 *controller = m_page->view->controller.Get();

    if (!shown && m_host)
        m_host->takeKeyboard();
    if (parent != m_parent) {
        controller->put_IsVisible(FALSE);
        controller->put_ParentWindow(parent);
        m_parent = parent;
        m_bounds = {};
    }
    updateNativeGeometry(QRectF(0, 0, q_ptr->width(), q_ptr->height()));
    controller->put_IsVisible(shown || drawnApart);
}

void WindowsWebViewPrivate::updateInteractionEnabled(bool enabled)
{
    if (!enabled && m_host)
        m_host->takeKeyboard();
}

// ---------------------------------------------------------------------------
// Loads
// ---------------------------------------------------------------------------

void WindowsWebViewPrivate::startLoad(Load load)
{
    trace(QStringLiteral("backend: load, exists %1, page %2, set up %3").arg(m_viewExists).arg(bool(m_page)).arg(m_nativeViewSetup));
    if (!m_viewExists) {
        if (!m_nativeViewSetup)
            return; // setupNativeViewImpl() loads the last content
        initNativeView();
    }
    m_load = std::move(load);
    if (m_page) {
        m_page->navigation.beginLoad();
        startWaitingLoad();
    } else {
        setLoading(true); // also while the view comes up
        setLoaded(false);
        setLoadProgress(0);
    }
}

// A document runs only the scripts that are there when it starts.
void WindowsWebViewPrivate::startWaitingLoad()
{
    if (!m_page || !m_scriptsInstalled || !m_load)
        return;
    const Load load = std::exchange(m_load, nullptr);
    m_page->empty = false;
    if (!load(*m_page))
        m_page->navigation.failLoad();
}

void WindowsWebViewPrivate::loadUrlImpl(const QUrl &url)
{
    startLoad([url](Page &page) { return page.content.showUrl(url); });
}

void WindowsWebViewPrivate::loadHtmlImpl(const QString &html, const QUrl &baseUrl)
{
    startLoad([html, baseUrl](Page &page) { return page.content.showHtml(html, baseUrl); });
}

void WindowsWebViewPrivate::loadFileUrlImpl(const QString &fileUrl, const QString &readAccessUrl)
{
    startLoad([fileUrl, readAccessUrl](Page &page) { return page.content.showFile(fileUrl, readAccessUrl); });
}

void WindowsWebViewPrivate::reload(bool pastCache)
{
    if (m_load)
        return; // is about to start anyway
    if (!m_viewExists && m_nativeViewSetup) {
        loadInitialContent();
        return;
    }
    if (!m_page)
        return; // nothing was loaded yet
    m_load = [pastCache](Page &page) {
        page.navigation.reload(pastCache);
        return true;
    };
    startWaitingLoad();
}

void WindowsWebViewPrivate::reloadImpl()
{
    reload(false);
}

void WindowsWebViewPrivate::reloadAndBypassCacheImpl()
{
    reload(true);
}

void WindowsWebViewPrivate::stopImpl()
{
    const bool waited = bool(std::exchange(m_load, nullptr));
    if (m_page) {
        if (waited)
            m_page->navigation.failLoad();
        m_page->view->web->Stop();
    } else if (waited) {
        setLoading(false);
        setLoaded(false);
        setLoadProgress(0);
    }
}

void WindowsWebViewPrivate::goBackImpl()
{
    whenReady([](Page &page) { page.view->web->GoBack(); });
}

void WindowsWebViewPrivate::goForwardImpl()
{
    whenReady([](Page &page) { page.view->web->GoForward(); });
}

void WindowsWebViewPrivate::goBackOrForwardImpl(int offset)
{
    whenReady([offset](Page &page) { page.navigation.goBackOrForward(offset); });
}

void WindowsWebViewPrivate::clearHistoryImpl()
{
    whenReady([](Page &page) { page.navigation.clearHistory(); });
}

// ---------------------------------------------------------------------------
// Scripts
// ---------------------------------------------------------------------------

bool WindowsWebViewPrivate::installBridgeImpl(const QString &ns, const QStringList &origins,
                                              const QString &invokeKey, const QString &webChannelScriptPath)
{
    if (!m_viewExists)
        return false; // setupNativeViewImpl() installs it, with all scripts of the host
    m_bridgeOrigins = origins;
    m_scripts = pageScripts(ns, invokeKey, webChannelScriptPath, parseUserScripts(m_userScripts));
    installScripts();
    return !m_scripts.isEmpty();
}

void WindowsWebViewPrivate::installScripts()
{
    m_scriptsInstalled = false;
    if (!m_page)
        return;
    m_page->bridge.install(m_scripts, [this]() {
        m_scriptsInstalled = true;
        startWaitingLoad();
    });
}

void WindowsWebViewPrivate::updateAllowedOriginsImpl(const QStringList &origins)
{
    m_bridgeOrigins = origins;
}

void WindowsWebViewPrivate::onBridgeMessage(const QString &text)
{
    const auto message = parseBridgeMessage(text);
    if (!message || !message->isMainFrame || !isOriginAllowed(message->origin, m_bridgeOrigins))
        return;
    if (!MobileWebView::tryHandleInlineDownloadMessage(q_ptr, message->body))
        emit q_ptr->webMessageReceived(message->body, message->origin, true);
}

void WindowsWebViewPrivate::postMessageToJavaScript(const QString &json)
{
    whenReady([json](Page &page) {
        page.bridge.evaluate(pushMessageScript(json), WebView2Bridge::Gesture::None, [](const QVariant &, const QString &error) {
            if (!error.isEmpty())
                qWarning() << "MobileWebViewBackend: the page did not get a message:" << error;
        });
    });
}

void WindowsWebViewPrivate::evaluateJavaScript(const QString &script)
{
    const auto answer = std::make_shared<Answer<QVariant, QString>>(
        [q = q_ptr, life = m_life](HRESULT code, const QVariant &value, const QString &error) {
            const QString reason = FAILED(code) ? QStringLiteral("There is no page") : error;
            life.post([q, value, reason]() { emit q->javaScriptResult(value, reason); });
        });
    whenReady([script, answer](Page &page) {
        page.bridge.evaluate(script, WebView2Bridge::Gesture::User, [answer](const QVariant &value, const QString &error) {
            answer->give(S_OK, value, error);
        });
    });
}

// ---------------------------------------------------------------------------
// Stored data
// ---------------------------------------------------------------------------

std::shared_ptr<void> WindowsWebViewPrivate::atEndOnQtLoop(std::function<void()> completion)
{
    return atEnd([life = m_life, completion = std::move(completion)]() { life.post(completion); });
}

void WindowsWebViewPrivate::clear(Clear work, std::function<void()> completion)
{
    const auto started = std::make_shared<Answer<>>([](HRESULT code) {
        if (FAILED(code))
            qWarning() << "MobileWebViewBackend: there is nothing to clear without a view";
    });
    whenReady([work = std::move(work), started, done = atEndOnQtLoop(std::move(completion))](Page &page) {
        started->give(S_OK);
        work(page, done);
    });
}

void WindowsWebViewPrivate::clearKinds(COREWEBVIEW2_BROWSING_DATA_KINDS kinds, std::function<void()> completion)
{
    clear([kinds](Page &page, const std::shared_ptr<void> &done) {
        clearWebView2Data(page.view->profile.Get(), kinds, done);
    }, std::move(completion));
}

void WindowsWebViewPrivate::clearHttpCacheImpl(std::function<void()> completion)
{
    clearKinds(COREWEBVIEW2_BROWSING_DATA_KINDS_DISK_CACHE, std::move(completion));
}

void WindowsWebViewPrivate::deleteAllCookiesImpl(std::function<void()> completion)
{
    clearKinds(COREWEBVIEW2_BROWSING_DATA_KINDS_COOKIES, std::move(completion));
}

void WindowsWebViewPrivate::clearDomStorageImpl(std::function<void()> completion)
{
    clearKinds(COREWEBVIEW2_BROWSING_DATA_KINDS_ALL_DOM_STORAGE, std::move(completion));
}

void WindowsWebViewPrivate::clearSiteDataImpl(const QString &origin, std::function<void()> completion)
{
    clear([origin](Page &page, const std::shared_ptr<void> &done) {
        clearWebView2SiteData(*page.view, &page.devTools, QUrl(origin), done);
        // It belongs to the view, not to the profile.
        page.bridge.evaluate(QStringLiteral("sessionStorage.clear()"), WebView2Bridge::Gesture::None,
                             [done](const QVariant &, const QString &) {});
    }, std::move(completion));
}

// ---------------------------------------------------------------------------
// Downloads
// ---------------------------------------------------------------------------

void WindowsWebViewPrivate::failDownload(quint64 id, const QString &reason)
{
    m_life.post([this, id, reason]() { onDownloadFinished(id, false, reason); });
}

void WindowsWebViewPrivate::startDownloadImpl(quint64 id, const QUrl &url, const QString &path)
{
    if (m_page && m_page->downloads.accept(id, path))
        return;
    const auto started = std::make_shared<Answer<>>([this, life = m_life, id](HRESULT code) {
        if (FAILED(code) && life.alive())
            failDownload(id, QStringLiteral("There is no page"));
    });
    whenReady([this, id, url, path, started](Page &page) {
        started->give(S_OK);
        WebView2Profile profile = m_profile;
        profile.endsWithView = false;
        page.downloads.fetch(id, url, path, profile, m_httpUserAgent);
    });
}

void WindowsWebViewPrivate::cancelDownloadImpl(quint64 id)
{
    whenReady([id](Page &page) { page.downloads.cancel(id); });
}

void WindowsWebViewPrivate::pauseDownloadImpl(quint64 id)
{
    whenReady([id](Page &page) { page.downloads.pause(id); });
}

void WindowsWebViewPrivate::resumeDownloadImpl(quint64 id)
{
    whenReady([id](Page &page) { page.downloads.resume(id); });
}

// ---------------------------------------------------------------------------
// The rest
// ---------------------------------------------------------------------------

void WindowsWebViewPrivate::captureSnapshotImpl(quint64 requestId)
{
    const auto ready = [this, life = m_life, requestId](const QImage &image) {
        life.post([this, requestId, image]() { notifySnapshotReady(requestId, image); });
    };
    if (!m_page) {
        ready({});
        return;
    }

    ++m_page->snapshots;
    place();
    const auto answer = std::make_shared<Answer<QImage>>([this, guard = m_guard, ready](HRESULT, const QImage &image) {
        guard.post([this]() {
            --m_page->snapshots;
            place();
        });
        ready(image);
    });
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(nullptr, 0));
    m_page->view->web->CapturePreview(
        COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, stream.Get(),
        Callback<ICoreWebView2CapturePreviewCompletedHandler>([answer, stream](HRESULT code) -> HRESULT {
            answer->give(code, SUCCEEDED(code) ? imageFrom(stream.Get()) : QImage());
            return S_OK;
        }).Get());
    QTimer::singleShot(kSnapshotTimeoutMs, q_ptr, [answer]() { answer->give(E_ABORT, {}); });
}

void WindowsWebViewPrivate::findTextImpl(const QString &text, int flags)
{
    whenReady([text, flags](Page &page) {
        if (page.find)
            page.find->find(text, flags & 1, flags & 2);
    });
}

void WindowsWebViewPrivate::stopFindImpl()
{
    whenReady([](Page &page) {
        if (page.find)
            page.find->stop();
    });
}

void WindowsWebViewPrivate::setZoomFactorImpl(qreal factor)
{
    if (m_page)
        m_page->view->controller->put_ZoomFactor(factor);
}

void WindowsWebViewPrivate::setHttpUserAgentImpl(const QString &userAgent)
{
    if (m_page)
        m_page->view->settings->put_UserAgent(wide(userAgent.isEmpty() ? knownDefaultUserAgent() : userAgent));
}

MobileWebViewBackendPrivate *createPlatformBackend(MobileWebViewBackend *q)
{
    if (MobileWebViewCapabilities::isAvailable())
        return new WindowsWebViewPrivate(q);
    return createUnavailableBackend(q);
}
