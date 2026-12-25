package org.mobilewebview;

import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.graphics.Bitmap;
import android.graphics.Canvas;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import android.util.Base64;
import android.util.Log;
import android.app.Activity;
import android.net.Uri;
import android.content.ContextWrapper;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.PixelCopy;
import android.view.ViewParent;
import android.webkit.WebSettings;
import android.webkit.WebBackForwardList;
import android.webkit.WebChromeClient;
import android.webkit.WebHistoryItem;
import android.webkit.WebResourceResponse;
import android.webkit.WebView;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Message;
import android.os.Parcel;
import android.graphics.Rect;

import java.io.ByteArrayOutputStream;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.RejectedExecutionException;
import java.util.concurrent.atomic.AtomicInteger;

/**
 * MobileWebView - Native Android WebView wrapper for Qt integration
 * Provides QWebChannel bridge, user script injection, and origin validation
 */
public class MobileWebView implements ChromeHost, NavigationHost, NativeBridgeHost, BridgeInjectorHost {
    private static final String TAG = "MobileWebView";
    private static final int ANDROID_CONTENT_VIEW_ID = 0x01020002; // android.R.id.content

    private WebView mWebView;
    private Context mContext;
    private volatile long mNativePtr;  // Pointer to C++ AndroidWebViewBackend
    private ViewGroup mRootView;

    private final Object mBridgeLock = new Object();
    private String mBridgeNamespace = "qt";
    private String mInvokeKey = "";
    private final List<PageScript> mUserScripts = new ArrayList<>();
    private String mBootstrapPageScript = "";
    private String mBootstrapBridgeScript = "";
    private String mInlineDownloadScript = "";
    private String mMediaPlaybackScript = "";
    private volatile String mCurrentMainFrameOrigin = "";
    private boolean mHearsPagesFromTheStart = false;
    private boolean mLoadIssued = false;

    // Navigation state
    private boolean mBridgeInstalled = false;
    private String mPendingUrl = null;
    private final Handler mMainHandler = new Handler(Looper.getMainLooper());
    private final PendingActionQueue mPendingActionQueue = new PendingActionQueue();
    private final BridgeScriptInjector mBridgeInjector = new BridgeScriptInjector(this);
    private final FullscreenVideo mFullscreen = new FullscreenVideo();
    private final MediaPlaybackTracker mMediaPlayback = new MediaPlaybackTracker();
    private final RendererRecovery mRendererRecovery = new RendererRecovery();
    // Reapplied to a WebView revived after its renderer died.
    private int[] mGeometry = null;
    private boolean mInteractionEnabled = true;
    private boolean mShown = false;
    // Where the WebView sat among its parent's children, kept for a revive.
    private int mViewIndex = -1;
    private android.view.ViewTreeObserver.OnWindowFocusChangeListener mReviveOnFocus = null;

    @FunctionalInterface
    private interface NativeCallback {
        void invoke(long ptr);
    }

    private final WebViewProfileManager mProfileManager = new WebViewProfileManager();
    private final DataClearManager mDataClearManager = new DataClearManager();
    private final SelfFetchDownloads mDownloads = new SelfFetchDownloads(new SelfFetchDownloads.Host() {
        @Override
        public String httpUserAgent() {
            return mHttpUserAgent;
        }

        @Override
        public boolean offTheRecord() {
            return mOffTheRecord;
        }

        @Override
        public Context context() {
            return mContext;
        }

        @Override
        public LocalReadGrant readGrant() {
            return mPreview.grant();
        }

        @Override
        public LocalPreview.Documents localDocuments() {
            return mDocuments;
        }
    }, new DownloadFetcher.Callbacks() {
        @Override
        public void onProgress(long downloadId, long receivedBytes, long totalBytes) {
            withNativePtr(ptr -> nativeOnDownloadProgress(ptr, downloadId, receivedBytes, totalBytes));
        }

        @Override
        public void onFinished(long downloadId, boolean ok, String error) {
            withNativePtr(ptr -> nativeOnDownloadFinished(ptr, downloadId, ok, error));
        }
    });
    private String mStorageName = "";
    private boolean mOffTheRecord = false;
    private String mActiveProfileName = null;
    private String mHttpUserAgent = "";

    // Opens previews off the caller's thread: a provider or a long PDF can take
    // a while, and the caller is the Qt thread. One per view, so a slow provider
    // holds back only its own view.
    private final ExecutorService mPreviewExecutor = Executors.newSingleThreadExecutor(r -> {
        Thread thread = new Thread(r, "mobilewebview-preview");
        thread.setDaemon(true);
        return thread;
    });

    // Read Grant and PDF of this view (ADR 0007, 0008); a browsing view has neither.
    private final PreviewDocuments mDocuments;
    private final LocalPreview mPreview;
    // Counts loads and stops, so a preview that finishes opening after a later
    // one stays away.
    private final AtomicInteger mLoadGeneration = new AtomicInteger();
    // The host's last load: its number, and WebView's name for it until it names anything else.
    private long mLoad = 0;
    private String mWaitingUrl = null;
    // The page on show as onPageStarted() named it. It may have moved within its site since.
    private String mStartedUrl = "";

    // WebView-local px; HitTestResult has no coordinates.
    private float mLastTouchX = 0f;
    private float mLastTouchY = 0f;

    /**
     * Constructor - creates and initializes WebView
     */
    public MobileWebView(Context context, long nativePtr, View rootView,
                           String storageName, boolean offTheRecord) {
        mContext = context;
        mDocuments = new PreviewDocuments(context);
        mPreview = new LocalPreview(mDocuments);
        mNativePtr = nativePtr;
        mRootView = resolveRootView(rootView);
        mStorageName = storageName != null ? storageName : "";
        mOffTheRecord = offTheRecord;

        Log.d(TAG, "MobileWebView created with nativePtr: " + nativePtr);

        // WebView must be created on Android main/UI thread.
        if (Looper.myLooper() == Looper.getMainLooper()) {
            initializeWebViewOnMainThread(context);
            return;
        }

        mMainHandler.post(() -> initializeWebViewOnMainThread(context));
    }

    private void initializeWebViewOnMainThread(Context context) {
        try {
            createWebView(context);
        } finally {
            mPendingActionQueue.markReady();
        }
    }

    private boolean createWebView(Context context) {
        try {
            mWebView = new WebView(context) {
                @Override
                public boolean dispatchKeyEvent(android.view.KeyEvent event) {
                    if (event.getKeyCode() == android.view.KeyEvent.KEYCODE_BACK) {
                        final int action = event.getAction();
                        if (action == android.view.KeyEvent.ACTION_DOWN
                                || action == android.view.KeyEvent.ACTION_UP) {
                            final long ptr = mNativePtr;
                            if (ptr != 0) {
                                nativeOnBackRequested(ptr, action == android.view.KeyEvent.ACTION_DOWN);
                                return true; // consumed only because we forwarded it
                            }
                        }
                    }
                    return super.dispatchKeyEvent(event);
                }
            };
            setupWebView();
            return true;
        } catch (RuntimeException e) {
            Log.e(TAG, "Failed to initialize WebView on main thread", e);
            mWebView = null;
            return false;
        }
    }

    /**
     * Brings back a WebView whose renderer died (see onRenderProcessGone), with
     * its saved history or last URL when restoreContent is set. Returns false when
     * there was nothing to revive.
     */
    private boolean reviveIfRendererGone(boolean restoreContent) {
        final RendererRecovery.Revive revive = mRendererRecovery.takeRevive();
        if (revive == RendererRecovery.Revive.NOT_GONE) {
            return false;
        }
        stopReviveOnFocus();
        Log.i(TAG, "Reviving WebView after renderer loss: " + revive);
        if (!createWebView(mContext)) {
            mRendererRecovery.onGone();
            return true;
        }
        if (!mHttpUserAgent.isEmpty()) {
            mWebView.getSettings().setUserAgentString(mHttpUserAgent);
        }
        if (mGeometry != null) {
            applyGeometry(mGeometry[0], mGeometry[1], mGeometry[2], mGeometry[3]);
        }
        mWebView.setFocusable(mInteractionEnabled);
        mWebView.setFocusableInTouchMode(mInteractionEnabled);
        WebViewSettingsPolicy.applyReadGrant(mWebView.getSettings(), mPreview.grant());
        mBridgeInjector.configureInjectionMode();
        mWebView.setVisibility(RendererRecovery.visibleAfterRevive(mShown) ? View.VISIBLE : View.GONE);

        if (!restoreContent) {
            return true;
        }
        if (revive == RendererRecovery.Revive.RESTORE_STATE
                && restoreHistoryState(mRendererRecovery.state())) {
            return true;
        }
        if (revive == RendererRecovery.Revive.LOAD_HTML) {
            final String baseUrl = mRendererRecovery.htmlBaseUrl();
            mLoadIssued = true;
            mWebView.loadDataWithBaseURL(baseUrl.isEmpty() ? null : baseUrl,
                    mRendererRecovery.html(), "text/html", "UTF-8", null);
            return true;
        }
        if (!mRendererRecovery.url().isEmpty()) {
            mLoadIssued = true;
            mWebView.loadUrl(mRendererRecovery.url());
        }
        return true;
    }

    private ViewGroup resolveRootView(View rootView) {
        if (rootView instanceof ViewGroup) {
            return (ViewGroup) rootView;
        }

        if (mContext instanceof Activity) {
            View content = ((Activity) mContext).findViewById(ANDROID_CONTENT_VIEW_ID);
            if (content instanceof ViewGroup) {
                return (ViewGroup) content;
            }
        }

        Log.w(TAG, "Root view is not a ViewGroup; WebView will not be attached to hierarchy");
        return null;
    }

    private void runOnMainThread(Runnable action) {
        if (mPendingActionQueue.enqueueIfNotReady(action)) {
            return;
        }

        if (Looper.myLooper() == Looper.getMainLooper()) {
            action.run();
            return;
        }

        if (mWebView != null) {
            try {
                // Prefer posting via the view when it is still attached to its UI thread.
                if (android.os.Build.VERSION.SDK_INT < android.os.Build.VERSION_CODES.KITKAT
                        || mWebView.isAttachedToWindow()) {
                    if (mWebView.post(action)) {
                        return;
                    }
                }
            } catch (RuntimeException e) {
                Log.w(TAG, "runOnMainThread: WebView.post failed, using main handler fallback", e);
            }
        }

        mMainHandler.post(action);
    }

    /**
     * Initialize WebView settings and clients
     */
    private void setupWebView() {
        WebViewSettingsPolicy.apply(mWebView.getSettings());

        // Enable WebView debugging only for debuggable app builds.
        boolean isDebuggableBuild =
            (mContext.getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0;
        if (isDebuggableBuild && android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.KITKAT) {
            WebView.setWebContentsDebuggingEnabled(true);
        }

        mLoadIssued = false;
        applyRendererPriority();

        mWebView.setWebViewClient(new MobileWebViewClient(this));
        mWebView.setWebChromeClient(new MobileWebChromeClient(this));
        mWebView.setDownloadListener((url, userAgent, contentDisposition, mimeType, contentLength) -> {
            if (LocalReadGrant.isLocal(url)) {
                // Only the host's Save copies a previewed file (downloadUrl).
                Log.w(TAG, "Dropped a local download the page started");
                return;
            }
            // Scheme filter + filename guessing live in C++ DownloadPolicy; pass raw inputs.
            withNativePtr(ptr -> nativeOnDownloadDetected(
                    ptr,
                    url,
                    contentDisposition != null ? contentDisposition : "",
                    mimeType != null ? mimeType : "",
                    contentLength,
                    userAgent,
                    ""));
        });

        // Long-press → host context menu (ADR 0005). Touch only records position.
        mWebView.setOnTouchListener((v, event) -> {
            mLastTouchX = event.getX();
            mLastTouchY = event.getY();
            return false;
        });
        mWebView.setOnLongClickListener(v -> handleLongPress());

        mActiveProfileName = mProfileManager.configureProfile(mWebView, mStorageName, mOffTheRecord);

        // Add to view hierarchy (initially hidden). Must happen on UI thread.
        mWebView.setVisibility(View.GONE);
        if (mRootView != null) {
            ViewParent parent = mWebView.getParent();
            if (parent instanceof ViewGroup && parent != mRootView) {
                ((ViewGroup) parent).removeView(mWebView);
            }
            if (mWebView.getParent() == null) {
                if (mViewIndex >= 0 && mViewIndex <= mRootView.getChildCount()) {
                    mRootView.addView(mWebView, mViewIndex);
                } else {
                    mRootView.addView(mWebView);
                }
            }
        }

        mHearsPagesFromTheStart = PageMessageListener.install(mWebView, this);
        if (!mHearsPagesFromTheStart) {
            mWebView.addJavascriptInterface(new MobileWebViewNativeBridge(this), MobileWebViewNativeBridge.NAME);
        }
    }

    /**
     * Install WebChannel message bridge with user scripts; runOnSubFrames says of each script
     * whether it runs in the frames inside a page as well.
     */
    public void installMessageBridge(String namespace, String invokeKey,
                                     String[] userScripts, boolean[] runOnSubFrames,
                                     String bootstrapPageScript, String bootstrapBridgeScript,
                                     String inlineDownloadScript, String mediaPlaybackScript) {
        synchronized (mBridgeLock) {
            mBridgeNamespace = namespace != null ? namespace : "";
            mInvokeKey = invokeKey != null ? invokeKey : "";
            mUserScripts.clear();
            for (int i = 0; i < userScripts.length; i++) {
                mUserScripts.add(new PageScript(userScripts[i], runOnSubFrames[i]));
            }
            mBootstrapPageScript = bootstrapPageScript != null ? bootstrapPageScript : "";
            mBootstrapBridgeScript = bootstrapBridgeScript != null ? bootstrapBridgeScript : "";
            mInlineDownloadScript = inlineDownloadScript != null ? inlineDownloadScript : "";
            mMediaPlaybackScript = mediaPlaybackScript != null ? mediaPlaybackScript : "";
            mBridgeInstalled = true;
        }
        runOnMainThread(mBridgeInjector::configureInjectionMode);
    }

    /**
     * Load URL in WebView. The host numbers its loads in the order it asks for them.
     */
    public void loadUrl(String url, long load) {
        Log.d(TAG, "loadUrl: " + url);
        mLoadGeneration.incrementAndGet();
        mPendingUrl = url;

        synchronized (mBridgeLock) {
            if (!mBridgeInstalled) {
                Log.w(TAG, "Bridge not installed, loading anyway");
            }
        }

        runOnMainThread(() -> {
            mRendererRecovery.onUserAction();
            mRendererRecovery.onLoadUrl();
            reviveIfRendererGone(false);
            if (mWebView == null) return;
            mLoadIssued = true;
            mWebView.loadUrl(url);
            waitForPage(load);
        });
    }

    /** To be called once WebView has a load of the host. */
    private void waitForPage(long load) {
        mLoad = load;
        mWaitingUrl = mWebView.getUrl();
    }

    /** The PDF viewer page's script (pdf_viewer.js); the host sets it once, before any load. */
    public void setPdfViewerScript(String script) {
        mPreview.setViewerScript(script);
    }

    /**
     * Load local content as a preview under a Read Grant: the file (or the
     * directory readAccessUrl names) over file://, or the content:// URI
     * itself. The grant lasts until the next loadFileUrl on this view. Returns
     * at once; a preview that must not load reports a failed navigation.
     */
    public void loadFileUrl(String requestedUrl, String readAccessUrl, long load) {
        final int generation = mLoadGeneration.incrementAndGet();
        mPendingUrl = requestedUrl;
        try {
            mPreviewExecutor.execute(() -> openPreview(generation, requestedUrl, readAccessUrl, load));
        } catch (RejectedExecutionException e) {
            Log.w(TAG, "loadFileUrl: the view is destroyed");
        }
    }

    private void openPreview(int generation, String requestedUrl, String readAccessUrl, long load) {
        LocalPreview.Prepared opened;
        try {
            opened = mPreview.prepare(requestedUrl, readAccessUrl);
        } catch (RuntimeException e) {
            // An exception escaping this thread would end the process.
            Log.w(TAG, "loadFileUrl: the preview failed to open", e);
            opened = null;
        }
        final LocalPreview.Prepared prepared = opened;
        runOnMainThread(() -> {
            if (generation != mLoadGeneration.get()) {
                mPreview.discard(prepared);
                return;
            }
            mRendererRecovery.onUserAction();
            reviveIfRendererGone(false);
            if (mWebView == null) {
                mPreview.discard(prepared);
                return;
            }
            if (prepared == null) {
                mLoad = load;
                withNativePtr(ptr -> nativeOnPageOnShow(ptr, load, null));
                withNativePtr(ptr -> nativeOnNavigationFailed(ptr));
                return;
            }
            if (!mPreview.apply(prepared)) {
                return;
            }
            // The URL stays out of the log: a content:// URI can carry an account.
            Log.d(TAG, "loadFileUrl: " + (prepared.grant.allowsContentScheme() ? "content" : "file")
                    + " preview");
            WebViewSettingsPolicy.applyReadGrant(mWebView.getSettings(), prepared.grant);
            if (prepared.html != null) {
                // A PDF loads as the viewer page: the WebView would turn the
                // PDF itself into a download.
                mRendererRecovery.onHtml(prepared.html, prepared.url);
                mWebView.loadDataWithBaseURL(prepared.url, prepared.html, "text/html", "utf-8",
                        prepared.url);
            } else {
                mRendererRecovery.onLoadUrl();
                mWebView.loadUrl(prepared.url);
            }
            waitForPage(load);
        });
    }

    /**
     * Load HTML content with base URL
     */
    public void loadHtml(String html, String baseUrl, long load) {
        Log.d(TAG, "loadHtml: baseUrl=" + baseUrl);
        mLoadGeneration.incrementAndGet();
        mPendingUrl = baseUrl;

        synchronized (mBridgeLock) {
            if (!mBridgeInstalled) {
                Log.w(TAG, "Bridge not installed, loading anyway");
            }
        }

        runOnMainThread(() -> {
            mRendererRecovery.onUserAction();
            mRendererRecovery.onHtml(html, baseUrl);
            reviveIfRendererGone(false);
            if (mWebView == null) return;
            mLoadIssued = true;
            mWebView.loadDataWithBaseURL(baseUrl, html, "text/html", "UTF-8", null);
            waitForPage(load);
        });
    }

    public void goBack() {
        runOnMainThread(() -> {
            if (mWebView != null && mWebView.canGoBack()) {
                mWebView.goBack();
            }
        });
    }

    public void goForward() {
        runOnMainThread(() -> {
            if (mWebView != null && mWebView.canGoForward()) {
                mWebView.goForward();
            }
        });
    }

    public void goBackOrForward(int offset) {
        runOnMainThread(() -> {
            if (mWebView != null && mWebView.canGoBackOrForward(offset)) {
                mWebView.goBackOrForward(offset);
            }
        });
    }

    public void reload() {
        runOnMainThread(() -> {
            mRendererRecovery.onUserAction();
            if (reviveIfRendererGone(true)) {
                return;
            }
            if (mWebView != null) {
                mWebView.reload();
            }
        });
    }

    public void stop() {
        mLoadGeneration.incrementAndGet();
        runOnMainThread(() -> {
            if (mWebView != null) {
                mWebView.stopLoading();
            }
        });
    }

    public void clearHistory() {
        runOnMainThread(() -> {
            mRendererRecovery.clearState();
            if (mWebView != null) {
                mWebView.clearHistory();
                notifyHistoryState(mWebView);
            }
        });
    }

    public void clearHttpCache(long requestId) {
        runOnMainThread(() -> {
            if (mWebView != null) {
                mDataClearManager.clearHttpCache(mWebView, () ->
                        withNativePtr(ptr -> nativeOnClearHttpCacheCompleted(ptr, requestId)));
            } else {
                withNativePtr(ptr -> nativeOnClearHttpCacheCompleted(ptr, requestId));
            }
        });
    }

    public void deleteAllCookies(long requestId) {
        runOnMainThread(() -> {
            final Runnable done = () -> withNativePtr(ptr -> nativeOnDeleteAllCookiesCompleted(ptr, requestId));
            final WebViewProfileManager.ClearTarget target = clearTarget();
            if (target.skip) {
                done.run();
                return;
            }
            mDataClearManager.deleteAllCookies(target.profile, done);
        });
    }

    public void clearDomStorage(long requestId) {
        runOnMainThread(() -> {
            final Runnable done = () -> withNativePtr(ptr -> nativeOnClearDomStorageCompleted(ptr, requestId));
            final WebViewProfileManager.ClearTarget target = clearTarget();
            if (target.skip) {
                done.run();
                return;
            }
            mDataClearManager.clearDomStorage(target.profile, done);
        });
    }

    public boolean isClearSiteDataSupported() {
        return DataClearManager.isClearSiteDataSupported();
    }

    public void clearSiteData(String site, long requestId) {
        runOnMainThread(() -> {
            final Runnable done = () -> withNativePtr(ptr -> nativeOnClearSiteDataCompleted(ptr, requestId));
            final WebViewProfileManager.ClearTarget target = clearTarget();
            if (target.skip) {
                done.run();
                return;
            }
            mDataClearManager.clearSiteData(target.profile, site, done);
        });
    }

    public void reloadAndBypassCache() {
        runOnMainThread(() -> {
            mRendererRecovery.onUserAction();
            if (reviveIfRendererGone(true)) {
                return;
            }
            if (mWebView != null) {
                mDataClearManager.reloadAndBypassCache(mWebView);
            }
        });
    }

    private WebViewProfileManager.ClearTarget clearTarget() {
        return mProfileManager.clearTarget(mWebView, mActiveProfileName, mOffTheRecord);
    }

    public void setZoomFactor(float factor) {
        runOnMainThread(() -> {
            if (mWebView == null) return;

            String js = "document.documentElement.style.zoom = '" + factor + "'";
            mWebView.evaluateJavascript(js, null);
        });
    }

    /**
     * Override the HTTP User-Agent for this WebView.
     * Null or empty restores the platform default.
     */
    public void setHttpUserAgent(String userAgent) {
        mHttpUserAgent = userAgent != null ? userAgent : "";
        runOnMainThread(() -> {
            if (mWebView == null) return;
            WebSettings settings = mWebView.getSettings();
            if (userAgent == null || userAgent.isEmpty()) {
                settings.setUserAgentString(null);
            } else {
                settings.setUserAgentString(userAgent);
            }
        });
    }

    private String mCurrentFindQuery = null;

    /**
     * Find text in the page.
     * flags: bit 0 = backwards, bit 1 = case-sensitive
     */
    public void findText(String text, int flags) {
        runOnMainThread(() -> {
            if (mWebView == null) return;
            if (text == null || text.isEmpty()) {
                mCurrentFindQuery = null;
                mWebView.clearMatches();
                withNativePtr(ptr -> nativeOnFindResultChanged(ptr, -1, 0));
                return;
            }
            boolean backwards = (flags & 1) != 0;
            if (text.equals(mCurrentFindQuery)) {
                mWebView.findNext(!backwards);
                return;
            }
            mCurrentFindQuery = text;
            mWebView.setFindListener((activeMatchOrdinal, numberOfMatches, isDoneCounting) -> {
                if (isDoneCounting) {
                    withNativePtr(ptr -> nativeOnFindResultChanged(
                        ptr,
                        numberOfMatches > 0 ? activeMatchOrdinal : -1,
                        numberOfMatches));
                }
            });
            mWebView.findAllAsync(text);
        });
    }

    /**
     * Stop find-in-page and clear highlights
     */
    public void stopFind() {
        runOnMainThread(() -> {
            if (mWebView == null) return;
            mCurrentFindQuery = null;
            mWebView.clearMatches();
            mWebView.setFindListener(null);
            withNativePtr(ptr -> nativeOnFindResultChanged(ptr, -1, 0));
        });
    }

    /**
     * Evaluate JavaScript and notify result via callback
     */
    public void evaluateJavaScript(String script) {
        runOnMainThread(() -> {
            if (mWebView == null) return;
            mWebView.evaluateJavascript(script, result ->
                withNativePtr(ptr -> nativeOnJavaScriptResult(ptr, result != null ? result : "", ""))
            );
        });
    }

    /** Run a script nobody waits for the result of. */
    public void runScript(String script) {
        runOnMainThread(() -> {
            if (mWebView == null) return;
            mWebView.evaluateJavascript(script, null);
        });
    }

    /**
     * Post message to JavaScript WebChannel transport
     *
     * @param recipient the only origin whose page may get it; empty for any page
     */
    public void postMessageToJavaScript(String json, String recipient) {
        final String namespace;
        synchronized (mBridgeLock) {
            namespace = mBridgeNamespace;
        }
        String deliverScript = BridgeScriptBuilder.buildDeliverScript(namespace, json, recipient);

        runOnMainThread(() -> {
            if (mWebView == null) return;
            mWebView.evaluateJavascript(deliverScript, value ->
                Log.d(TAG, "postMessageToJavaScript result: " + value)
            );
        });
    }

    /**
     * Set WebView geometry (x, y, width, height)
     */
    public void setGeometry(int x, int y, int width, int height) {
        runOnMainThread(() -> {
            mGeometry = new int[] { x, y, width, height };
            if (mWebView == null) return;
            applyGeometry(x, y, width, height);
        });
    }

    private void applyGeometry(int x, int y, int width, int height) {
        ViewGroup.LayoutParams params = mWebView.getLayoutParams();
        if (params == null) {
            params = new ViewGroup.LayoutParams(width, height);
        } else {
            params.width = width;
            params.height = height;
        }
        mWebView.setLayoutParams(params);
        mWebView.setX(x);
        mWebView.setY(y);
    }

    /**
     * Set WebView visibility.
     *
     * @param grabFocus when shown, request view focus so the WebView receives
     *                  key events (notably KEYCODE_BACK; without focus
     *                  dispatchKeyEvent is not called and Back is never
     *                  forwarded to QML). Native passes false while a Qt text
     *                  input owns the soft keyboard, otherwise re-showing the
     *                  WebView (e.g. after a popup closes) would silently
     *                  redirect typing from that field into the page.
     */
    public void setVisible(boolean visible, boolean grabFocus) {
        runOnMainThread(() -> {
            mShown = visible;
            if (visible) {
                reviveIfRendererGone(true);
            } else {
                saveHistoryState();
            }
            if (mWebView == null) return;
            if (!visible) {
                mFullscreen.leave();
            }
            mWebView.setVisibility(visible ? View.VISIBLE : View.GONE);
            if (visible && grabFocus) {
                mWebView.requestFocus();
            }
        });
    }

    public void setVisible(boolean visible) {
        setVisible(visible, true);
    }

    /**
     * Capture an ARGB8888 snapshot of the WebView for freeze overlay (runs on UI thread, then notifies native).
     */
    public void captureSnapshotForFreeze(long requestId) {
        runOnMainThread(() -> {
            if (!hasNativePtr()) {
                return;
            }
            if (mWebView == null) {
                reportFreezeSnapshotFailure(requestId);
                return;
            }
            final int w = mWebView.getWidth();
            final int h = mWebView.getHeight();
            if (w <= 0 || h <= 0) {
                reportFreezeSnapshotFailure(requestId);
                return;
            }

            try {
                final Window window = resolveWindow(mWebView.getContext());
                if (window == null) {
                    captureFreezeSoftware(requestId, w, h);
                    return;
                }

                final Bitmap bitmap = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
                final int[] location = new int[2];
                mWebView.getLocationInWindow(location);
                final Rect srcRect = new Rect(location[0], location[1], location[0] + w, location[1] + h);

                PixelCopy.request(window, srcRect, bitmap, result -> {
                    if (result == PixelCopy.SUCCESS) {
                        deliverFreezeSnapshot(requestId, bitmap, w, h);
                        return;
                    }
                    bitmap.recycle();
                    Log.w(TAG, "PixelCopy freeze snapshot failed with code " + result
                            + ", falling back to software draw");
                    captureFreezeSoftware(requestId, w, h);
                }, new Handler(Looper.getMainLooper()));
            } catch (RuntimeException e) {
                Log.e(TAG, "captureSnapshotForFreeze failed", e);
                reportFreezeSnapshotFailure(requestId);
            }
        });
    }

    private void captureFreezeSoftware(long requestId, int w, int h) {
        try {
            Bitmap bitmap = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
            bitmap.eraseColor(android.graphics.Color.WHITE);
            mWebView.draw(new Canvas(bitmap));
            deliverFreezeSnapshot(requestId, bitmap, w, h);
        } catch (RuntimeException e) {
            Log.e(TAG, "software freeze snapshot failed", e);
            reportFreezeSnapshotFailure(requestId);
        }
    }

    private void deliverFreezeSnapshot(long requestId, Bitmap bitmap, int w, int h) {
        final byte[] pixels;
        try {
            ByteBuffer buffer = ByteBuffer.allocate(w * h * 4);
            buffer.order(ByteOrder.nativeOrder());
            bitmap.copyPixelsToBuffer(buffer);
            pixels = buffer.array();
        } catch (RuntimeException e) {
            Log.e(TAG, "deliverFreezeSnapshot failed", e);
            reportFreezeSnapshotFailure(requestId);
            return;
        } finally {
            bitmap.recycle();
        }
        withNativePtr(ptr -> nativeOnFreezeSnapshotReady(ptr, requestId, w, h, pixels));
    }

    private void reportFreezeSnapshotFailure(long requestId) {
        withNativePtr(ptr -> nativeOnFreezeSnapshotReady(ptr, requestId, 0, 0, null));
    }

    private Window resolveWindow(Context context) {
        Context current = context;
        while (current instanceof ContextWrapper) {
            if (current instanceof Activity) {
                return ((Activity) current).getWindow();
            }
            Context base = ((ContextWrapper) current).getBaseContext();
            if (base == current) {
                break;
            }
            current = base;
        }
        return null;
    }

    public void setInteractionEnabled(boolean enabled) {
        runOnMainThread(() -> {
            mInteractionEnabled = enabled;
            if (mWebView == null) return;
            mWebView.setFocusable(enabled);
            mWebView.setFocusableInTouchMode(enabled);
        });
    }

    /**
     * Publishes an Inline Download (blob:/data:, written by Qt) into
     * MediaStore.Downloads. Fetched downloads take the same step inside
     * DownloadFetcher; this is only the JNI door for the ones Qt writes.
     * The caller filters Incognito out.
     */
    public static void publishInlineDownload(String path, Context context, String mimeType) {
        DownloadMediaStore.registerCompleted(path, context, mimeType);
    }

    /**
     * HEAD-probe Content-Disposition/Type for unnamed downloadUrl, then the same
     * nativeOnDownloadDetected path as DownloadListener.
     */
    public void probeDownload(final String url, final String token) {
        // Never throws: a dead WebView or missing provider degrades to an
        // anonymous probe instead of losing the request (see ProbeRequest).
        final ProbeRequest request = mDownloads.probeRequest(url);
        final String ua = request.userAgent;
        final String cookies = request.cookieHeader;

        new Thread(() -> {
            // Probe failure: empty metadata; DownloadPolicy names from the URL.
            final DownloadProbe.Result probed = DownloadProbe.probeHeaders(url, ua, cookies);
            withNativePtr(ptr -> nativeOnDownloadDetected(
                    ptr,
                    url,
                    probed.contentDisposition,
                    probed.mimeType,
                    probed.contentLength,
                    ua,
                    token != null ? token : ""));
        }, "MwvDownloadProbe").start();
    }

    /**
     * Start a self-fetch download after the host accepted a Download Target.
     */
    public void startDownload(long downloadId, String url, String destination) {
        mDownloads.start(downloadId, url, destination);
    }

    public void cancelDownload(long downloadId) {
        mDownloads.cancel(downloadId);
    }

    public void pauseDownload(long downloadId) {
        mDownloads.pause(downloadId);
    }

    public void resumeDownload(long downloadId) {
        mDownloads.resume(downloadId);
    }

    /**
     * Restores back/forward history captured by saveHistoryState (delivered
     * through nativeOnStateSaved); loads fallbackUrl when the state is
     * unusable. Meant for a WebView that has not loaded anything yet.
     */
    public void restoreState(byte[] state, String fallbackUrl) {
        runOnMainThread(() -> {
            if (mWebView == null) {
                // Gone: the revive restores it.
                acceptRestoredState(state);
                return;
            }
            final WebBackForwardList history = mWebView.copyBackForwardList();
            if (mLoadIssued || (history != null && history.getSize() > 0)) {
                // WebView documents undefined results on a view with history or a load of its own.
                Log.w(TAG, "restoreState ignored: the WebView already has history");
                return;
            }
            if (restoreHistoryState(state)) {
                mLoadIssued = true;
                acceptRestoredState(state);
                return;
            }
            final String url = fallbackUrl != null && !fallbackUrl.isEmpty()
                    ? fallbackUrl : mRendererRecovery.url();
            if (!url.isEmpty()) {
                mLoadIssued = true;
                mWebView.loadUrl(url);
            }
        });
    }

    /**
     * Ends this view's renderer (API 29+). The renderer is shared by every
     * WebView of the same storage profile (by all of them where WebView runs a
     * single renderer); each gets onRenderProcessGone(crashed=false).
     */
    public void terminateRenderer() {
        runOnMainThread(() -> {
            if (mWebView == null
                    || android.os.Build.VERSION.SDK_INT < android.os.Build.VERSION_CODES.Q) {
                return;
            }
            final android.webkit.WebViewRenderProcess renderer = mWebView.getWebViewRenderProcess();
            if (renderer == null) {
                return;
            }
            Log.i(TAG, "terminateRenderer: " + (renderer.terminate() ? "terminated" : "refused"));
        });
    }

    private void saveHistoryState() {
        if (mWebView == null) {
            return;
        }
        final byte[] bytes;
        final Parcel parcel = Parcel.obtain();
        try {
            final Bundle bundle = new Bundle();
            if (mWebView.saveState(bundle) == null) {
                return;
            }
            parcel.writeBundle(bundle);
            bytes = parcel.marshall();
        } catch (RuntimeException e) {
            Log.w(TAG, "saveHistoryState failed", e);
            return;
        } finally {
            parcel.recycle();
        }
        mRendererRecovery.onStateSaved(bytes);
        withNativePtr(ptr -> nativeOnStateSaved(ptr, bytes));
    }

    private void acceptRestoredState(byte[] state) {
        mRendererRecovery.onStateSaved(state);
        withNativePtr(ptr -> nativeOnStateSaved(ptr, state));
    }

    /** Hidden WebViews leave the renderer to the system unless they play audio. */
    private void applyRendererPriority() {
        if (mWebView == null || android.os.Build.VERSION.SDK_INT < android.os.Build.VERSION_CODES.O) {
            return;
        }
        mWebView.setRendererPriorityPolicy(WebView.RENDERER_PRIORITY_IMPORTANT,
                !mMediaPlayback.isPlaying());
    }

    private boolean restoreHistoryState(byte[] state) {
        if (mWebView == null || state == null || state.length == 0) {
            return false;
        }
        final Parcel parcel = Parcel.obtain();
        try {
            parcel.unmarshall(state, 0, state.length);
            parcel.setDataPosition(0);
            final Bundle bundle = parcel.readBundle(MobileWebView.class.getClassLoader());
            return bundle != null && mWebView.restoreState(bundle) != null;
        } catch (RuntimeException e) {
            Log.w(TAG, "restoreHistoryState failed", e);
            return false;
        } finally {
            parcel.recycle();
        }
    }

    /**
     * Destroy WebView and cleanup
     */
    public void destroy() {
        mNativePtr = 0;  // zero out immediately so JNI callbacks are ignored
        mRendererRecovery.onDestroyed();
        mDownloads.cancelAll();
        mLoadGeneration.incrementAndGet();
        mPreview.close();
        mPreviewExecutor.shutdown();
        runOnMainThread(() -> {
            mFullscreen.leave();
            stopReviveOnFocus();
            mBridgeInjector.clearDocumentStartScripts();
            if (mWebView != null) {
                mProfileManager.flushCookiesIfPersistent(mOffTheRecord);
                mWebView.stopLoading();
                mWebView.loadUrl("about:blank");
                mWebView.clearHistory();
                mWebView.removeJavascriptInterface(MobileWebViewNativeBridge.NAME);
                ViewParent parent = mWebView.getParent();
                if (parent instanceof ViewGroup) {
                    ((ViewGroup) parent).removeView(mWebView);
                }
                mWebView.destroy();
                mWebView = null;
            }
            mProfileManager.destroyProfile(mActiveProfileName, mOffTheRecord);
            mActiveProfileName = null;
        });
    }

    /**
     * Get WebView instance for adding to view hierarchy
     */
    public WebView getWebView() {
        return mWebView;
    }

    // --- ChromeHost ---

    @Override
    public void onShowFullscreen(View view, WebChromeClient.CustomViewCallback callback) {
        mFullscreen.show(resolveWindow(mContext), view, callback);
    }

    @Override
    public void onHideFullscreen() {
        mFullscreen.hide();
    }

    @Override
    public void onTitleChanged(String title) {
        withNativePtr(ptr -> nativeOnTitleChanged(ptr, title));
    }

    @Override
    public void onProgressChanged(int progress) {
        withNativePtr(ptr -> nativeOnLoadProgressChanged(ptr, progress));
        notifyPageOnShow();
    }

    /**
     * A load of the host may open no page: a download, an answer without content, a page the
     * user stays on. WebView then names the page on show again instead of the load.
     *
     * A page of another site is left to onPageStarted(): WebView names it here a little earlier,
     * while messages of the page before it are still on their way.
     */
    private void notifyPageOnShow() {
        final String url = mWebView != null ? mWebView.getUrl() : null;
        if (url == null || url.equals(mWaitingUrl)) {
            return;
        }
        mWaitingUrl = null;
        if (url.equals("about:blank") || OriginUtils.isSameUpToPath(url, mStartedUrl)) {
            withNativePtr(ptr -> nativeOnPageOnShow(ptr, mLoad, url));
        }
    }

    @Override
    public void onFavicon(Bitmap icon) {
        if (icon == null) {
            return;
        }
        try {
            ByteArrayOutputStream baos = new ByteArrayOutputStream();
            icon.compress(Bitmap.CompressFormat.PNG, 100, baos);
            String base64 = Base64.encodeToString(baos.toByteArray(), Base64.NO_WRAP);
            String dataUri = "data:image/png;base64," + base64;
            withNativePtr(ptr -> nativeOnFaviconReceived(ptr, dataUri));
        } catch (Exception e) {
            Log.w(TAG, "onReceivedIcon: failed to encode favicon", e);
        }
    }

    @Override
    public void onNewWindowRequested(String url, boolean userGesture) {
        withNativePtr(ptr -> nativeOnNewWindowRequested(ptr, url, userGesture));
    }

    // --- NavigationHost ---

    @Override
    public void onNavigationStarted(String url) {
        final String navUrl = url != null ? url : "";
        mCurrentMainFrameOrigin = OriginUtils.extractOrigin(navUrl);
        mStartedUrl = navUrl;
        // Before the rest: scripts that cannot start with the page race with the page's own.
        mBridgeInjector.injectOnce(ScriptInjectionPhase.ON_PAGE_STARTED);
        mRendererRecovery.onUrl(navUrl);
        if (mMediaPlayback.reset()) {
            applyRendererPriority();
            withNativePtr(ptr -> nativeOnMediaPlaybackChanged(ptr, false));
        }
        withNativePtr(ptr -> nativeOnNavigationStarted(ptr, navUrl));
    }

    @Override
    public void onNavigationFinished(String url) {
        notifyPageOnShow();
        if (mWebView != null) {
            mDataClearManager.onPageFinished(mWebView);
        }
        mProfileManager.flushCookiesIfPersistent(mOffTheRecord);
        withNativePtr(MobileWebView.this::nativeOnNavigationFinished);
    }

    @Override
    public void onMainFrameError() {
        withNativePtr(MobileWebView.this::nativeOnNavigationFailed);
    }

    @Override
    public void onNavigationLifecycle(WebView view, boolean warnIfBridgeMissing,
                                      ScriptInjectionPhase injectionPhase) {
        handleNavigationLifecycle(view, warnIfBridgeMissing, injectionPhase);
    }

    /**
     * The renderer died (crash or low-memory kill). The WebView cannot be used
     * again: drop it, keep this object (and its Downloads), and revive it the
     * next time it is shown, loaded or reloaded. A killed renderer under a
     * shown WebView revives as soon as its window is in front again; a crashed
     * one stays down until the host reloads it, so a page that crashes its
     * renderer never reloads in a loop. Returning true keeps the app.
     */
    @Override
    public boolean onRenderProcessGone(WebView view, boolean crashed) {
        if (view != mWebView) {
            return true;
        }
        // The navigation entries live in this process, so the history is still readable.
        saveHistoryState();
        final boolean autoRevive = mRendererRecovery.shouldAutoRevive(crashed, mShown);
        Log.w(TAG, "Renderer gone (crashed=" + crashed + ", autoRevive=" + autoRevive
                + ", history=" + (mRendererRecovery.state() != null ? mRendererRecovery.state().length : 0)
                + " bytes); WebView dropped until needed again");
        mBridgeInjector.clearDocumentStartScripts();
        // The custom view belongs to the dead renderer.
        mFullscreen.hide();
        ViewParent parent = view.getParent();
        if (parent instanceof ViewGroup) {
            mViewIndex = ((ViewGroup) parent).indexOfChild(view);
            ((ViewGroup) parent).removeView(view);
        }
        view.destroy();
        mWebView = null;
        mCurrentFindQuery = null;
        if (mOffTheRecord) {
            mProfileManager.destroyProfile(mActiveProfileName, true);
            mActiveProfileName = null;
        }
        mMediaPlayback.reset();
        mRendererRecovery.onGone();
        final boolean willRevive = !mShown || autoRevive;
        withNativePtr(ptr -> nativeOnRenderProcessGone(ptr, crashed, willRevive));
        if (autoRevive) {
            reviveWhenWindowFocused();
        }
        return true;
    }

    private void reviveWhenWindowFocused() {
        if (mRootView == null) {
            return;
        }
        mRendererRecovery.scheduleAutoRevive();
        if (mRootView.hasWindowFocus()) {
            mMainHandler.post(this::autoRevive);
            return;
        }
        stopReviveOnFocus();
        mReviveOnFocus = hasFocus -> {
            if (!hasFocus) {
                return;
            }
            stopReviveOnFocus();
            autoRevive();
        };
        mRootView.getViewTreeObserver().addOnWindowFocusChangeListener(mReviveOnFocus);
    }

    private void autoRevive() {
        if (!mRendererRecovery.takeScheduledAutoRevive()) {
            return;
        }
        if (mShown && reviveIfRendererGone(true)) {
            mRendererRecovery.onAutoRevived();
        }
    }

    private void stopReviveOnFocus() {
        if (mReviveOnFocus == null || mRootView == null) {
            return;
        }
        // Removal inside the callback itself is allowed (the observer copies its listeners).
        mRootView.getViewTreeObserver().removeOnWindowFocusChangeListener(mReviveOnFocus);
        mReviveOnFocus = null;
    }

    @Override
    public boolean handleCustomScheme(WebView view, Uri uri) {
        return CustomSchemeUrlHandler.handle(view, uri);
    }

    @Override
    public boolean permitsNavigation(String url) {
        return mPreview.permitsNavigation(url);
    }

    @Override
    public WebResourceResponse interceptRequest(String url, boolean mainFrame) {
        return mPreview.interceptRequest(url, mainFrame);
    }

    // --- NativeBridgeHost ---

    @Override
    public long nativePtr() {
        return mNativePtr;
    }

    @Override
    public String currentMainFrameOrigin() {
        return mCurrentMainFrameOrigin;
    }

    @Override
    public void onWebMessage(String message, String origin, boolean isMainFrame) {
        // Posted, because some WebViews hand over a message before the onPageStarted() of its page.
        mMainHandler.post(() -> withNativePtr(ptr -> nativeOnWebMessageReceived(ptr, message,
                OriginUtils.ofSender(origin, mCurrentMainFrameOrigin), isMainFrame)));
    }

    @Override
    public void onMediaPlaybackChanged(String documentId, boolean playing) {
        mMainHandler.post(() -> {
            if (mMediaPlayback.report(documentId, playing)) {
                final boolean now = mMediaPlayback.isPlaying();
                applyRendererPriority();
                withNativePtr(ptr -> nativeOnMediaPlaybackChanged(ptr, now));
            }
        });
    }

    // --- BridgeInjectorHost ---

    @Override
    public WebView webView() {
        return mWebView;
    }

    @Override
    public BridgeState snapshot() {
        synchronized (mBridgeLock) {
            return new BridgeState(
                mBridgeInstalled,
                new ArrayList<>(mUserScripts),
                mBootstrapPageScript,
                mBootstrapBridgeScript,
                mInlineDownloadScript,
                mMediaPlaybackScript);
        }
    }

    @Override
    public boolean hearsPagesFromTheStart() {
        return mHearsPagesFromTheStart;
    }

    private boolean hasNativePtr() {
        return mNativePtr != 0;
    }

    private void withNativePtr(NativeCallback callback) {
        long ptr = mNativePtr;
        if (ptr != 0) {
            callback.invoke(ptr);
        }
    }

    private void handleNavigationLifecycle(WebView view, boolean warnWhenBridgeMissing,
                                           ScriptInjectionPhase injectionPhase) {
        final boolean installed;
        synchronized (mBridgeLock) {
            installed = mBridgeInstalled;
        }

        if (installed) {
            mBridgeInjector.injectOnce(injectionPhase);
        } else if (warnWhenBridgeMissing) {
            Log.w(TAG, "onPageStarted: bridge not installed yet");
        }
        withNativePtr(ptr -> nativeOnNavigationStateChanged(ptr, view.canGoBack(), view.canGoForward()));
        notifyHistoryState(view);
    }

    private void notifyHistoryState(WebView view) {
        if (view == null) {
            return;
        }

        WebBackForwardList list = view.copyBackForwardList();
        if (list == null) {
            withNativePtr(ptr -> nativeOnHistoryChanged(ptr, new String[0], new String[0], -1));
            return;
        }

        int size = list.getSize();
        String[] urls = new String[size];
        String[] titles = new String[size];
        for (int i = 0; i < size; i++) {
            WebHistoryItem item = list.getItemAtIndex(i);
            if (item == null) {
                urls[i] = "";
                titles[i] = "";
                continue;
            }
            String itemUrl = item.getUrl();
            String itemTitle = item.getTitle();
            urls[i] = itemUrl != null ? itemUrl : "";
            titles[i] = itemTitle != null ? itemTitle : "";
        }

        withNativePtr(ptr -> nativeOnHistoryChanged(ptr, urls, titles, list.getCurrentIndex()));
    }

    // Native callback methods (implemented in C++)
    private native void nativeOnWebMessageReceived(long nativePtr, String message,
                                                   String origin, boolean isMainFrame);
    private native void nativeOnNavigationStarted(long nativePtr, String url);
    /**
     * Link/image long-press: notify host and consume; else fall through (selection).
     */
    private boolean handleLongPress() {
        if (mWebView == null) {
            return false;
        }
        final WebView.HitTestResult hit = mWebView.getHitTestResult();
        if (hit == null) {
            return false;
        }
        final float x = mLastTouchX;
        final float y = mLastTouchY;
        final String extra = hit.getExtra();

        switch (hit.getType()) {
            case WebView.HitTestResult.SRC_ANCHOR_TYPE: {
                if (extra == null || extra.isEmpty()) {
                    return false;
                }
                notifyLinkLongPressed(extra, "", x, y);
                return true;
            }
            case WebView.HitTestResult.IMAGE_TYPE: {
                if (extra == null || extra.isEmpty()) {
                    return false;
                }
                notifyLinkLongPressed("", extra, x, y);
                return true;
            }
            case WebView.HitTestResult.SRC_IMAGE_ANCHOR_TYPE: {
                // SRC_IMAGE_ANCHOR: extra is img src; href via requestFocusNodeHref.
                final Message hrefMsg = new Handler(Looper.getMainLooper()) {
                    @Override
                    public void handleMessage(Message m) {
                        final Bundle data = m.getData();
                        final String href = data != null ? data.getString("url") : null;
                        final String src = data != null ? data.getString("src") : null;
                        notifyLinkLongPressed(
                                href != null ? href : "",
                                src != null ? src : (extra != null ? extra : ""),
                                x, y);
                    }
                }.obtainMessage();
                mWebView.requestFocusNodeHref(hrefMsg);
                return true;
            }
            default:
                return false;
        }
    }

    private void notifyLinkLongPressed(String linkUrl, String imageUrl, float x, float y) {
        withNativePtr(ptr -> nativeOnLinkLongPressed(ptr, linkUrl, imageUrl, x, y));
    }

    private native void nativeOnNavigationFinished(long nativePtr);
    private native void nativeOnPageOnShow(long nativePtr, long load, String url);
    private native void nativeOnNavigationFailed(long nativePtr);
    private native void nativeOnJavaScriptResult(long nativePtr, String result, String error);
    private native void nativeOnTitleChanged(long nativePtr, String title);
    private native void nativeOnNavigationStateChanged(long nativePtr, boolean canGoBack, boolean canGoForward);
    private native void nativeOnBackRequested(long nativePtr, boolean pressed);
    private native void nativeOnHistoryChanged(long nativePtr, String[] urls, String[] titles, int currentHistoryIndex);
    private native void nativeOnNewWindowRequested(long nativePtr, String url, boolean userInitiated);
    private native void nativeOnLoadProgressChanged(long nativePtr, int progress);
    private native void nativeOnFaviconReceived(long nativePtr, String faviconUrl);
    private native void nativeOnFindResultChanged(long nativePtr, int activeMatchIndex, int matchCount);
    private native void nativeOnFreezeSnapshotReady(long nativePtr, long requestId, int width, int height,
                                                    byte[] pixels);
    private native void nativeOnClearHttpCacheCompleted(long nativePtr, long requestId);
    private native void nativeOnDeleteAllCookiesCompleted(long nativePtr, long requestId);
    private native void nativeOnClearDomStorageCompleted(long nativePtr, long requestId);
    private native void nativeOnClearSiteDataCompleted(long nativePtr, long requestId);
    private native void nativeOnDownloadDetected(long nativePtr, String url, String contentDisposition,
                                                 String mimeType, long contentLength, String userAgent,
                                                 String token);
    private native void nativeOnDownloadProgress(long nativePtr, long downloadId,
                                                 long receivedBytes, long totalBytes);
    private native void nativeOnDownloadFinished(long nativePtr, long downloadId,
                                                 boolean ok, String error);
    private native void nativeOnLinkLongPressed(long nativePtr, String linkUrl, String imageUrl,
                                                float x, float y);
    private native void nativeOnRenderProcessGone(long nativePtr, boolean crashed, boolean willRevive);
    private native void nativeOnMediaPlaybackChanged(long nativePtr, boolean playing);
    private native void nativeOnStateSaved(long nativePtr, byte[] state);
}
