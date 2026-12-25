#include "MobileWebView/mobilewebviewbackend.h"
#include "MobileWebView/mobilewebviewdownload.h"
#include "mobilewebviewbackend_p.h"
#include "snapshotimageprovider.h"
#include "snapshotitem.h"
#include "webchanneltransport.h"
#include "origin_utils.h"
#include "downloadregistry.h"
#include "downloadpolicy.h"
#include "freezecontroller.h"
#include "inlinedownloadcodec.h"
#include "inlinedownloadmessage.h"

#include <QUuid>
#include <utility>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QPointer>
#include <QPointF>
#include <QQmlEngine>
#include <QtQml>
#include <QSet>
#include <QTimer>
#include <QtMath>
#include <QQuickView>
#include <QQuickWindow>
#include <memory>
#include <mutex>
#include <tuple>

namespace {
bool isContentUri(const QUrl &url)
{
    return url.scheme().compare(QLatin1String("content"), Qt::CaseInsensitive) == 0
        && !url.host().isEmpty();
}

// The path with symlinks resolved as far as it exists (/var and /private/var
// are one directory on Darwin); the part that does not exist yet is only cleaned.
QString resolvedPath(const QString &path)
{
    QString existing = QDir::cleanPath(path);
    QString rest;
    while (!QFileInfo::exists(existing)) {
        const qsizetype slash = existing.lastIndexOf(QLatin1Char('/'));
        if (slash <= 0) {
            return QDir::cleanPath(path);
        }
        rest.prepend(existing.mid(slash));
        existing.truncate(slash);
    }
    const QString canonical = QFileInfo(existing).canonicalFilePath();
    return canonical.isEmpty() ? QDir::cleanPath(path) : canonical + rest;
}

// Whether a file Read Grant (the file itself, or a directory holding it)
// covers the file.
bool fileGrantCovers(const QUrl &grantUrl, const QUrl &fileUrl)
{
    const QString root = resolvedPath(grantUrl.toLocalFile());
    const QString file = resolvedPath(fileUrl.toLocalFile());
    return file == root
        || file.startsWith(root.endsWith(QLatin1Char('/')) ? root : root + QLatin1Char('/'));
}

// Delay before hiding native WebView after overlay is ready (freeze) and before removing overlay (unfreeze).
constexpr int kFreezeOverlayFrameDelayMs = 48;

QString snapshotImageProviderKey(const MobileWebViewBackend *backend)
{
    return QStringLiteral("mwv") + QString::number(reinterpret_cast<quintptr>(backend), 16);
}

void ensureSnapshotImageProviderRegistered(QQmlEngine *engine)
{
    if (!engine) {
        return;
    }

    static QMutex mutex;
    static QSet<QQmlEngine *> registered;

    {
        QMutexLocker locker(&mutex);
        if (registered.contains(engine)) {
            return;
        }
        registered.insert(engine);
    }

    const QString providerId = QStringLiteral("mobilewebview-snapshot");
    if (!engine->imageProvider(providerId)) {
        engine->addImageProvider(providerId, new MobileWebViewSnapshotImageProvider());
    }

    QQmlEngine *raw = engine;
    QObject::connect(engine, &QObject::destroyed, [raw]() {
        QMutexLocker lock(&mutex);
        registered.remove(raw);
    });
}
} // namespace

// =============================================================================
// MobileWebViewBackendPrivate - Common implementation
// =============================================================================

MobileWebViewBackendPrivate::MobileWebViewBackendPrivate(MobileWebViewBackend *q)
    : q_ptr(q)
{
    if (!q)
        return;
    m_downloadRegistry = std::make_unique<DownloadRegistry>(
        q,
        [this](MobileWebViewDownload *download, const QString &token) {
            if (download)
                emit q_ptr->downloadRequested(download, token);
        },
        &m_downloadTransfer);

    FreezeController::Callbacks freezeCb;
    freezeCb.captureSnapshot = [this](quint64 requestId) {
        captureSnapshotImpl(requestId);
    };
    freezeCb.applyOverlay = [this](const QImage &image) {
        if (!m_snapshotItem)
            m_snapshotItem = new MobileWebViewSnapshotItem(q_ptr);
        if (!m_freezeClipStateStored) {
            m_clipStateBeforeFreeze = q_ptr->clip();
            m_freezeClipStateStored = true;
        }
        q_ptr->setClip(true);
        m_snapshotItem->setImage(image);
        m_snapshotItem->setVisible(true);
        applyFreezeOverlaySizeFromImage(image);
    };
    freezeCb.hideOverlay = [this]() {
        if (m_snapshotItem) {
            m_snapshotItem->deleteLater();
            m_snapshotItem = nullptr;
        }
    };
    freezeCb.unfreezeFromFrozen = [this]() {
        MobileWebViewSnapshotItem *overlay = m_snapshotItem;
        m_snapshotItem = nullptr;
        QTimer::singleShot(kFreezeOverlayFrameDelayMs, q_ptr, [overlay]() {
            if (overlay)
                overlay->deleteLater();
        });
    };
    freezeCb.restoreClip = [this]() { restoreClipState(); };
    freezeCb.updateNativeVisibility = [this]() {
        updateNativeVisibility(q_ptr->isVisible());
    };
    freezeCb.emitFreezeChanged = [this]() { emit q_ptr->freezeChanged(); };
    freezeCb.scheduleMarkFrozen = [this](quint64 token) {
        QPointer<MobileWebViewBackend> guard(q_ptr);
        QTimer::singleShot(kFreezeOverlayFrameDelayMs, q_ptr, [this, guard, token]() {
            if (!guard || !m_freeze)
                return;
            m_freeze->markFrozen(token);
        });
    };
    freezeCb.deliverPublicSnapshot = [this](quint64 /*requestId*/, const QImage &image,
                                            QSize targetSize, qreal dpr) {
        const QString key = snapshotImageProviderKey(q_ptr);
        const bool ok = !image.isNull();
        QUrl imageUrl;
        if (ok) {
            QImage out = image;
            if (targetSize.isValid() && targetSize.width() > 0 && targetSize.height() > 0) {
                const int tw = qRound(targetSize.width() * dpr);
                const int th = qRound(targetSize.height() * dpr);
                if (tw > 0 && th > 0) {
                    out = image.scaled(QSize(tw, th), Qt::KeepAspectRatio,
                                       Qt::SmoothTransformation);
                }
            }
            MobileWebViewSnapshotImageProvider::registerImage(key, out);
            imageUrl = QUrl(QStringLiteral("image://mobilewebview-snapshot/") + key);
        } else {
            MobileWebViewSnapshotImageProvider::releaseImage(key);
        }
        emit q_ptr->snapshotReady(imageUrl, ok);
    };
    freezeCb.warnEmptyFreezeSnapshot = []() {
        qWarning() << "MobileWebViewBackend: freeze snapshot failed or empty";
    };
    m_freeze = std::make_unique<FreezeController>(std::move(freezeCb));
}

MobileWebViewBackendPrivate::~MobileWebViewBackendPrivate()
{
    QObject::disconnect(m_afterAnimatingConnection);
}

// Default data-clearing implementations: complete immediately so the
// beginClear/endClear busy counter never hangs on platforms without support.

void MobileWebViewBackendPrivate::clearHttpCacheImpl(std::function<void()> completion)
{
    if (completion) {
        completion();
    }
}

void MobileWebViewBackendPrivate::deleteAllCookiesImpl(std::function<void()> completion)
{
    if (completion) {
        completion();
    }
}

void MobileWebViewBackendPrivate::clearDomStorageImpl(std::function<void()> completion)
{
    if (completion) {
        completion();
    }
}

void MobileWebViewBackendPrivate::clearSiteDataImpl(const QString &origin,
                                                    std::function<void()> completion)
{
    Q_UNUSED(origin)
    if (completion) {
        completion();
    }
}

// Default local-file load: a plain URL load. Darwin and Android override it.
void MobileWebViewBackendPrivate::loadFileUrlImpl(const QString &fileUrl,
                                                  const QString &readAccessDirUrl)
{
    Q_UNUSED(readAccessDirUrl)
    loadUrlImpl(QUrl(fileUrl));
}

// Default download implementation: report the download as Interrupted via the
// same onDownloadFinished path platforms use, queued so the host sees the
// InProgress -> Interrupted transition after accept() returns.
void MobileWebViewBackendPrivate::startDownloadImpl(quint64 downloadId, const QUrl &url,
                                                    const QString &destinationPath)
{
    Q_UNUSED(url)
    Q_UNUSED(destinationPath)
    QPointer<MobileWebViewBackend> guard(q_ptr);
    QMetaObject::invokeMethod(q_ptr, [this, guard, downloadId]() {
        if (!guard) {
            return;
        }
        onDownloadFinished(downloadId, false,
                           QStringLiteral("Downloads not supported on this platform"));
    }, Qt::QueuedConnection);
}

void MobileWebViewBackendPrivate::pauseDownloadImpl(quint64 downloadId)
{
    QPointer<MobileWebViewBackend> guard(q_ptr);
    QMetaObject::invokeMethod(q_ptr, [this, guard, downloadId]() {
        if (!guard)
            return;
        onDownloadFinished(downloadId, false, QStringLiteral("Pause not supported"));
    }, Qt::QueuedConnection);
}

void MobileWebViewBackendPrivate::resumeDownloadImpl(quint64 downloadId)
{
    QPointer<MobileWebViewBackend> guard(q_ptr);
    QMetaObject::invokeMethod(q_ptr, [this, guard, downloadId]() {
        if (!guard)
            return;
        onDownloadFinished(downloadId, false, QStringLiteral("Resume not supported"));
    }, Qt::QueuedConnection);
}

void MobileWebViewBackendPrivate::syncNativeGeometryFromScene()
{
    if (!m_nativeViewSetup || !q_ptr->isVisible()) {
        return;
    }

    const qreal w = q_ptr->width();
    const qreal h = q_ptr->height();
    if (w <= 0 || h <= 0) {
        return;
    }

    updateNativeGeometry(QRectF(0, 0, w, h));
}

void MobileWebViewBackendPrivate::detachNativeViewFromScene()
{
    if (m_freeze && m_freeze->state() != FreezeState::Idle)
        m_freeze->clear();
    updateNativeVisibility(false);
    detachNativeViewFromSceneImpl();
}

void MobileWebViewBackendPrivate::setLoading(bool loading)
{
    if (m_loading != loading) {
        m_loading = loading;
        emit q_ptr->loadingChanged();
    }
}

void MobileWebViewBackendPrivate::setLoaded(bool loaded)
{
    if (m_loaded != loaded) {
        m_loaded = loaded;
        emit q_ptr->loadedChanged();
    }
}

void MobileWebViewBackendPrivate::setTitle(const QString &title)
{
    if (m_title != title) {
        m_title = title;
        emit q_ptr->titleChanged();
    }
}

void MobileWebViewBackendPrivate::setCanGoBack(bool canGoBack)
{
    if (m_canGoBack != canGoBack) {
        m_canGoBack = canGoBack;
        emit q_ptr->canGoBackChanged();
    }
}

void MobileWebViewBackendPrivate::setCanGoForward(bool canGoForward)
{
    if (m_canGoForward != canGoForward) {
        m_canGoForward = canGoForward;
        emit q_ptr->canGoForwardChanged();
    }
}

void MobileWebViewBackendPrivate::setHistoryState(const QVariantList &historyItems, int currentHistoryIndex)
{
    if (m_historyItems != historyItems) {
        m_historyItems = historyItems;
        emit q_ptr->historyItemsChanged();
    }

    if (m_currentHistoryIndex != currentHistoryIndex) {
        m_currentHistoryIndex = currentHistoryIndex;
        emit q_ptr->currentHistoryIndexChanged();
    }
}

void MobileWebViewBackendPrivate::setLoadProgress(int progress)
{
    if (m_loadProgress != progress) {
        m_loadProgress = progress;
        emit q_ptr->loadProgressChanged();
    }
}

void MobileWebViewBackendPrivate::setFavicon(const QString &favicon)
{
    if (m_favicon != favicon) {
        m_favicon = favicon;
        emit q_ptr->faviconChanged();
    }
}

void MobileWebViewBackendPrivate::updateUrlState(const QUrl &url)
{
    m_pageUrl = url;
    m_shownUrl = url;
    allowOnlyOriginOf(url);
    if (m_url == url) {
        return;
    }
    m_url = url;
    // Keep the file-load replay pointing at whatever the view actually shows:
    // a navigation to another local file stays a file load (the granted
    // directory still covers it), and so does the way back to one the host has
    // opened, under its own grant; leaving file:// drops the recorded load so a
    // later recreate replays the live URL instead of the stale file.
    // A fragment change keeps the recorded URL, spelled as the host named it.
    m_hasLastFileUrl = isLocalPreviewUrl(url) && !m_lastFileUrl.isEmpty();
    const QUrl file = url.adjusted(QUrl::RemoveFragment);
    if (m_hasLastFileUrl && QUrl(m_lastFileUrl).adjusted(QUrl::RemoveFragment) != file) {
        std::tie(m_lastFileUrl, m_lastFileReadAccessUrl) =
            m_fileLoads.value(file, {url.toString(QUrl::FullyEncoded), m_lastFileReadAccessUrl});
    }
    emit q_ptr->urlChanged();
}

void MobileWebViewBackendPrivate::loadOpenedNothing()
{
    if (m_shownUrl.isEmpty()) {
        return;
    }
    // An engine may not tell that it has gone to another part of the page on show.
    updateUrlState(m_url.matches(m_shownUrl, QUrl::RemoveFragment) ? m_url : m_shownUrl);
}

// A javascript: URL opens no page, its script runs in the one on show.
bool MobileWebViewBackendPrivate::runScriptOf(const QUrl &url)
{
    if (url.scheme() != QLatin1String("javascript")) {
        return false;
    }
    evaluateInPageWorld(QUrl::fromPercentEncoding(url.toEncoded(QUrl::RemoveScheme)));
    return true;
}

bool MobileWebViewBackendPrivate::isLocalPreviewUrl(const QUrl &url) const
{
    return url.isLocalFile() || (readsContentUrisImpl() && isContentUri(url));
}

void MobileWebViewBackendPrivate::updateAllowedOrigins(const QStringList &origins)
{
    if (m_hostListsOrigins) {
        setHostOrigins(origins);
        if (m_bridgeInstalled) {
            installHostBridge();
        }
        return;
    }

    QStringList filtered;
    for (const QString &origin : origins) {
        if (!origin.isEmpty() && !filtered.contains(origin)) {
            filtered.append(origin);
        }
    }

    if (m_allowedOrigins == filtered) {
        return;
    }

    m_allowedOrigins = filtered;

    if (m_transport) {
        m_transport->setAllowedOrigins(m_allowedOrigins);
    }

    updateAllowedOriginsImpl(m_allowedOrigins);
}

void MobileWebViewBackendPrivate::setHostOrigins(const QStringList &origins)
{
    m_hostListsOrigins = true;
    m_allowedOrigins.clear();
    for (const QString &origin : origins) {
        m_allowedOrigins += originSpellings(origin);
    }
    m_allowedOrigins.removeDuplicates();

    if (m_transport) {
        m_transport->setAllowedOrigins(m_allowedOrigins);
    }
}

void MobileWebViewBackendPrivate::allowOnlyOriginOf(const QUrl &url)
{
    if (m_hostListsOrigins || url.isEmpty()) {
        return;
    }
    const QString origin = extractOrigin(url);
    updateAllowedOrigins({origin.isEmpty() ? locationOrigin(url) : origin});
}

void MobileWebViewBackendPrivate::notifySnapshotReady(quint64 requestId, const QImage &image)
{
    if (!m_freeze)
        return;
    m_freeze->notifySnapshotReady(requestId, image);
}

void MobileWebViewBackendPrivate::clearFreezeState()
{
    if (!m_freeze)
        return;
    m_freeze->clear();
}

void MobileWebViewBackendPrivate::applyFreezeOverlaySizeFromImage(const QImage &image)
{
    if (!m_snapshotItem || !q_ptr || image.isNull()) {
        return;
    }

    qreal dpr = 1.0;
    if (QQuickWindow *window = q_ptr->window()) {
        dpr = window->devicePixelRatio();
    }
    if (dpr <= 0) {
        dpr = 1.0;
    }

    m_snapshotItem->setPosition(QPointF(0, 0));
    m_snapshotItem->setWidth(image.width() / dpr);
    m_snapshotItem->setHeight(image.height() / dpr);
}

void MobileWebViewBackendPrivate::restoreClipState()
{
    if (!q_ptr || !m_freezeClipStateStored) {
        return;
    }
    q_ptr->setClip(m_clipStateBeforeFreeze);
    m_freezeClipStateStored = false;
}

void MobileWebViewBackendPrivate::setupTransport()
{
    if (m_channel && !m_transport) {
        m_transport = new WebChannelTransport(q_ptr);
        
        m_transport->setAllowedOrigins(m_hostListsOrigins ? m_allowedOrigins : openedOrigins());

        // Set invokeKey if bridge is already installed
        if (m_bridgeInstalled && !m_invokeKey.isEmpty()) {
            m_transport->setInvokeKey(m_invokeKey);
        }
        
        // Connect sendMessageRequested -> postMessageToJavaScript
        QObject::connect(m_transport, &WebChannelTransport::sendMessageRequested,
                        q_ptr, [this](const QString &json) {
            sendToPage(json);
        });
        
        // Connect webMessageReceived -> transport
        QObject::connect(q_ptr, &MobileWebViewBackend::webMessageReceived,
                        m_transport, &WebChannelTransport::handleJsEnvelope);
        
        // Connect transport to channel
        m_channel->connectTo(m_transport);
    }
}

void MobileWebViewBackendPrivate::ensureBridgeInstalled()
{
    if (m_bridgeInstalled) {
        return;
    }

    if (m_hostListsOrigins) {
        installHostBridge();
        return;
    }

    m_invokeKey = QUuid::createUuid().toString(QUuid::WithoutBraces);

    m_bridgeInstalled = installBridgeImpl(
        m_webChannelNamespace,
        openedOrigins(),
        m_invokeKey,
        QString()
    );
    
    if (m_bridgeInstalled) {
        if (m_transport) {
            m_transport->setInvokeKey(m_invokeKey);
        }
    } else {
        qWarning() << "MobileWebViewBackend: Failed to install message bridge";
    }
}

QStringList MobileWebViewBackendPrivate::openedOrigins() const
{
    return m_allowedOrigins.isEmpty() ? QStringList{QStringLiteral("*")} : m_allowedOrigins;
}

bool MobileWebViewBackendPrivate::installHostBridge()
{
    // The native view hears every web page, so that one off the list can still
    // save what it made; onPageMessage() keeps it from the channel.
    QStringList heard{QStringLiteral("https://*"), QStringLiteral("http://*")};
    for (const QString &origin : std::as_const(m_allowedOrigins)) {
        if (!isOriginAllowed(origin, heard)) {
            heard.append(origin);
        }
    }

    m_bridgeInstalled = installBridgeImpl(m_webChannelNamespace, heard, m_invokeKey,
                                          m_webChannelScriptPath);
    if (m_bridgeInstalled && m_transport) {
        m_transport->setInvokeKey(m_invokeKey);
    }
    return m_bridgeInstalled;
}

bool MobileWebViewBackendPrivate::keepsPagesOut() const
{
    return m_hostListsOrigins && !m_allowedOrigins.contains(QLatin1String("*"));
}

bool MobileWebViewBackendPrivate::mayUseBridge(const QString &origin) const
{
    const bool anyPage = m_hostListsOrigins ? !keepsPagesOut() : m_allowedOrigins.isEmpty();
    return anyPage || isOriginAllowed(origin, m_allowedOrigins);
}

void MobileWebViewBackendPrivate::onPageMessage(const QString &message, const QString &origin,
                                                bool isMainFrame)
{
    if (MobileWebView::tryHandleInlineDownloadMessage(q_ptr, message)) {
        return;
    }
    m_pageUrl = QUrl(origin);
    if (!mayUseBridge(origin)) {
        qWarning() << "MobileWebViewBackend: ignoring a message from an origin off the list:" << origin;
        return;
    }
    emit q_ptr->webMessageReceived(message, origin, isMainFrame);
}

void MobileWebViewBackendPrivate::sendToPage(const QString &json)
{
    const QString origin = extractOrigin(m_pageUrl);
    if (keepsPagesOut()
        && !isOriginAllowed(origin.isEmpty() ? locationOrigin(m_pageUrl) : origin, m_allowedOrigins)) {
        return;
    }
    postMessageToJavaScript(json);
}

QString MobileWebViewBackendPrivate::messageRecipient() const
{
    if (!keepsPagesOut()) {
        return {};
    }
    return locationOrigin(m_pageUrl);
}

void MobileWebViewBackendPrivate::recreateNativeViewForStore()
{
    const QUrl urlToReload = m_url;

    clearFreezeState();
    cancelAllDownloads();
    m_bridgeInstalled = false;
    m_shownUrl.clear();
    m_savedState.clear();
    m_pendingRestoreState.clear();

    destroyNativeView();
    m_nativeViewSetup = false;

    if (!initNativeView()) {
        qWarning() << "MobileWebViewBackend: Failed to re-initialize native view";
        return;
    }

    m_viewStoreOffTheRecord = m_offTheRecord;
    m_viewStoreName = m_storageName;

    setupNativeViewImpl();
    setHttpUserAgentImpl(m_httpUserAgent);
    ensureBridgeInstalled();

    setLoading(true);
    setLoaded(false);

    if (m_hasLastHtml) {
        loadHtmlImpl(m_lastHtml, m_lastHtmlBaseUrl);
    } else if (m_hasLastFileUrl) {
        loadFileUrlImpl(m_lastFileUrl, m_lastFileReadAccessUrl);
    } else if (urlToReload.isValid() && !urlToReload.isEmpty()) {
        loadUrlImpl(urlToReload);
    }
}

MobileWebViewDownload *MobileWebViewBackendPrivate::createDownload(
    const QUrl &url,
    const QString &platformSuggestion,
    const QString &contentDisposition,
    const QString &mimeType,
    qint64 totalBytes)
{
    if (!m_downloadRegistry)
        return nullptr;
    return m_downloadRegistry->create(
        url, platformSuggestion, contentDisposition, mimeType, totalBytes);
}

void MobileWebViewBackendPrivate::emitDownloadRequested(MobileWebViewDownload *download)
{
    if (!m_downloadRegistry)
        return;
    m_downloadRegistry->emitRequested(download);
}

void MobileWebViewBackendPrivate::emitLinkLongPressed(const QUrl &linkUrl, const QUrl &imageUrl,
                                                      QPointF logicalPos)
{
    if (linkUrl.isEmpty() && imageUrl.isEmpty())
        return;
    emit q_ptr->linkLongPressed(linkUrl, imageUrl, logicalPos);
}

MobileWebViewDownload *MobileWebViewBackendPrivate::onDownloadDetected(
    const QUrl &url,
    const QString &platformSuggestion,
    const QString &contentDisposition,
    const QString &mimeType,
    qint64 totalBytes,
    const QString &token)
{
    if (!m_downloadRegistry)
        return nullptr;
    return m_downloadRegistry->onDetected(
        url, platformSuggestion, contentDisposition, mimeType, totalBytes, {}, token);
}

MobileWebViewDownload *MobileWebViewBackendPrivate::onInlineDownloadDetected(
    const QUrl &url,
    const QString &platformSuggestion,
    const QString &mimeType,
    QByteArray payload)
{
    if (!m_downloadRegistry)
        return nullptr;
    return m_downloadRegistry->onDetected(
        url, platformSuggestion, QString(), mimeType, -1, std::move(payload));
}

void MobileWebViewBackendPrivate::onDownloadProgress(quint64 downloadId,
                                                     qint64 receivedBytes,
                                                     qint64 totalBytes)
{
    if (!m_downloadRegistry)
        return;
    m_downloadRegistry->onProgress(downloadId, receivedBytes, totalBytes);
}

void MobileWebViewBackendPrivate::onDownloadFinished(quint64 downloadId,
                                                     bool ok,
                                                     const QString &error)
{
    if (!m_downloadRegistry)
        return;
    m_downloadRegistry->onFinished(downloadId, ok, error);
}

void MobileWebViewBackendPrivate::forgetDownload(quint64 downloadId)
{
    if (!m_downloadRegistry)
        return;
    m_downloadRegistry->forget(downloadId);
}

void MobileWebViewBackendPrivate::cancelAllDownloads()
{
    if (!m_downloadRegistry)
        return;
    m_downloadRegistry->cancelAll();
}

MobileWebViewDownload *MobileWebViewBackendPrivate::downloadById(quint64 downloadId) const
{
    if (!m_downloadRegistry)
        return nullptr;
    return m_downloadRegistry->downloadById(downloadId);
}

void MobileWebViewBackendPrivate::beginClear()
{
    if (m_pendingClears++ == 0) {
        emit q_ptr->clearingChanged();
    }
}

void MobileWebViewBackendPrivate::endClear()
{
    if (m_pendingClears > 0 && --m_pendingClears == 0) {
        emit q_ptr->clearingChanged();
    }
}

// =============================================================================
// MobileWebViewBackend - Public API implementation
// =============================================================================

MobileWebViewBackend::MobileWebViewBackend(QQuickItem *parent)
    : QQuickItem(parent)
    , d_ptr(createPlatformBackend(this))
{
#if defined(Q_OS_IOS) || defined(Q_OS_MACOS)
    static std::once_flag resourcesInitOnce;
    std::call_once(resourcesInitOnce, []() {
        Q_INIT_RESOURCE(customwebview);
    });
#endif
    setFlag(ItemHasContents, false);
}

MobileWebViewBackend::~MobileWebViewBackend()
{
    Q_D(MobileWebViewBackend);
    MobileWebViewSnapshotImageProvider::releaseImage(snapshotImageProviderKey(this));
    d->clearFreezeState();
    d->cancelAllDownloads();
}

void MobileWebViewBackend::requestSnapshot(const QSize &targetSize)
{
    Q_D(MobileWebViewBackend);
    QQmlEngine *engine = qmlEngine(this);
    if (!engine) {
        if (auto *qv = qobject_cast<QQuickView *>(window())) {
            engine = qv->engine();
        }
    }
    ensureSnapshotImageProviderRegistered(engine);
    if (!d->m_freeze)
        return;
    qreal dpr = 1.0;
    if (QQuickWindow *w = window())
        dpr = w->devicePixelRatio();
    d->m_freeze->beginPublicSnapshot(targetSize, dpr);
}

bool MobileWebViewBackend::loading() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_loading;
}

bool MobileWebViewBackend::loaded() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_loaded;
}

QUrl MobileWebViewBackend::url() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_url;
}

QString MobileWebViewBackend::title() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_title;
}

bool MobileWebViewBackend::canGoBack() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_canGoBack;
}

bool MobileWebViewBackend::canGoForward() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_canGoForward;
}

QVariantList MobileWebViewBackend::historyItems() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_historyItems;
}

int MobileWebViewBackend::currentHistoryIndex() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_currentHistoryIndex;
}

void MobileWebViewBackend::setUrl(const QUrl &url)
{
    Q_D(MobileWebViewBackend);
    if (!d->runScriptOf(url) && d->m_url != url) {
        d->m_url = url;
        // A plain URL load supersedes any recorded local-file load.
        d->m_hasLastFileUrl = false;
        emit urlChanged();

        d->allowOnlyOriginOf(url);
        d->ensureBridgeInstalled();
        d->loadUrlImpl(url);
    }
}

QVariantList MobileWebViewBackend::userScripts() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_userScripts;
}

void MobileWebViewBackend::setUserScripts(const QVariantList &scripts)
{
    Q_D(MobileWebViewBackend);
    if (d->m_userScripts != scripts) {
        d->m_userScripts = scripts;
        emit userScriptsChanged();
    }
}

QString MobileWebViewBackend::webChannelNamespace() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_webChannelNamespace;
}

void MobileWebViewBackend::setWebChannelNamespace(const QString &ns)
{
    Q_D(MobileWebViewBackend);
    if (d->m_webChannelNamespace != ns) {
        d->m_webChannelNamespace = ns;
        emit webChannelNamespaceChanged();
    }
}

QWebChannel* MobileWebViewBackend::webChannel() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_channel;
}

void MobileWebViewBackend::setWebChannel(QWebChannel *channel)
{
    Q_D(MobileWebViewBackend);
    if (d->m_channel == channel)
        return;
    
    d->m_channel = channel;
    
    // Create transport if needed
    d->setupTransport();
    
    // Ensure bridge is installed when channel is set (handles race condition where setWebChannel is called after loadUrl)
    if (d->m_channel && !d->m_bridgeInstalled) {
        d->ensureBridgeInstalled();
    }
    
    emit webChannelChanged();
}

void MobileWebViewBackend::updateUrlState(const QUrl &url)
{
    Q_D(MobileWebViewBackend);
    d->updateUrlState(url);
}

void MobileWebViewBackend::updateAllowedOrigins(const QStringList &origins)
{
    Q_D(MobileWebViewBackend);
    d->updateAllowedOrigins(origins);
}

void MobileWebViewBackend::setLoadingState(bool loading)
{
    Q_D(MobileWebViewBackend);
    d->setLoading(loading);
}

void MobileWebViewBackend::setLoadedState(bool loaded)
{
    Q_D(MobileWebViewBackend);
    d->setLoaded(loaded);
}

void MobileWebViewBackend::setTitle(const QString &title)
{
    Q_D(MobileWebViewBackend);
    d->setTitle(title);
}

void MobileWebViewBackend::setCanGoBack(bool canGoBack)
{
    Q_D(MobileWebViewBackend);
    d->setCanGoBack(canGoBack);
}

void MobileWebViewBackend::setCanGoForward(bool canGoForward)
{
    Q_D(MobileWebViewBackend);
    d->setCanGoForward(canGoForward);
}

void MobileWebViewBackend::setHistoryState(const QVariantList &historyItems, int currentHistoryIndex)
{
    Q_D(MobileWebViewBackend);
    d->setHistoryState(historyItems, currentHistoryIndex);
}

void MobileWebViewBackend::emitNewWindowRequested(const QUrl &url, bool userInitiated)
{
    emit newWindowRequested(url, userInitiated);
}

MobileWebViewDownload *MobileWebViewBackend::beginDownload(const QUrl &url,
                                                          const QString &suggestedFileName,
                                                          const QString &mimeType,
                                                          qint64 totalBytes,
                                                          const QString &contentDisposition)
{
    Q_D(MobileWebViewBackend);
    return d->onDownloadDetected(url, suggestedFileName, contentDisposition, mimeType, totalBytes);
}

MobileWebViewDownload *MobileWebViewBackend::beginInlineDownload(const QUrl &url,
                                                                const QString &suggestedFileName,
                                                                const QString &mimeType,
                                                                const QString &base64Payload)
{
    Q_D(MobileWebViewBackend);
    if (!MobileWebView::DownloadPolicy::isInlineUrl(url))
        return nullptr;

    const auto decoded = MobileWebView::InlineDownloadCodec::decodeBase64(base64Payload);
    if (!decoded.ok)
        return nullptr;

    return d->onInlineDownloadDetected(url, suggestedFileName, mimeType, decoded.bytes);
}

namespace MobileWebView {

bool tryHandleInlineDownloadMessage(MobileWebViewBackend *backend, const QString &message)
{
    const auto envelope = parseInlineDownloadMessage(message);
    if (!envelope)
        return false;

    // Consumed either way — never forward mwvDownload packets to WebChannel.
    if (backend) {
        // Empty payload = http(s) <a download> → downloadUrl (re-check scheme).
        if (envelope->base64.isEmpty()
                && MobileWebView::DownloadPolicy::isSupportedUrl(envelope->url)) {
            backend->downloadUrl(envelope->url, envelope->fileName);
        } else {
            backend->beginInlineDownload(
                envelope->url, envelope->fileName, envelope->mimeType, envelope->base64);
        }
    }
    return true;
}

} // namespace MobileWebView

MobileWebViewDownload *MobileWebViewBackend::createDownload(const QUrl &url,
                                                            const QString &suggestedFileName,
                                                            const QString &mimeType,
                                                            qint64 totalBytes,
                                                            const QString &contentDisposition)
{
    Q_D(MobileWebViewBackend);
    return d->createDownload(url, suggestedFileName, contentDisposition, mimeType, totalBytes);
}

void MobileWebViewBackend::emitDownloadRequested(MobileWebViewDownload *download)
{
    Q_D(MobileWebViewBackend);
    d->emitDownloadRequested(download);
}

void MobileWebViewBackend::reportDownloadProgress(quint64 downloadId,
                                                  qint64 receivedBytes,
                                                  qint64 totalBytes)
{
    Q_D(MobileWebViewBackend);
    d->onDownloadProgress(downloadId, receivedBytes, totalBytes);
}

void MobileWebViewBackend::reportDownloadFinished(quint64 downloadId,
                                                  bool ok,
                                                  const QString &error)
{
    Q_D(MobileWebViewBackend);
    d->onDownloadFinished(downloadId, ok, error);
}

void MobileWebViewBackend::downloadUrl(const QUrl &url, const QString &suggestedFileName,
                                       const QString &token)
{
    Q_D(MobileWebViewBackend);
    d->requestUrlDownloadImpl(url, suggestedFileName, token);
}

bool MobileWebViewBackend::interactionEnabled() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_interactionEnabled;
}

void MobileWebViewBackend::setInteractionEnabled(bool enabled)
{
    Q_D(MobileWebViewBackend);
    if (d->m_interactionEnabled != enabled) {
        d->m_interactionEnabled = enabled;
        d->updateInteractionEnabled(enabled);
        emit interactionEnabledChanged();
    }
}

int MobileWebViewBackend::loadProgress() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_loadProgress;
}

QString MobileWebViewBackend::favicon() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_favicon;
}

qreal MobileWebViewBackend::zoomFactor() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_zoomFactor;
}

bool MobileWebViewBackend::findSupported() const
{
    Q_D(const MobileWebViewBackend);
    return d->findSupportedImpl();
}

bool MobileWebViewBackend::hasNativeFindPanel() const
{
    Q_D(const MobileWebViewBackend);
    return d->hasNativeFindPanelImpl();
}

bool MobileWebViewBackend::clearSiteDataSupported() const
{
    Q_D(const MobileWebViewBackend);
    return d->clearSiteDataSupportedImpl();
}

bool MobileWebViewBackend::inPageMediaPlaybackSupported() const
{
    Q_D(const MobileWebViewBackend);
    return d->inPageMediaPlaybackSupportedImpl();
}

bool MobileWebViewBackend::pdfViewerSupported() const
{
    Q_D(const MobileWebViewBackend);
    return d->pdfViewerSupportedImpl();
}

bool MobileWebViewBackend::freeze() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_freeze
        && d->m_freeze->state() != MobileWebViewBackendPrivate::FreezeState::Idle;
}

bool MobileWebViewBackend::offTheRecord() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_offTheRecord;
}

void MobileWebViewBackend::setOffTheRecord(bool offTheRecord)
{
    Q_D(MobileWebViewBackend);
    if (d->m_offTheRecord == offTheRecord) {
        return;
    }

    d->m_offTheRecord = offTheRecord;
    emit offTheRecordChanged();

    if (d->m_nativeViewSetup) {
        d->recreateNativeViewForStore();
    }
}

QString MobileWebViewBackend::storageName() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_storageName;
}

void MobileWebViewBackend::setStorageName(const QString &storageName)
{
    Q_D(MobileWebViewBackend);
    if (d->m_storageName == storageName) {
        return;
    }

    d->m_storageName = storageName;
    emit storageNameChanged();

    if (d->m_nativeViewSetup && !d->m_offTheRecord) {
        d->recreateNativeViewForStore();
    }
}

QString MobileWebViewBackend::httpUserAgent() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_httpUserAgent;
}

QString MobileWebViewBackend::defaultHttpUserAgent() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_defaultHttpUserAgent;
}

void MobileWebViewBackendPrivate::setDefaultHttpUserAgent(const QString &userAgent)
{
    if (m_defaultHttpUserAgent == userAgent) {
        return;
    }
    m_defaultHttpUserAgent = userAgent;
    emit q_ptr->defaultHttpUserAgentChanged();
}

void MobileWebViewBackend::setHttpUserAgent(const QString &httpUserAgent)
{
    Q_D(MobileWebViewBackend);
    if (d->m_httpUserAgent == httpUserAgent) {
        return;
    }

    d->m_httpUserAgent = httpUserAgent;
    emit httpUserAgentChanged();
    d->setHttpUserAgentImpl(httpUserAgent);
}

bool MobileWebViewBackend::clearing() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_pendingClears > 0;
}

bool MobileWebViewBackend::playingAudio() const
{
    Q_D(const MobileWebViewBackend);
    return d->m_playingAudio;
}

QByteArray MobileWebViewBackend::saveState() const
{
    Q_D(const MobileWebViewBackend);
    if (!d->m_pendingRestoreState.isEmpty())
        return d->m_pendingRestoreState;
    return d->m_savedState;
}

void MobileWebViewBackend::restoreState(const QByteArray &state)
{
    Q_D(MobileWebViewBackend);
    if (state.isEmpty())
        return;

    if (!d->m_nativeViewSetup) {
        d->m_pendingRestoreState = state;
        return;
    }
    d->ensureBridgeInstalled();
    d->restoreStateImpl(state);
}

void MobileWebViewBackend::terminateRenderer()
{
    Q_D(MobileWebViewBackend);
    d->terminateRendererImpl();
}

void MobileWebViewBackendPrivate::setPlayingAudio(bool playing)
{
    if (m_playingAudio == playing)
        return;
    m_playingAudio = playing;
    emit q_ptr->playingAudioChanged();
}

void MobileWebViewBackendPrivate::setSavedState(const QByteArray &state)
{
    if (!state.isEmpty())
        m_savedState = state;
}

void MobileWebViewBackendPrivate::notifyRenderProcessGone(bool crashed, bool willRevive)
{
    m_shownUrl.clear();
    setLoading(false);
    setPlayingAudio(false);
    emit q_ptr->renderProcessGone(crashed, willRevive);
}

void MobileWebViewBackendPrivate::loadInitialContent()
{
    if (!m_pendingRestoreState.isEmpty()) {
        const QByteArray state = std::exchange(m_pendingRestoreState, QByteArray());
        restoreStateImpl(state);
    } else if (m_hasLastHtml) {
        loadHtmlImpl(m_lastHtml, m_lastHtmlBaseUrl);
    } else if (m_hasLastFileUrl) {
        loadFileUrlImpl(m_lastFileUrl, m_lastFileReadAccessUrl);
    } else if (m_url.isValid() && !m_url.isEmpty()) {
        loadUrlImpl(m_url);
    }
}

void MobileWebViewBackend::setFreeze(bool freeze)
{
    Q_D(MobileWebViewBackend);
    if (!d->m_freeze)
        return;

    if (freeze) {
        d->m_freeze->beginFreeze();
        return;
    }

    d->m_freeze->endFreeze();
}

void MobileWebViewBackend::setZoomFactor(qreal factor)
{
    Q_D(MobileWebViewBackend);
    if (!qFuzzyCompare(d->m_zoomFactor, factor)) {
        d->m_zoomFactor = factor;
        d->setZoomFactorImpl(factor);
        emit zoomFactorChanged();
    }
}

void MobileWebViewBackend::setLoadProgress(int progress)
{
    Q_D(MobileWebViewBackend);
    d->setLoadProgress(progress);
}

void MobileWebViewBackend::setFavicon(const QString &favicon)
{
    Q_D(MobileWebViewBackend);
    d->setFavicon(favicon);
}

void MobileWebViewBackend::loadUrl(const QUrl &url)
{
    Q_D(MobileWebViewBackend);

    if (d->runScriptOf(url)) {
        return;
    }

    d->allowOnlyOriginOf(url);

    d->m_hasLastHtml = false;
    d->m_hasLastFileUrl = false;
    d->m_pendingRestoreState.clear();
    // Record the requested URL so it survives an internal store recreate (and a
    // deferred native-view setup), matching setUrl() and loadHtml() replay semantics.
    if (d->m_url != url) {
        d->m_url = url;
        emit urlChanged();
    }
    d->ensureBridgeInstalled();
    d->loadUrlImpl(url);
}

void MobileWebViewBackend::loadFileUrl(const QUrl &fileUrl, const QUrl &readAccessUrl)
{
    loadFileUrl(fileUrl.toString(QUrl::FullyEncoded),
                readAccessUrl.isEmpty() ? QString() : readAccessUrl.toString(QUrl::FullyEncoded));
}

void MobileWebViewBackend::loadFileUrl(const QString &fileUrlText, const QString &readAccessText)
{
    Q_D(MobileWebViewBackend);

    const QUrl fileUrl(fileUrlText);
    const QUrl readAccessUrl(readAccessText);
    if (!fileUrl.isValid() || !d->isLocalPreviewUrl(fileUrl)) {
        qWarning() << "MobileWebViewBackend::loadFileUrl: not a local file URL:" << fileUrl;
        return;
    }
    // A content:// grant is the URI itself; a file grant is the file or a
    // directory holding it. A grant that misses the file changes nothing.
    const bool contentUri = !fileUrl.isLocalFile();
    const bool readAccessOk = readAccessText.isEmpty()
        || (contentUri ? readAccessText == fileUrlText
                       : readAccessUrl.isLocalFile() && fileGrantCovers(readAccessUrl, fileUrl));
    if (!readAccessOk) {
        qWarning() << "MobileWebViewBackend::loadFileUrl: the read-access URL does not cover"
                      " the file:" << readAccessUrl;
        return;
    }

    // Empty read access = the file's own directory: the narrowest grant that
    // still lets the page (and its sibling resources) load.
    QString readAccessDirUrl = readAccessText;
    if (contentUri)
        readAccessDirUrl = fileUrlText;
    else if (readAccessText.isEmpty())
        readAccessDirUrl = QUrl::fromLocalFile(QFileInfo(fileUrl.toLocalFile()).absolutePath())
                               .toString(QUrl::FullyEncoded);

    d->allowOnlyOriginOf(fileUrl);

    // Record the file load so a store recreate or native-view rebuild replays it
    // through the file path; a plain loadUrlImpl() replay would blank the tab on
    // iOS, where -loadRequest: ignores file:// URLs.
    d->m_hasLastHtml = false;
    d->m_hasLastFileUrl = true;
    d->m_pendingRestoreState.clear();
    d->m_lastFileUrl = fileUrlText;
    d->m_lastFileReadAccessUrl = readAccessDirUrl;
    d->m_fileLoads.insert(fileUrl.adjusted(QUrl::RemoveFragment), {fileUrlText, readAccessDirUrl});
    if (d->m_url != fileUrl) {
        d->m_url = fileUrl;
        emit urlChanged();
    }
    d->ensureBridgeInstalled();
    d->loadFileUrlImpl(fileUrlText, readAccessDirUrl);
}

void MobileWebViewBackend::loadHtml(const QString &html, const QUrl &baseUrl)
{
    Q_D(MobileWebViewBackend);

    d->allowOnlyOriginOf(baseUrl.isValid() ? baseUrl : d->m_url);

    d->m_hasLastHtml = true;
    d->m_pendingRestoreState.clear();
    d->m_lastHtml = html;
    d->m_lastHtmlBaseUrl = baseUrl;
    d->ensureBridgeInstalled();
    d->loadHtmlImpl(html, baseUrl);
}

void MobileWebViewBackend::goBack()
{
    Q_D(MobileWebViewBackend);
    d->goBackImpl();
}

void MobileWebViewBackend::goForward()
{
    Q_D(MobileWebViewBackend);
    d->goForwardImpl();
}

void MobileWebViewBackend::goBackOrForward(int offset)
{
    Q_D(MobileWebViewBackend);
    d->goBackOrForwardImpl(offset);
}

void MobileWebViewBackend::reload()
{
    Q_D(MobileWebViewBackend);
    d->reloadImpl();
}

void MobileWebViewBackend::stop()
{
    Q_D(MobileWebViewBackend);
    d->stopImpl();
    // Engines may say nothing about a load that has not begun.
    d->loadOpenedNothing();
}

void MobileWebViewBackend::clearHistory()
{
    Q_D(MobileWebViewBackend);
    d->m_savedState.clear();
    d->m_pendingRestoreState.clear();
    d->clearHistoryImpl();
}

void MobileWebViewBackend::clearHttpCache()
{
    Q_D(MobileWebViewBackend);
    if (!d->m_nativeViewSetup) {
        qWarning() << "MobileWebViewBackend::clearHttpCache: no native view set up; ignoring";
        QMetaObject::invokeMethod(this, [this]() { emit clearHttpCacheCompleted(); },
                                Qt::QueuedConnection);
        return;
    }

    QPointer<MobileWebViewBackend> guard(this);
    d->beginClear();
    d->clearHttpCacheImpl([guard, d]() {
        if (!guard) {
            return;
        }
        emit guard->clearHttpCacheCompleted();
        d->endClear();
    });
}

void MobileWebViewBackend::deleteAllCookies()
{
    Q_D(MobileWebViewBackend);
    if (!d->m_nativeViewSetup) {
        qWarning() << "MobileWebViewBackend::deleteAllCookies: no native view set up; ignoring";
        QMetaObject::invokeMethod(this, [this]() { emit deleteAllCookiesCompleted(); },
                                Qt::QueuedConnection);
        return;
    }

    QPointer<MobileWebViewBackend> guard(this);
    d->beginClear();
    d->deleteAllCookiesImpl([guard, d]() {
        if (!guard) {
            return;
        }
        emit guard->deleteAllCookiesCompleted();
        d->endClear();
    });
}

void MobileWebViewBackend::clearDomStorage()
{
    Q_D(MobileWebViewBackend);
    if (!d->m_nativeViewSetup) {
        qWarning() << "MobileWebViewBackend::clearDomStorage: no native view set up; ignoring";
        QMetaObject::invokeMethod(this, [this]() { emit clearDomStorageCompleted(); },
                                Qt::QueuedConnection);
        return;
    }

    QPointer<MobileWebViewBackend> guard(this);
    d->beginClear();
    d->clearDomStorageImpl([guard, d]() {
        if (!guard) {
            return;
        }
        emit guard->clearDomStorageCompleted();
        d->endClear();
    });
}

void MobileWebViewBackend::clearSiteData()
{
    Q_D(MobileWebViewBackend);
    if (!d->m_nativeViewSetup) {
        qWarning() << "MobileWebViewBackend::clearSiteData: no native view set up; ignoring";
        QMetaObject::invokeMethod(this, [this]() { emit clearSiteDataCompleted(); },
                                Qt::QueuedConnection);
        return;
    }

    if (!d->clearSiteDataSupportedImpl()) {
        qWarning() << "MobileWebViewBackend::clearSiteData: not supported on this platform; ignoring";
        QMetaObject::invokeMethod(this, [this]() { emit clearSiteDataCompleted(); },
                                Qt::QueuedConnection);
        return;
    }

    const QString origin = extractOrigin(d->m_url);
    if (origin.isEmpty() || QUrl(origin).host().isEmpty()) {
        qWarning() << "MobileWebViewBackend::clearSiteData: current url has no clearable host; ignoring"
                    << d->m_url;
        QMetaObject::invokeMethod(this, [this]() { emit clearSiteDataCompleted(); },
                                Qt::QueuedConnection);
        return;
    }

    QPointer<MobileWebViewBackend> guard(this);
    d->beginClear();
    d->clearSiteDataImpl(origin, [guard, d]() {
        if (!guard) {
            return;
        }
        emit guard->clearSiteDataCompleted();
        d->endClear();
        guard->reloadAndBypassCache();
    });
}

void MobileWebViewBackend::clearProfileData()
{
    Q_D(MobileWebViewBackend);
    if (!d->m_nativeViewSetup) {
        qWarning() << "MobileWebViewBackend::clearProfileData: no native view set up; ignoring";
        QMetaObject::invokeMethod(this, [this]() { emit clearProfileDataCompleted(); },
                                Qt::QueuedConnection);
        return;
    }

    QPointer<MobileWebViewBackend> guard(this);
    auto remaining = std::make_shared<int>(3);

    const auto subCompletion = [guard, d, remaining]() {
        if (!guard) {
            return;
        }
        d->endClear();
        if (--(*remaining) == 0) {
            emit guard->clearProfileDataCompleted();
        }
    };

    d->beginClear();
    d->beginClear();
    d->beginClear();
    d->clearHttpCacheImpl(subCompletion);
    d->deleteAllCookiesImpl(subCompletion);
    d->clearDomStorageImpl(subCompletion);
}

void MobileWebViewBackend::reloadAndBypassCache()
{
    Q_D(MobileWebViewBackend);
    if (!d->m_nativeViewSetup) {
        qWarning() << "MobileWebViewBackend::reloadAndBypassCache: no native view set up; ignoring";
        return;
    }
    d->reloadAndBypassCacheImpl();
}

bool MobileWebViewBackend::installMessageBridge(const QString &ns,
                                                 const QStringList &allowedOrigins,
                                                 const QString &invokeKey,
                                                 const QString &webChannelScriptPath)
{
    Q_D(MobileWebViewBackend);
    
    setWebChannelNamespace(ns);
    d->m_invokeKey = invokeKey;
    d->m_webChannelScriptPath = webChannelScriptPath;
    d->setHostOrigins(allowedOrigins);

    return d->installHostBridge();
}

void MobileWebViewBackend::postMessageToJavaScript(const QString &json)
{
    Q_D(MobileWebViewBackend);
    d->sendToPage(json);
}

void MobileWebViewBackend::receivePageMessage(const QString &message, const QString &origin,
                                              bool isMainFrame)
{
    Q_D(MobileWebViewBackend);
    d->onPageMessage(message, origin, isMainFrame);
}

void MobileWebViewBackend::runJavaScript(const QString &script)
{
    Q_D(MobileWebViewBackend);
    d->evaluateJavaScript(script);
}

void MobileWebViewBackend::findText(const QString &text, int flags)
{
    Q_D(MobileWebViewBackend);
    d->findTextImpl(text, flags);
}

void MobileWebViewBackend::stopFind()
{
    Q_D(MobileWebViewBackend);
    d->stopFindImpl();
}

void MobileWebViewBackend::showFindPanel()
{
    Q_D(MobileWebViewBackend);
    d->showFindPanelImpl();
}

void MobileWebViewBackend::hideFindPanel()
{
    Q_D(MobileWebViewBackend);
    d->hideFindPanelImpl();
}

void MobileWebViewBackend::componentComplete()
{
    QQuickItem::componentComplete();
    ensureSnapshotImageProviderRegistered(qmlEngine(this));
}

void MobileWebViewBackend::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);

    if (newGeometry != oldGeometry) {
        Q_D(MobileWebViewBackend);
        d->updateNativeGeometry(newGeometry);
    }
}

void MobileWebViewBackend::itemChange(ItemChange change, const ItemChangeData &value)
{
    QQuickItem::itemChange(change, value);
    Q_D(MobileWebViewBackend);

    switch (change) {
    case ItemSceneChange:
        QObject::disconnect(d->m_afterAnimatingConnection);
        if (value.window) {
            ensureSnapshotImageProviderRegistered(qmlEngine(this));

            QQuickWindow *window = value.window;
            QPointer<MobileWebViewBackend> guard(this);
            MobileWebViewBackendPrivate *backend = d;
            d->m_afterAnimatingConnection = QObject::connect(
                window,
                &QQuickWindow::afterAnimating,
                this,
                [guard, backend]() {
                    if (!guard) {
                        return;
                    }
                    backend->syncNativeGeometryFromScene();
                });

            QMetaObject::invokeMethod(this, [this, d]() {
                d->setupNativeViewImpl();
                d->setHttpUserAgentImpl(d->m_httpUserAgent);
                // Trigger geometry sync now that m_nativeViewSetup is true.
                polish();
            }, Qt::QueuedConnection);
        } else {
            d->detachNativeViewFromScene();
        }
        break;

    case ItemVisibleHasChanged:
        d->updateNativeVisibility(value.boolValue);
        if (value.boolValue) {
            d->updateNativeGeometry(QRectF(0, 0, width(), height()));
        }
        break;

    case ItemParentHasChanged:
        polish();
        break;

    default:
        break;
    }
}

void MobileWebViewBackend::updatePolish()
{
    Q_D(MobileWebViewBackend);
    d->updateNativeGeometry(QRectF(0, 0, width(), height()));
}
