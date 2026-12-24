#pragma once

#include <QQuickItem>
#include <QSize>
#include <QUrl>
#include <QStringList>
#include <QVariantList>
#include <QWebChannel>

#include "MobileWebView/mobilewebviewdownload.h"

#if defined(Q_OS_ANDROID) || defined(Q_OS_MACOS) || defined(Q_OS_IOS)

class MobileWebViewBackendPrivate;

// Unified native WebView integration for mobile platforms (Android, macOS, iOS)
// Uses pimpl pattern to hide platform-specific implementation details
class MobileWebViewBackend : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(bool loaded READ loaded NOTIFY loadedChanged)
    Q_PROPERTY(QUrl url READ url WRITE setUrl NOTIFY urlChanged)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY canGoBackChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY canGoForwardChanged)
    Q_PROPERTY(QVariantList historyItems READ historyItems NOTIFY historyItemsChanged)
    Q_PROPERTY(int currentHistoryIndex READ currentHistoryIndex NOTIFY currentHistoryIndexChanged)
    Q_PROPERTY(QVariantList userScripts READ userScripts WRITE setUserScripts NOTIFY userScriptsChanged)
    Q_PROPERTY(QString webChannelNamespace READ webChannelNamespace WRITE setWebChannelNamespace NOTIFY webChannelNamespaceChanged)
    Q_PROPERTY(QWebChannel* webChannel READ webChannel WRITE setWebChannel NOTIFY webChannelChanged)
    Q_PROPERTY(bool interactionEnabled READ interactionEnabled WRITE setInteractionEnabled NOTIFY interactionEnabledChanged)
    Q_PROPERTY(int loadProgress READ loadProgress NOTIFY loadProgressChanged)
    Q_PROPERTY(QString favicon READ favicon NOTIFY faviconChanged)
    Q_PROPERTY(qreal zoomFactor READ zoomFactor WRITE setZoomFactor NOTIFY zoomFactorChanged)
    Q_PROPERTY(bool findSupported READ findSupported CONSTANT)
    Q_PROPERTY(bool hasNativeFindPanel READ hasNativeFindPanel CONSTANT)
    Q_PROPERTY(bool clearSiteDataSupported READ clearSiteDataSupported CONSTANT)
    Q_PROPERTY(bool inPageMediaPlaybackSupported READ inPageMediaPlaybackSupported CONSTANT)
    Q_PROPERTY(bool pdfViewerSupported READ pdfViewerSupported CONSTANT)
    Q_PROPERTY(bool freeze READ freeze WRITE setFreeze NOTIFY freezeChanged)
    Q_PROPERTY(bool offTheRecord READ offTheRecord WRITE setOffTheRecord NOTIFY offTheRecordChanged)
    Q_PROPERTY(QString storageName READ storageName WRITE setStorageName NOTIFY storageNameChanged)
    Q_PROPERTY(QString httpUserAgent READ httpUserAgent WRITE setHttpUserAgent NOTIFY httpUserAgentChanged)
    Q_PROPERTY(QString defaultHttpUserAgent READ defaultHttpUserAgent NOTIFY defaultHttpUserAgentChanged)
    Q_PROPERTY(bool clearing READ clearing NOTIFY clearingChanged)
    Q_PROPERTY(bool playingAudio READ playingAudio NOTIFY playingAudioChanged)

public:
    explicit MobileWebViewBackend(QQuickItem *parent = nullptr);
    ~MobileWebViewBackend() override;

    // Property accessors
    bool loading() const;
    bool loaded() const;
    QUrl url() const;
    QString title() const;
    bool canGoBack() const;
    bool canGoForward() const;
    QVariantList historyItems() const;
    int currentHistoryIndex() const;
    void setUrl(const QUrl &url);
    QVariantList userScripts() const;
    void setUserScripts(const QVariantList &scripts);
    QString webChannelNamespace() const;
    void setWebChannelNamespace(const QString &ns);
    QWebChannel* webChannel() const;
    void setWebChannel(QWebChannel* channel);
    bool interactionEnabled() const;
    void setInteractionEnabled(bool enabled);
    int loadProgress() const;
    QString favicon() const;
    qreal zoomFactor() const;
    void setZoomFactor(qreal factor);
    /// Convenience views of the MobileWebViewCapabilities statics; a host with
    /// no backend at hand should read those instead.
    bool findSupported() const;
    bool hasNativeFindPanel() const;
    bool clearSiteDataSupported() const;
    bool inPageMediaPlaybackSupported() const;
    bool pdfViewerSupported() const;
    bool freeze() const;
    void setFreeze(bool freeze);
    bool offTheRecord() const;
    void setOffTheRecord(bool offTheRecord);
    QString storageName() const;
    void setStorageName(const QString &storageName);
    QString httpUserAgent() const;
    void setHttpUserAgent(const QString &httpUserAgent);
    // What the engine sends with no override; empty until the platform reports it.
    QString defaultHttpUserAgent() const;
    bool clearing() const;
    /// True while the page plays audible media (Android; false elsewhere; see
    /// MobileWebViewCapabilities::isPlayingAudioSupported). Not seen: Web Audio
    /// API output, media autoplaying inside a shadow root without play(), and
    /// frames the script injection does not reach.
    bool playingAudio() const;

    /// The newest back/forward history of this view, opaque and valid only
    /// inside this app process: never persist it. For an off-the-record view
    /// it holds that view's private history, so keep it in memory only.
    /// Empty until the platform has captured one (Android: on hide and when
    /// the renderer dies; empty elsewhere, see isStateRestoreSupported).
    Q_INVOKABLE QByteArray saveState() const;

    /// Rebuilds the back/forward history from saveState() of another view and
    /// loads its current entry. Called before the native view exists, it
    /// replaces the initial URL load (the url stays the fallback). Ignored on
    /// a view that already has history of its own, and where unsupported.
    Q_INVOKABLE void restoreState(const QByteArray &state);

    /// Ends the renderer process of this view (Android API 29+, no-op
    /// elsewhere; see isTerminateRendererSupported), e.g. before the last view
    /// of its storage profile goes. The renderer is shared by every view of
    /// the same storage profile, in this process and any other host code
    /// using WebView in it (all of them where WebView runs a single renderer):
    /// each sees renderProcessGone(false, ...).
    Q_INVOKABLE void terminateRenderer();

    /// Async native snapshot. On success, snapshotReady carries a stable
    /// image://mobilewebview-snapshot/<key> URL for this backend instance (Image.source).
    /// \a targetSize, if set, is in logical (device-independent) points like QML item sizes;
    /// the image is scaled to that size times the window devicePixelRatio. Omit for full native size.
    Q_INVOKABLE void requestSnapshot(const QSize &targetSize = QSize());

    // Internal methods (used by private implementation and platform delegates)
    void updateUrlState(const QUrl &url);
    /// The host's last load has opened no page: the view still shows what it did.
    void loadOpenedNothing();
    void updateAllowedOrigins(const QStringList &origins);
    void setLoadingState(bool loading);
    void setLoadedState(bool loaded);
    void setTitle(const QString &title);
    void setCanGoBack(bool canGoBack);
    void setCanGoForward(bool canGoForward);
    void setHistoryState(const QVariantList &historyItems, int currentHistoryIndex);
    void setLoadProgress(int progress);
    void setFavicon(const QString &favicon);
    void emitNewWindowRequested(const QUrl &url, bool userInitiated);
    void receivePageMessage(const QString &message, const QString &origin, bool isMainFrame);

    // Platform → common download bridge (Qt thread)
    MobileWebViewDownload *beginDownload(const QUrl &url,
                                         const QString &suggestedFileName,
                                         const QString &mimeType,
                                         qint64 totalBytes,
                                         const QString &contentDisposition = QString());
    /// Inline blob:/data: Download from a base64 payload (JS bridge). nullptr on failure.
    MobileWebViewDownload *beginInlineDownload(const QUrl &url,
                                               const QString &suggestedFileName,
                                               const QString &mimeType,
                                               const QString &base64Payload);
    /// Create without emitting; pair with emitDownloadRequested after platform registration.
    MobileWebViewDownload *createDownload(const QUrl &url,
                                          const QString &suggestedFileName,
                                          const QString &mimeType,
                                          qint64 totalBytes,
                                          const QString &contentDisposition = QString());
    void emitDownloadRequested(MobileWebViewDownload *download);
    void reportDownloadProgress(quint64 downloadId, qint64 receivedBytes, qint64 totalBytes);
    void reportDownloadFinished(quint64 downloadId, bool ok, const QString &error = QString());

public slots:
    /// \a url is the view's URL at once. When it opens no page (a download, an answer without
    /// content, stop(), on Apple also a site that cannot be reached), the URL goes back to that of
    /// the page on show, if there is one. The same holds for setUrl(), loadFileUrl() and loadHtml().
    void loadUrl(const QUrl &url);

    /// Load a local file (e.g. a finished download) as the top-level document.
    ///
    /// \a fileUrl must be a local file URL (file://), or on Android a
    /// content:// URI (what "Open with" hands over, read in place); anything
    /// else is a no-op with a warning. This is the only way to local content:
    /// iOS/macOS WKWebView silently ignores file:// URLs passed to
    /// -loadRequest:, and on Android a view reaches no file:// or content://
    /// URL except through the Read Grant this call gives it.
    ///
    /// \a readAccessUrl is the Read Grant: the file itself (only that file is
    /// readable), or a DIRECTORY holding it (everything under it is) — Apple:
    /// "If readAccessURL references a single file, only that file may be
    /// loaded by WebKit"
    /// (https://developer.apple.com/documentation/webkit/wkwebview/loadfileurl(_:allowingreadaccessto:)).
    /// An empty \a readAccessUrl means "the file's own directory". A non-empty
    /// \a readAccessUrl must be a local file URL that covers the file (for a
    /// content:// URI: the URI itself); otherwise the call is a no-op with a
    /// warning and the view keeps its URL. Grant no more than the content needs.
    ///
    /// The file load is recorded and replayed (through the same file path, not
    /// as a plain URL load) when the native view is recreated — a storage
    /// profile switch or a native-view rebuild does not blank the tab.
    ///
    /// The URLs are strings so a content:// URI reaches the platform as it was
    /// named: its authority is case-sensitive, and QUrl lowercases it.
    Q_INVOKABLE void loadFileUrl(const QString &fileUrl, const QString &readAccessUrl = QString());
    /// For C++ that already holds the URLs as QUrl (file:// ones).
    void loadFileUrl(const QUrl &fileUrl, const QUrl &readAccessUrl = QUrl());

    void loadHtml(const QString &html, const QUrl &baseUrl = QUrl());
    void goBack();
    void goForward();
    void goBackOrForward(int offset);
    void reload();
    void reloadAndBypassCache();
    void stop();
    void clearHistory();
    void clearHttpCache();
    void deleteAllCookies();
    void clearDomStorage();
    void clearSiteData();
    void clearProfileData();

    /// Explicit download trigger ("save link", host-side retry). Emits downloadRequested.
    /// \a token is opaque to the Backend: whatever the host passes is echoed back
    /// on downloadRequested, so a host-side retry can be correlated by identity.
    void downloadUrl(const QUrl &url, const QString &suggestedFileName = QString(),
                     const QString &token = QString());

    /// Installs the WebChannel bridge for the pages of \a allowedOrigins only: a page of
    /// another origin is neither heard nor sent to, wherever the view goes from there. List
    /// every origin that needs the bridge, redirect targets included; "https://*.example.com"
    /// and "*" are patterns. Without this call every page the view opens has the bridge.
    /// \a invokeKey is a secret between the host and the bridge, random for every run.
    /// Call it before the page loads. Before the native view exists it returns false, and
    /// the bridge is installed together with the view.
    bool installMessageBridge(const QString &ns,
                              const QStringList &allowedOrigins,
                              const QString &invokeKey,
                              const QString &webChannelScriptPath = QString());

    // Post a JSON message to JavaScript via WebChannel transport; dropped when the page
    // on show is not of the origins given to installMessageBridge
    void postMessageToJavaScript(const QString &json);

    // Execute JavaScript code in the web view
    void runJavaScript(const QString &script);

    // Find text in the page; flags: 0 = forward, 1 = backwards, 2 = case-sensitive
    void findText(const QString &text, int flags = 0);

    // Stop an active find session and clear highlights
    void stopFind();

    // Show/hide the platform's native find-in-page panel when available.
    void showFindPanel();
    void hideFindPanel();

signals:
    void loadingChanged();
    void loadedChanged();
    void urlChanged();
    void titleChanged();
    void canGoBackChanged();
    void canGoForwardChanged();
    void historyItemsChanged();
    void currentHistoryIndexChanged();
    void userScriptsChanged();
    void webChannelNamespaceChanged();
    void webChannelChanged();
    void interactionEnabledChanged();
    void loadProgressChanged();
    void faviconChanged();
    void zoomFactorChanged();
    void freezeChanged();
    void offTheRecordChanged();
    void storageNameChanged();
    void httpUserAgentChanged();
    void defaultHttpUserAgentChanged();
    void clearingChanged();
    void playingAudioChanged();

    /// The page's renderer died (\a crashed false: killed by the system). The
    /// native view is dropped and comes back, with its history, the next time
    /// the item is shown, loaded or reloaded; meanwhile the other navigation
    /// calls (back, forward, stop, find, JavaScript) do nothing. \a willRevive:
    /// it comes back without the host: a hidden view on its next show, a view
    /// the system killed while shown right away (once per user action). False
    /// for a crash on screen, or a repeated kill before the user acted again:
    /// only the host's load or reload brings it back. A user action is a host
    /// load, loadHtml, loadFileUrl, reload or show/hide change; navigations
    /// inside the page do not count, since a revived page's own loads would
    /// then rearm the revive and reload in a loop under memory pressure.
    /// Android only: never emitted on iOS/macOS, where the darwin backend does
    /// not handle a WebContent process termination yet.
    void renderProcessGone(bool crashed, bool willRevive);

    void clearHttpCacheCompleted();
    void deleteAllCookiesCompleted();
    void clearDomStorageCompleted();
    void clearSiteDataCompleted();
    void clearProfileDataCompleted();

    /// A message from JavaScript: {"invokeKey": <the key of the bridge>, "data": <text>}.
    /// It comes from a page, never from a frame inside it, and only a page that has the bridge
    /// knows the key. Without a list of origins it is always the page that url names. An Android
    /// WebView before version 83 does not tell who speaks: there \a isMainFrame is false, and
    /// \a origin is that of the page the view began to load last.
    void webMessageReceived(const QString &message, const QString &origin, bool isMainFrame);
    void newWindowRequested(const QUrl &url, bool userInitiated);

    /// Emitted when a Download is detected (page-initiated or downloadUrl).
    /// Host must accept(destination) or cancel(); no accept ⇒ cancelled on destroy/profile switch.
    /// \a token echoes downloadUrl()'s token; empty for every other Download.
    void downloadRequested(MobileWebViewDownload *download, const QString &token);

    /// Android link/image long-press (other platforms never emit).
    /// Either URL may be empty, not both. position: item-local logical px.
    /// Pair with downloadUrl() for "save link".
    void linkLongPressed(const QUrl &linkUrl, const QUrl &imageUrl, const QPointF &position);

    // Emitted when JavaScript execution completes
    void javaScriptResult(const QVariant &result, const QString &error);

    // Emitted when a find-in-page result is available
    // activeMatchIndex: 0-based index of the current match (-1 if none)
    // matchCount: total number of matches (0 if none / search cleared)
    void findTextResult(int activeMatchIndex, int matchCount);

    /// Emitted when requestSnapshot completes (\a imageUrl empty if \a ok is false).
    void snapshotReady(const QUrl &imageUrl, bool ok);

protected:
    void componentComplete() override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData &value) override;
    void updatePolish() override;

private:
    Q_DECLARE_PRIVATE(MobileWebViewBackend)
    QScopedPointer<MobileWebViewBackendPrivate> d_ptr;
};

#endif // Q_OS_ANDROID || Q_OS_MACOS || Q_OS_IOS
