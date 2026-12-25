#include "MobileWebView/mobilewebviewbackend.h"
#include "MobileWebView/mobilewebviewcapabilities.h"
#include "../common/mobilewebviewbackend_p.h"
#include "../common/inlinedownloadcodec.h"
#include "../common/origin_utils.h"
#include "../common/focus_policy.h"
#include "../common/userscript_utils.h"
#include "../common/android_js_result.h"

#ifdef Q_OS_ANDROID

#include <QDebug>
#include <QQuickWindow>
#include <QKeyEvent>
#include <QCoreApplication>
#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJniObject>
#include <QJniEnvironment>
#include <QtMath>
#include <QVariantMap>
#include <QImage>
#include <QByteArray>
#include <QPointer>
#include <optional>
#include <functional>
#include <utility>

// =============================================================================
// AndroidWebViewPrivate - Android-specific implementation
// =============================================================================

class AndroidWebViewPrivate : public MobileWebViewBackendPrivate
{
public:
    explicit AndroidWebViewPrivate(MobileWebViewBackend *q);
    ~AndroidWebViewPrivate() override;
    
    // Platform-specific implementations
    bool initNativeView() override;
    void destroyNativeView() override;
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
    void clearHttpCacheImpl(std::function<void()> completion) override;
    void deleteAllCookiesImpl(std::function<void()> completion) override;
    void clearDomStorageImpl(std::function<void()> completion) override;
    void clearSiteDataImpl(const QString &origin, std::function<void()> completion) override;
    bool clearSiteDataSupportedImpl() const override;
    void evaluateJavaScript(const QString &script) override;
    void evaluateInPageWorld(const QString &script) override;
    void updateNativeGeometry(const QRectF &rect) override;
    void updateNativeVisibility(bool visible) override;
    bool installBridgeImpl(const QString &ns, const QStringList &origins, 
                          const QString &invokeKey, const QString &webChannelScriptPath) override;
    void postMessageToJavaScript(const QString &json) override;
    void setupNativeViewImpl() override;
    void updateInteractionEnabled(bool enabled) override;
    void setZoomFactorImpl(qreal factor) override;
    void setHttpUserAgentImpl(const QString &userAgent) override;
    void findTextImpl(const QString &text, int flags) override;
    void stopFindImpl() override;
    bool findSupportedImpl() const override;
    bool hasNativeFindPanelImpl() const override;
    // showFindPanelImpl/hideFindPanelImpl: base-class no-ops — the QML find
    // panel is used on Android.
    bool inPageMediaPlaybackSupportedImpl() const override;
    bool pdfViewerSupportedImpl() const override;
    bool readsContentUrisImpl() const override { return true; }
    void captureSnapshotImpl(quint64 requestId) override;
    void detachNativeViewFromSceneImpl() override;
    void startDownloadImpl(quint64 downloadId, const QUrl &url,
                           const QString &destinationPath) override;
    void cancelDownloadImpl(quint64 downloadId) override;
    void pauseDownloadImpl(quint64 downloadId) override;
    void resumeDownloadImpl(quint64 downloadId) override;
    void restoreStateImpl(const QByteArray &state) override;
    void terminateRendererImpl() override;

    // JNI helper methods
    void cleanupJni();
    jobject createWebView();
    void destroyWebView();
    void callSimpleVoidMethod(jmethodID method);
    bool callLongVoidMethod(jmethodID method, jlong requestId);
    quint64 storeClearCompletion(std::function<void()> completion);
    void completeClearRequest(quint64 requestId);
    void finishAllPendingClears();
    bool clearJniExceptionIfAny(QJniEnvironment &env);
    jobjectArray createJavaStringArray(QJniEnvironment &env, const QStringList &values);
    void giveScript(jmethodID method, const QString &script);
    
    // Callback handlers (called from JNI)
    void onWebMessageReceived(const QString &message, const QString &origin, bool isMainFrame);
    void onLinkLongPressedPx(const QUrl &linkUrl, const QUrl &imageUrl, QPointF posPx);
    void requestUrlDownloadImpl(const QUrl &url, const QString &suggestedFileName,
                                const QString &token) override;
    void onNavigationStarted(const QString &url);
    void onNavigationFinished();
    void onPageOnShow(jlong load, const QString &url);
    void onNavigationFailed();
    void onTitleChanged(const QString &title);
    void onNavigationStateChanged(bool canGoBack, bool canGoForward);
    void onHistoryChanged(const QVariantList &historyItems, int currentHistoryIndex);
    void onNewWindowRequested(const QString &url, bool userInitiated);
    void onJavaScriptResult(const QString &result, const QString &error);
    void onLoadProgressChanged(int progress);
    void onFaviconReceived(const QString &faviconUrl);
    void onFindResultChanged(int activeMatchIndex, int matchCount);
    void onClearCompleted(quint64 requestId);
    
private:
    jobject m_webViewObject = nullptr;  // Global reference to Java MobileWebView
    jclass m_webViewClass = nullptr;
    
    // JNI method IDs (cached for performance)
    jmethodID m_loadUrlMethod = nullptr;
    jmethodID m_loadHtmlMethod = nullptr;
    jmethodID m_loadFileUrlMethod = nullptr;
    jmethodID m_goBackMethod = nullptr;
    jmethodID m_goForwardMethod = nullptr;
    jmethodID m_goBackOrForwardMethod = nullptr;
    jmethodID m_reloadMethod = nullptr;
    jmethodID m_stopMethod = nullptr;
    jmethodID m_evaluateJavaScriptMethod = nullptr;
    jmethodID m_runScriptMethod = nullptr;
    jmethodID m_setGeometryMethod = nullptr;
    jmethodID m_setVisibleMethod = nullptr;
    jmethodID m_destroyMethod = nullptr;
    jmethodID m_setInteractionEnabledMethod = nullptr;
    jmethodID m_clearHistoryMethod = nullptr;
    jmethodID m_clearHttpCacheMethod = nullptr;
    jmethodID m_deleteAllCookiesMethod = nullptr;
    jmethodID m_clearDomStorageMethod = nullptr;
    jmethodID m_clearSiteDataMethod = nullptr;
    jmethodID m_reloadAndBypassCacheMethod = nullptr;
    jmethodID m_setZoomFactorMethod = nullptr;
    jmethodID m_setHttpUserAgentMethod = nullptr;
    jmethodID m_findTextMethod = nullptr;
    jmethodID m_stopFindMethod = nullptr;
    jmethodID m_captureSnapshotForFreezeMethod = nullptr;
    jmethodID m_startDownloadMethod = nullptr;
    jmethodID m_probeDownloadMethod = nullptr;
    jmethodID m_cancelDownloadMethod = nullptr;
    jmethodID m_pauseDownloadMethod = nullptr;
    jmethodID m_resumeDownloadMethod = nullptr;
    jmethodID m_restoreStateMethod = nullptr;
    jmethodID m_terminateRendererMethod = nullptr;

    bool m_jniInitialized = false;
    QMutex m_jniMutex;  // Protect JNI calls

    std::optional<QRect> m_lastGeometry;
    // The loads Java is given have numbers. After stop() none is awaited: 0.
    jlong m_lastLoad = 0;
    jlong m_awaitedLoad = 0;
    quint64 m_nextClearRequestId = 0;
    QHash<quint64, std::function<void()>> m_pendingClearCompletions;
};

namespace {

// WebSettings.getDefaultUserAgent needs no WebView, so it is safe on the Qt thread.
QString platformDefaultHttpUserAgent()
{
    static QString cached;
    if (!cached.isEmpty()) {
        return cached;
    }
    const QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid()) {
        return {};
    }
    QJniEnvironment env;
    const QJniObject userAgent = QJniObject::callStaticObjectMethod(
        "android/webkit/WebSettings", "getDefaultUserAgent",
        "(Landroid/content/Context;)Ljava/lang/String;", context.object());
    // Throws on devices with no WebView provider.
    if (env.checkAndClearExceptions() || !userAgent.isValid()) {
        return {};
    }
    cached = userAgent.toString();
    return cached;
}

/// Hands a finished file to the Java side, which copies it into
/// MediaStore.Downloads so the system file UI can see it.
void publishDownloadToSystem(const QString &path, const QString &mimeType)
{
    const QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid()) {
        return;
    }
    QJniEnvironment env;
    QJniObject::callStaticMethod<void>(
        "org/mobilewebview/MobileWebView", "publishInlineDownload",
        "(Ljava/lang/String;Landroid/content/Context;Ljava/lang/String;)V",
        QJniObject::fromString(path).object<jstring>(), context.object(),
        QJniObject::fromString(mimeType).object<jstring>());
    env.checkAndClearExceptions();
}
} // namespace

AndroidWebViewPrivate::AndroidWebViewPrivate(MobileWebViewBackend *q)
    : MobileWebViewBackendPrivate(q)
{
    m_defaultHttpUserAgent = platformDefaultHttpUserAgent();

    // Inline Downloads are written by Qt, so they miss the publish step the
    // Java fetcher runs for network transfers. Incognito is never published.
    if (m_downloadRegistry) {
        // The Java side copies only the file the view's Read Grant lets it copy out.
        m_downloadRegistry->setLocalCopies(true);
        m_downloadRegistry->setInlinePublisher(
            [this](const QString &path, const QString &mimeType) {
                if (m_offTheRecord) {
                    return;
                }
                publishDownloadToSystem(path, mimeType);
            });
    }
}

AndroidWebViewPrivate::~AndroidWebViewPrivate()
{
    cleanupJni();
}

void AndroidWebViewPrivate::destroyNativeView()
{
    if (m_webViewObject) {
        destroyWebView();
    }
    finishAllPendingClears();
}

bool AndroidWebViewPrivate::initNativeView()
{
    QJniEnvironment env;
    if (!env.isValid()) {
        qWarning() << "AndroidWebViewPrivate: Invalid JNI environment";
        return false;
    }

    if (m_jniInitialized && m_webViewClass) {
        m_webViewObject = createWebView();
        if (!m_webViewObject) {
            qWarning() << "AndroidWebViewPrivate: Failed to recreate WebView object";
            return false;
        }
        return true;
    }

    // Load MobileWebView class
    jclass localClass = env->FindClass("org/mobilewebview/MobileWebView");
    if (!localClass) {
        qWarning() << "AndroidWebViewPrivate: Failed to find MobileWebView class";
        env->ExceptionDescribe();
        env->ExceptionClear();
        return false;
    }

    m_webViewClass = static_cast<jclass>(env->NewGlobalRef(localClass));
    env->DeleteLocalRef(localClass);

    if (!m_webViewClass) {
        qWarning() << "AndroidWebViewPrivate: Failed to create global ref for MobileWebView class";
        return false;
    }

    // Create WebView object
    m_webViewObject = createWebView();
    if (!m_webViewObject) {
        qWarning() << "AndroidWebViewPrivate: Failed to create WebView object";
        return false;
    }

    // Cache method IDs
    m_loadUrlMethod = env->GetMethodID(m_webViewClass, "loadUrl", "(Ljava/lang/String;J)V");
    m_loadHtmlMethod = env->GetMethodID(m_webViewClass, "loadHtml", "(Ljava/lang/String;Ljava/lang/String;J)V");
    m_loadFileUrlMethod = env->GetMethodID(m_webViewClass, "loadFileUrl", "(Ljava/lang/String;Ljava/lang/String;J)V");
    m_goBackMethod = env->GetMethodID(m_webViewClass, "goBack", "()V");
    m_goForwardMethod = env->GetMethodID(m_webViewClass, "goForward", "()V");
    m_goBackOrForwardMethod = env->GetMethodID(m_webViewClass, "goBackOrForward", "(I)V");
    m_reloadMethod = env->GetMethodID(m_webViewClass, "reload", "()V");
    m_stopMethod = env->GetMethodID(m_webViewClass, "stop", "()V");
    m_evaluateJavaScriptMethod = env->GetMethodID(m_webViewClass, "evaluateJavaScript", "(Ljava/lang/String;)V");
    m_runScriptMethod = env->GetMethodID(m_webViewClass, "runScript", "(Ljava/lang/String;)V");
    m_setGeometryMethod = env->GetMethodID(m_webViewClass, "setGeometry", "(IIII)V");
    m_setVisibleMethod = env->GetMethodID(m_webViewClass, "setVisible", "(ZZ)V");
    m_destroyMethod = env->GetMethodID(m_webViewClass, "destroy", "()V");
    m_setInteractionEnabledMethod = env->GetMethodID(m_webViewClass, "setInteractionEnabled", "(Z)V");
    m_clearHistoryMethod = env->GetMethodID(m_webViewClass, "clearHistory", "()V");
    m_clearHttpCacheMethod = env->GetMethodID(m_webViewClass, "clearHttpCache", "(J)V");
    m_deleteAllCookiesMethod = env->GetMethodID(m_webViewClass, "deleteAllCookies", "(J)V");
    m_clearDomStorageMethod = env->GetMethodID(m_webViewClass, "clearDomStorage", "(J)V");
    m_clearSiteDataMethod = env->GetMethodID(m_webViewClass, "clearSiteData", "(Ljava/lang/String;J)V");
    m_reloadAndBypassCacheMethod = env->GetMethodID(m_webViewClass, "reloadAndBypassCache", "()V");
    m_setZoomFactorMethod = env->GetMethodID(m_webViewClass, "setZoomFactor", "(F)V");
    m_setHttpUserAgentMethod = env->GetMethodID(m_webViewClass, "setHttpUserAgent", "(Ljava/lang/String;)V");
    m_findTextMethod = env->GetMethodID(m_webViewClass, "findText", "(Ljava/lang/String;I)V");
    m_stopFindMethod = env->GetMethodID(m_webViewClass, "stopFind", "()V");
    m_captureSnapshotForFreezeMethod = env->GetMethodID(m_webViewClass, "captureSnapshotForFreeze", "(J)V");
    m_startDownloadMethod = env->GetMethodID(m_webViewClass, "startDownload",
        "(JLjava/lang/String;Ljava/lang/String;)V");
    m_probeDownloadMethod = env->GetMethodID(m_webViewClass, "probeDownload",
        "(Ljava/lang/String;Ljava/lang/String;)V");
    m_cancelDownloadMethod = env->GetMethodID(m_webViewClass, "cancelDownload", "(J)V");
    m_pauseDownloadMethod = env->GetMethodID(m_webViewClass, "pauseDownload", "(J)V");
    m_resumeDownloadMethod = env->GetMethodID(m_webViewClass, "resumeDownload", "(J)V");
    m_restoreStateMethod = env->GetMethodID(m_webViewClass, "restoreState", "([BLjava/lang/String;)V");
    m_terminateRendererMethod = env->GetMethodID(m_webViewClass, "terminateRenderer", "()V");

    m_jniInitialized = true;

    m_viewStoreOffTheRecord = m_offTheRecord;
    m_viewStoreName = m_storageName;

    // Apply before any load that setupNativeViewImpl may kick off on first create.
    setHttpUserAgentImpl(m_httpUserAgent);

    return true;
}

void AndroidWebViewPrivate::cleanupJni()
{
    QMutexLocker locker(&m_jniMutex);
    
    if (m_webViewObject) {
        destroyWebView();
    }

    QJniEnvironment env;
    if (env.isValid()) {
        if (m_webViewClass) {
            env->DeleteGlobalRef(m_webViewClass);
            m_webViewClass = nullptr;
        }
    }

    m_jniInitialized = false;
    locker.unlock();
    finishAllPendingClears();
}

namespace {

// pdf_viewer.js, read once per process from the resources.
const QByteArray &pdfViewerScript()
{
    static const QByteArray script = [] {
        QFile file(QStringLiteral(":/CustomWebView/js/pdf_viewer.js"));
        if (!file.open(QIODevice::ReadOnly)) {
            qWarning() << "AndroidWebViewPrivate: Failed to load pdf_viewer.js";
            return QByteArray();
        }
        return file.readAll();
    }();
    return script;
}

} // namespace

jobject AndroidWebViewPrivate::createWebView()
{
    QJniEnvironment env;
    if (!env.isValid()) {
        return nullptr;
    }

    // Get Android context
    QJniObject activity = QNativeInterface::QAndroidApplication::context();
    if (!activity.isValid()) {
        qWarning() << "AndroidWebViewPrivate: Failed to get Android context";
        return nullptr;
    }

    // Prefer android.R.id.content for stable content coordinates/insets.
    constexpr jint kAndroidContentViewId = 0x01020002; // android.R.id.content
    QJniObject contentView = activity.callObjectMethod("findViewById",
        "(I)Landroid/view/View;", kAndroidContentViewId);
    jobject rootView = contentView.object();
    if (!rootView) {
        QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
        if (window.isValid()) {
            QJniObject decorView = window.callObjectMethod("getDecorView", "()Landroid/view/View;");
            rootView = decorView.object();
        }
    }

    // Create MobileWebView instance
    jmethodID constructor = env->GetMethodID(m_webViewClass, "<init>",
        "(Landroid/content/Context;JLandroid/view/View;Ljava/lang/String;Z)V");
    
    if (!constructor) {
        qWarning() << "AndroidWebViewPrivate: Failed to find constructor";
        env->ExceptionDescribe();
        env->ExceptionClear();
        return nullptr;
    }

    const jstring jStorageName = env->NewStringUTF(m_storageName.toUtf8().constData());
    const jboolean jOffTheRecord = m_offTheRecord ? JNI_TRUE : JNI_FALSE;

    jobject localObj = env->NewObject(m_webViewClass, constructor, 
                                      activity.object(), 
                                      reinterpret_cast<jlong>(this),
                                      rootView,
                                      jStorageName,
                                      jOffTheRecord);
    
    env->DeleteLocalRef(jStorageName);
    
    if (!localObj) {
        qWarning() << "AndroidWebViewPrivate: Failed to create MobileWebView instance";
        env->ExceptionDescribe();
        env->ExceptionClear();
        return nullptr;
    }

    // Create global reference
    jobject globalObj = env->NewGlobalRef(localObj);
    env->DeleteLocalRef(localObj);

    // The PDF viewer page's script lives with the other page scripts.
    if (jmethodID setScript = env->GetMethodID(m_webViewClass, "setPdfViewerScript",
                                               "(Ljava/lang/String;)V")) {
        jstring script = env->NewStringUTF(pdfViewerScript().constData());
        env->CallVoidMethod(globalObj, setScript, script);
        env->DeleteLocalRef(script);
    }

    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
    }

    return globalObj;
}

void AndroidWebViewPrivate::destroyWebView()
{
    QJniEnvironment env;
    if (!env.isValid() || !m_webViewObject) {
        return;
    }

    if (m_destroyMethod) {
        env->CallVoidMethod(m_webViewObject, m_destroyMethod);
    }

    env->DeleteGlobalRef(m_webViewObject);
    m_webViewObject = nullptr;
    m_lastGeometry.reset();

    clearJniExceptionIfAny(env);
}

void AndroidWebViewPrivate::callSimpleVoidMethod(jmethodID method)
{
    QMutexLocker locker(&m_jniMutex);
    if (!m_jniInitialized) {
        return;
    }

    QJniEnvironment env;
    if (!env.isValid() || !m_webViewObject || !method) {
        return;
    }

    env->CallVoidMethod(m_webViewObject, method);
    clearJniExceptionIfAny(env);
}

bool AndroidWebViewPrivate::callLongVoidMethod(jmethodID method, jlong requestId)
{
    QMutexLocker locker(&m_jniMutex);
    if (!m_jniInitialized) {
        return false;
    }

    QJniEnvironment env;
    if (!env.isValid() || !m_webViewObject || !method) {
        return false;
    }

    env->CallVoidMethod(m_webViewObject, method, requestId);
    return !clearJniExceptionIfAny(env);
}

quint64 AndroidWebViewPrivate::storeClearCompletion(std::function<void()> completion)
{
    const quint64 requestId = ++m_nextClearRequestId;
    if (completion) {
        m_pendingClearCompletions.insert(requestId, std::move(completion));
    }
    return requestId;
}

void AndroidWebViewPrivate::completeClearRequest(quint64 requestId)
{
    const auto completion = m_pendingClearCompletions.take(requestId);
    if (completion) {
        completion();
    }
}

void AndroidWebViewPrivate::finishAllPendingClears()
{
    QHash<quint64, std::function<void()>> pending = std::move(m_pendingClearCompletions);
    m_pendingClearCompletions.clear();
    for (auto &completion : pending) {
        if (completion) {
            completion();
        }
    }
}

bool AndroidWebViewPrivate::clearJniExceptionIfAny(QJniEnvironment &env)
{
    if (!env->ExceptionCheck()) {
        return false;
    }

    env->ExceptionDescribe();
    env->ExceptionClear();
    return true;
}

jobjectArray AndroidWebViewPrivate::createJavaStringArray(QJniEnvironment &env, const QStringList &values)
{
    jclass stringClass = env->FindClass("java/lang/String");
    if (!stringClass) {
        clearJniExceptionIfAny(env);
        return nullptr;
    }

    jobjectArray array = env->NewObjectArray(values.size(), stringClass, nullptr);
    env->DeleteLocalRef(stringClass);
    if (!array) {
        clearJniExceptionIfAny(env);
        return nullptr;
    }

    for (int i = 0; i < values.size(); ++i) {
        jstring jstr = env->NewStringUTF(values[i].toUtf8().constData());
        if (!jstr) {
            env->DeleteLocalRef(array);
            clearJniExceptionIfAny(env);
            return nullptr;
        }
        env->SetObjectArrayElement(array, i, jstr);
        env->DeleteLocalRef(jstr);
        if (clearJniExceptionIfAny(env)) {
            env->DeleteLocalRef(array);
            return nullptr;
        }
    }

    return array;
}

void AndroidWebViewPrivate::loadUrlImpl(const QUrl &url)
{
    QMutexLocker locker(&m_jniMutex);
    
    if (!m_jniInitialized) {
        qWarning() << "AndroidWebViewPrivate: JNI not initialized";
        return;
    }
    
    QJniEnvironment env;
    if (!env.isValid() || !m_webViewObject || !m_loadUrlMethod) {
        return;
    }

    m_awaitedLoad = ++m_lastLoad;
    jstring jUrl = env->NewStringUTF(url.toString().toUtf8().constData());
    env->CallVoidMethod(m_webViewObject, m_loadUrlMethod, jUrl, m_awaitedLoad);
    env->DeleteLocalRef(jUrl);

    clearJniExceptionIfAny(env);
}

void AndroidWebViewPrivate::loadHtmlImpl(const QString &html, const QUrl &baseUrl)
{
    QMutexLocker locker(&m_jniMutex);
    
    if (!m_jniInitialized) {
        qWarning() << "AndroidWebViewPrivate: JNI not initialized";
        return;
    }
    
    QJniEnvironment env;
    if (!env.isValid() || !m_webViewObject || !m_loadHtmlMethod) {
        return;
    }

    m_awaitedLoad = ++m_lastLoad;
    jstring jHtml = env->NewStringUTF(html.toUtf8().constData());
    jstring jBaseUrl = env->NewStringUTF(baseUrl.toString().toUtf8().constData());
    env->CallVoidMethod(m_webViewObject, m_loadHtmlMethod, jHtml, jBaseUrl, m_awaitedLoad);
    env->DeleteLocalRef(jHtml);
    env->DeleteLocalRef(jBaseUrl);

    clearJniExceptionIfAny(env);
}

// The Android WebView has no read-access concept of its own: the Java side
// records the Read Grant and opens file:// or content:// for this view only.
void AndroidWebViewPrivate::loadFileUrlImpl(const QString &fileUrl, const QString &readAccessUrl)
{
    QMutexLocker locker(&m_jniMutex);

    if (!m_jniInitialized) {
        qWarning() << "AndroidWebViewPrivate: JNI not initialized";
        return;
    }

    QJniEnvironment env;
    if (!env.isValid() || !m_webViewObject || !m_loadFileUrlMethod) {
        return;
    }

    m_awaitedLoad = ++m_lastLoad;
    // As the host named them: Java opens a content:// URI by its exact authority.
    jstring jUrl = env->NewStringUTF(fileUrl.toUtf8().constData());
    jstring jReadAccess = env->NewStringUTF(readAccessUrl.toUtf8().constData());
    env->CallVoidMethod(m_webViewObject, m_loadFileUrlMethod, jUrl, jReadAccess, m_awaitedLoad);
    env->DeleteLocalRef(jUrl);
    env->DeleteLocalRef(jReadAccess);

    clearJniExceptionIfAny(env);
}

void AndroidWebViewPrivate::goBackImpl()
{
    callSimpleVoidMethod(m_goBackMethod);
}

void AndroidWebViewPrivate::goForwardImpl()
{
    callSimpleVoidMethod(m_goForwardMethod);
}

void AndroidWebViewPrivate::goBackOrForwardImpl(int offset)
{
    QMutexLocker locker(&m_jniMutex);

    if (!m_jniInitialized) {
        qWarning() << "AndroidWebViewPrivate: JNI not initialized";
        return;
    }

    QJniEnvironment env;
    if (!env.isValid() || !m_webViewObject || !m_goBackOrForwardMethod) {
        return;
    }

    env->CallVoidMethod(m_webViewObject, m_goBackOrForwardMethod, static_cast<jint>(offset));
    clearJniExceptionIfAny(env);
}

void AndroidWebViewPrivate::reloadImpl()
{
    callSimpleVoidMethod(m_reloadMethod);
}

void AndroidWebViewPrivate::reloadAndBypassCacheImpl()
{
    callSimpleVoidMethod(m_reloadAndBypassCacheMethod);
}

void AndroidWebViewPrivate::stopImpl()
{
    m_awaitedLoad = 0;
    callSimpleVoidMethod(m_stopMethod);
}

void AndroidWebViewPrivate::clearHistoryImpl()
{
    callSimpleVoidMethod(m_clearHistoryMethod);
}

void AndroidWebViewPrivate::clearHttpCacheImpl(std::function<void()> completion)
{
    const quint64 requestId = storeClearCompletion(std::move(completion));
    if (!callLongVoidMethod(m_clearHttpCacheMethod, static_cast<jlong>(requestId))) {
        completeClearRequest(requestId);
    }
}

void AndroidWebViewPrivate::deleteAllCookiesImpl(std::function<void()> completion)
{
    const quint64 requestId = storeClearCompletion(std::move(completion));
    if (!callLongVoidMethod(m_deleteAllCookiesMethod, static_cast<jlong>(requestId))) {
        completeClearRequest(requestId);
    }
}

void AndroidWebViewPrivate::clearDomStorageImpl(std::function<void()> completion)
{
    const quint64 requestId = storeClearCompletion(std::move(completion));
    if (!callLongVoidMethod(m_clearDomStorageMethod, static_cast<jlong>(requestId))) {
        completeClearRequest(requestId);
    }
}

void AndroidWebViewPrivate::clearSiteDataImpl(const QString &origin, std::function<void()> completion)
{
    const quint64 requestId = storeClearCompletion(std::move(completion));

    QMutexLocker locker(&m_jniMutex);

    if (!m_jniInitialized) {
        qWarning() << "AndroidWebViewPrivate: JNI not initialized";
        locker.unlock();
        completeClearRequest(requestId);
        return;
    }

    QJniEnvironment env;
    if (!env.isValid() || !m_webViewObject || !m_clearSiteDataMethod) {
        locker.unlock();
        completeClearRequest(requestId);
        return;
    }

    jstring jOrigin = env->NewStringUTF(origin.toUtf8().constData());
    env->CallVoidMethod(m_webViewObject, m_clearSiteDataMethod, jOrigin, static_cast<jlong>(requestId));
    env->DeleteLocalRef(jOrigin);

    if (clearJniExceptionIfAny(env)) {
        locker.unlock();
        completeClearRequest(requestId);
    }
}

bool AndroidWebViewPrivate::clearSiteDataSupportedImpl() const
{
    return MobileWebViewCapabilities::isClearSiteDataSupported();
}

void AndroidWebViewPrivate::evaluateJavaScript(const QString &script)
{
    giveScript(m_evaluateJavaScriptMethod, script);
}

void AndroidWebViewPrivate::evaluateInPageWorld(const QString &script)
{
    giveScript(m_runScriptMethod, script);
}

void AndroidWebViewPrivate::giveScript(jmethodID method, const QString &script)
{
    QMutexLocker locker(&m_jniMutex);
    
    if (!m_jniInitialized) {
        qWarning() << "AndroidWebViewPrivate: JNI not initialized";
        return;
    }
    
    QJniEnvironment env;
    if (!env.isValid() || !m_webViewObject || !method) {
        return;
    }

    jstring jScript = env->NewStringUTF(script.toUtf8().constData());
    env->CallVoidMethod(m_webViewObject, method, jScript);
    env->DeleteLocalRef(jScript);

    clearJniExceptionIfAny(env);
}

void AndroidWebViewPrivate::updateNativeGeometry(const QRectF &rect)
{
    QMutexLocker locker(&m_jniMutex);
    
    if (!m_jniInitialized || !m_nativeViewSetup) {
        return;
    }

    QQuickWindow *win = q_ptr->window();
    if (!win) {
        return;
    }

    QPointF scenePos = q_ptr->mapToScene(QPointF(0, 0));
    qreal itemWidth = rect.width();
    qreal itemHeight = rect.height();

    if (itemWidth <= 0 || itemHeight <= 0) {
        return;
    }
    
    QJniEnvironment env;
    if (!env.isValid() || !m_webViewObject || !m_setGeometryMethod) {
        return;
    }

    // Qt Quick geometry is in device-independent units; Android View expects physical pixels.
    const qreal dpr = win->devicePixelRatio();
    const jint xPx = static_cast<jint>(qRound(scenePos.x() * dpr));
    const jint yPx = static_cast<jint>(qRound(scenePos.y() * dpr));
    const jint wPx = static_cast<jint>(qRound(itemWidth * dpr));
    const jint hPx = static_cast<jint>(qRound(itemHeight * dpr));

    const QRect geometry(xPx, yPx, wPx, hPx);
    if (m_lastGeometry == geometry) {
        return;
    }

    env->CallVoidMethod(m_webViewObject, m_setGeometryMethod, xPx, yPx, wPx, hPx);

    m_lastGeometry = geometry;

    clearJniExceptionIfAny(env);
}

void AndroidWebViewPrivate::updateNativeVisibility(bool visible)
{
    QMutexLocker locker(&m_jniMutex);
    
    if (!m_jniInitialized) {
        return;
    }
    
    QJniEnvironment env;
    if (!env.isValid() || !m_webViewObject || !m_setVisibleMethod) {
        return;
    }

    const bool shouldBeVisible = shouldShowNativeWebView(visible);
    const bool grabFocus = shouldBeVisible
        && MobileWebViewFocusPolicy::nativeViewMayGrabFocus(QGuiApplication::focusObject());
    env->CallVoidMethod(m_webViewObject, m_setVisibleMethod,
                        shouldBeVisible ? JNI_TRUE : JNI_FALSE,
                        grabFocus ? JNI_TRUE : JNI_FALSE);

    clearJniExceptionIfAny(env);
}

void AndroidWebViewPrivate::detachNativeViewFromSceneImpl()
{
    m_lastGeometry.reset();
}

bool AndroidWebViewPrivate::installBridgeImpl(const QString &ns, const QStringList &,
                                               const QString &invokeKey, const QString &)
{
    if (!m_jniInitialized) {
        qWarning() << "AndroidWebViewPrivate: JNI not initialized";
        return false;
    }

    // Load bootstrap scripts from Qt resources
    QFile bootstrapPageFile(QStringLiteral(":/CustomWebView/js/bootstrap_page.js"));
    QString bootstrapPageScript;
    if (bootstrapPageFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        bootstrapPageScript = QString::fromUtf8(bootstrapPageFile.readAll());
        bootstrapPageScript.replace(QStringLiteral("%NS%"), ns);
        bootstrapPageFile.close();
    } else {
        qWarning() << "AndroidWebViewPrivate: Failed to load bootstrap_page.js";
    }

    QFile bootstrapBridgeFile(QStringLiteral(":/CustomWebView/js/bootstrap_bridge_android.js"));
    QString bootstrapBridgeScript;
    if (bootstrapBridgeFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        bootstrapBridgeScript = QString::fromUtf8(bootstrapBridgeFile.readAll());
        bootstrapBridgeScript.replace(QStringLiteral("%INVOKE_KEY%"), invokeKey);
        const QJsonArray listed = QJsonArray::fromStringList(m_allowedOrigins);
        bootstrapBridgeScript.replace(QStringLiteral("%ORIGINS%"), keepsPagesOut()
            ? QString::fromUtf8(QJsonDocument(listed).toJson(QJsonDocument::Compact))
            : QStringLiteral("null"));
        bootstrapBridgeFile.close();
    } else {
        qWarning() << "AndroidWebViewPrivate: Failed to load bootstrap_bridge_android.js";
    }

    QFile inlineDownloadFile(QStringLiteral(":/CustomWebView/js/inline_download_interceptor.js"));
    QString inlineDownloadScript;
    if (inlineDownloadFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        inlineDownloadScript = QString::fromUtf8(inlineDownloadFile.readAll());
        inlineDownloadScript.replace(
            QStringLiteral("%MAX_INLINE_BYTES%"),
            QString::number(MobileWebView::InlineDownloadCodec::kMaxDecodedBytes));
        inlineDownloadFile.close();
    } else {
        qWarning() << "AndroidWebViewPrivate: Failed to load inline_download_interceptor.js";
    }

    QFile mediaPlaybackFile(QStringLiteral(":/CustomWebView/js/media_playback_watcher.js"));
    QString mediaPlaybackScript;
    if (mediaPlaybackFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        mediaPlaybackScript = QString::fromUtf8(mediaPlaybackFile.readAll());
        mediaPlaybackFile.close();
    } else {
        qWarning() << "AndroidWebViewPrivate: Failed to load media_playback_watcher.js";
    }

    // Load user scripts content
    QStringList scriptContents;
    QList<jboolean> runOnSubFrames;
    for (const QVariant &scriptVariant : m_userScripts) {
        const QString scriptPath = extractUserScriptPath(scriptVariant);

        if (!scriptPath.isEmpty()) {
            QFile file(scriptPath);
            if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
                scriptContents.append(QString::fromUtf8(file.readAll()));
                runOnSubFrames.append(scriptVariant.toMap().value(QStringLiteral("runOnSubFrames")).toBool());
                file.close();
            } else {
                qWarning() << "AndroidWebViewPrivate: Failed to read user script"
                           << "path=" << scriptPath
                           << "error=" << file.errorString();
            }
        }
    }

    qInfo() << "AndroidWebViewPrivate: Installing bridge"
            << "namespace=" << ns
            << "userScriptsLoaded=" << scriptContents.size();

    // Call Java method to install bridge
    QJniEnvironment env;
    if (!env.isValid() || !m_webViewObject) {
        qWarning() << "AndroidWebViewPrivate: Invalid JNI environment or webview object";
        return false;
    }

    jobjectArray jUserScripts = createJavaStringArray(env, scriptContents);
    if (!jUserScripts) {
        qWarning() << "AndroidWebViewPrivate: Failed to convert user scripts to Java array";
        return false;
    }

    jbooleanArray jRunOnSubFrames = env->NewBooleanArray(runOnSubFrames.size());
    if (!jRunOnSubFrames) {
        env->DeleteLocalRef(jUserScripts);
        clearJniExceptionIfAny(env);
        return false;
    }
    env->SetBooleanArrayRegion(jRunOnSubFrames, 0, runOnSubFrames.size(), runOnSubFrames.constData());

    jstring jNamespace = env->NewStringUTF(ns.toUtf8().constData());
    jstring jInvokeKey = env->NewStringUTF(invokeKey.toUtf8().constData());
    jstring jBootstrapPage = env->NewStringUTF(bootstrapPageScript.toUtf8().constData());
    jstring jBootstrapBridge = env->NewStringUTF(bootstrapBridgeScript.toUtf8().constData());
    jstring jInlineDownload = env->NewStringUTF(inlineDownloadScript.toUtf8().constData());
    jstring jMediaPlayback = env->NewStringUTF(mediaPlaybackScript.toUtf8().constData());

    jmethodID installMethod = env->GetMethodID(m_webViewClass, "installMessageBridge",
        "(Ljava/lang/String;Ljava/lang/String;[Ljava/lang/String;[Z"
        "Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V");
    
    bool success = false;
    if (installMethod) {
        env->CallVoidMethod(m_webViewObject, installMethod, jNamespace,
                           jInvokeKey, jUserScripts, jRunOnSubFrames,
                           jBootstrapPage, jBootstrapBridge, jInlineDownload, jMediaPlayback);
        success = true;
    }

    env->DeleteLocalRef(jNamespace);
    env->DeleteLocalRef(jInvokeKey);
    env->DeleteLocalRef(jBootstrapPage);
    env->DeleteLocalRef(jBootstrapBridge);
    env->DeleteLocalRef(jInlineDownload);
    env->DeleteLocalRef(jMediaPlayback);
    env->DeleteLocalRef(jUserScripts);
    env->DeleteLocalRef(jRunOnSubFrames);

    if (clearJniExceptionIfAny(env)) {
        return false;
    }

    return success;
}

void AndroidWebViewPrivate::postMessageToJavaScript(const QString &json)
{
    if (!m_jniInitialized) {
        qWarning() << "AndroidWebViewPrivate: JNI not initialized";
        return;
    }

    QJniEnvironment env;
    if (!env.isValid() || !m_webViewObject) {
        return;
    }

    jstring jJson = env->NewStringUTF(json.toUtf8().constData());
    jstring jRecipient = env->NewStringUTF(messageRecipient().toUtf8().constData());
    jmethodID method = env->GetMethodID(m_webViewClass, "postMessageToJavaScript",
        "(Ljava/lang/String;Ljava/lang/String;)V");
    
    if (method) {
        env->CallVoidMethod(m_webViewObject, method, jJson, jRecipient);
    }

    env->DeleteLocalRef(jJson);
    env->DeleteLocalRef(jRecipient);

    clearJniExceptionIfAny(env);
}

void AndroidWebViewPrivate::setupNativeViewImpl()
{
    const bool createdNow = !m_jniInitialized;
    if (!m_jniInitialized && !initNativeView()) {
        qWarning() << "AndroidWebViewPrivate::setupNativeViewImpl: initNativeView failed";
        return;
    }

    QQuickWindow *win = q_ptr->window();
    if (!win) {
        qWarning() << "AndroidWebViewPrivate::setupNativeViewImpl: no window";
        return;
    }

    m_nativeViewSetup = true;
    updateNativeVisibility(q_ptr->isVisible());
    updateNativeGeometry(QRectF(0, 0, q_ptr->width(), q_ptr->height()));

    if (createdNow) {
        ensureBridgeInstalled();
        loadInitialContent();
    }
}

void AndroidWebViewPrivate::updateInteractionEnabled(bool enabled)
{
    QMutexLocker locker(&m_jniMutex);

    if (!m_jniInitialized) {
        return;
    }

    QJniEnvironment env;
    if (!env.isValid() || !m_webViewObject || !m_setInteractionEnabledMethod) {
        return;
    }

    env->CallVoidMethod(m_webViewObject, m_setInteractionEnabledMethod,
                        enabled ? JNI_TRUE : JNI_FALSE);
    clearJniExceptionIfAny(env);
}

void AndroidWebViewPrivate::setZoomFactorImpl(qreal factor)
{
    QMutexLocker locker(&m_jniMutex);

    if (!m_jniInitialized) {
        return;
    }

    QJniEnvironment env;
    if (!env.isValid() || !m_webViewObject || !m_setZoomFactorMethod) {
        return;
    }

    env->CallVoidMethod(m_webViewObject, m_setZoomFactorMethod,
                        static_cast<jfloat>(factor));
    clearJniExceptionIfAny(env);
}

void AndroidWebViewPrivate::setHttpUserAgentImpl(const QString &userAgent)
{
    QMutexLocker locker(&m_jniMutex);

    if (!m_jniInitialized) {
        return;
    }

    QJniEnvironment env;
    if (!env.isValid() || !m_webViewObject || !m_setHttpUserAgentMethod) {
        return;
    }

    const jstring jUserAgent = userAgent.isEmpty()
        ? nullptr
        : env->NewStringUTF(userAgent.toUtf8().constData());
    env->CallVoidMethod(m_webViewObject, m_setHttpUserAgentMethod, jUserAgent);
    if (jUserAgent) {
        env->DeleteLocalRef(jUserAgent);
    }
    clearJniExceptionIfAny(env);
}

void AndroidWebViewPrivate::requestUrlDownloadImpl(const QUrl &url,
                                                   const QString &suggestedFileName,
                                                   const QString &token)
{
    // Named: detect immediately. Unnamed: HEAD-probe first (JNI miss → plain path).
    if (!suggestedFileName.isEmpty()) {
        MobileWebViewBackendPrivate::requestUrlDownloadImpl(url, suggestedFileName, token);
        return;
    }

    {
        QMutexLocker locker(&m_jniMutex);
        if (m_jniInitialized && m_webViewObject && m_probeDownloadMethod) {
            QJniEnvironment env;
            if (env.isValid()) {
                jstring jUrl = env->NewStringUTF(url.toString().toUtf8().constData());
                // The token rides through the probe so the async detection still
                // echoes it — no URL/time correlation anywhere on this path.
                // fromString: the token is opaque, so it may carry anything a
                // QString can (NewStringUTF would truncate at an embedded NUL).
                const QJniObject jToken = QJniObject::fromString(token);
                bool probed = jUrl && jToken.isValid() && !env->ExceptionCheck();
                if (probed) {
                    env->CallVoidMethod(m_webViewObject, m_probeDownloadMethod,
                                        jUrl, jToken.object<jstring>());
                    probed = !env->ExceptionCheck();
                }
                if (jUrl)
                    env->DeleteLocalRef(jUrl);
                clearJniExceptionIfAny(env);
                // A failed probe must not swallow the request — fall through to
                // the plain path instead.
                if (probed)
                    return;
            }
        }
    }

    MobileWebViewBackendPrivate::requestUrlDownloadImpl(url, suggestedFileName, token);
}

void AndroidWebViewPrivate::startDownloadImpl(quint64 downloadId, const QUrl &url,
                                              const QString &destinationPath)
{
    QMutexLocker locker(&m_jniMutex);

    if (!m_jniInitialized || !m_webViewObject || !m_startDownloadMethod) {
        QMetaObject::invokeMethod(q_ptr, [this, downloadId]() {
            onDownloadFinished(downloadId, false, QStringLiteral("Download unavailable"));
        }, Qt::QueuedConnection);
        return;
    }

    QJniEnvironment env;
    if (!env.isValid()) {
        QMetaObject::invokeMethod(q_ptr, [this, downloadId]() {
            onDownloadFinished(downloadId, false, QStringLiteral("Download unavailable"));
        }, Qt::QueuedConnection);
        return;
    }

    jstring jUrl = env->NewStringUTF(url.toString().toUtf8().constData());
    jstring jDest = env->NewStringUTF(destinationPath.toUtf8().constData());
    env->CallVoidMethod(m_webViewObject, m_startDownloadMethod,
                        static_cast<jlong>(downloadId), jUrl, jDest);
    const bool threw = clearJniExceptionIfAny(env);
    if (jUrl)
        env->DeleteLocalRef(jUrl);
    if (jDest)
        env->DeleteLocalRef(jDest);
    // The download is already InProgress; a start that threw must end it.
    if (threw) {
        QMetaObject::invokeMethod(q_ptr, [this, downloadId]() {
            onDownloadFinished(downloadId, false, QStringLiteral("Download could not start"));
        }, Qt::QueuedConnection);
    }
}

void AndroidWebViewPrivate::cancelDownloadImpl(quint64 downloadId)
{
    QMutexLocker locker(&m_jniMutex);

    if (!m_jniInitialized || !m_webViewObject || !m_cancelDownloadMethod)
        return;

    QJniEnvironment env;
    if (!env.isValid())
        return;

    env->CallVoidMethod(m_webViewObject, m_cancelDownloadMethod, static_cast<jlong>(downloadId));
    clearJniExceptionIfAny(env);
}

void AndroidWebViewPrivate::pauseDownloadImpl(quint64 downloadId)
{
    QMutexLocker locker(&m_jniMutex);

    if (!m_jniInitialized || !m_webViewObject || !m_pauseDownloadMethod)
        return;

    QJniEnvironment env;
    if (!env.isValid())
        return;

    env->CallVoidMethod(m_webViewObject, m_pauseDownloadMethod, static_cast<jlong>(downloadId));
    clearJniExceptionIfAny(env);
}

void AndroidWebViewPrivate::resumeDownloadImpl(quint64 downloadId)
{
    QMutexLocker locker(&m_jniMutex);

    if (!m_jniInitialized || !m_webViewObject || !m_resumeDownloadMethod) {
        QMetaObject::invokeMethod(q_ptr, [this, downloadId]() {
            onDownloadFinished(downloadId, false, QStringLiteral("Resume data unavailable"));
        }, Qt::QueuedConnection);
        return;
    }

    QJniEnvironment env;
    if (!env.isValid()) {
        QMetaObject::invokeMethod(q_ptr, [this, downloadId]() {
            onDownloadFinished(downloadId, false, QStringLiteral("Resume data unavailable"));
        }, Qt::QueuedConnection);
        return;
    }

    env->CallVoidMethod(m_webViewObject, m_resumeDownloadMethod, static_cast<jlong>(downloadId));
    if (clearJniExceptionIfAny(env)) {
        QMetaObject::invokeMethod(q_ptr, [this, downloadId]() {
            onDownloadFinished(downloadId, false, QStringLiteral("Download could not resume"));
        }, Qt::QueuedConnection);
    }
}

void AndroidWebViewPrivate::findTextImpl(const QString &text, int flags)
{
    QMutexLocker locker(&m_jniMutex);

    if (!m_jniInitialized) {
        return;
    }

    QJniEnvironment env;
    if (!env.isValid() || !m_webViewObject || !m_findTextMethod) {
        return;
    }

    jstring jText = env->NewStringUTF(text.toUtf8().constData());
    env->CallVoidMethod(m_webViewObject, m_findTextMethod, jText, static_cast<jint>(flags));
    env->DeleteLocalRef(jText);
    clearJniExceptionIfAny(env);
}

void AndroidWebViewPrivate::stopFindImpl()
{
    callSimpleVoidMethod(m_stopFindMethod);
}

bool AndroidWebViewPrivate::findSupportedImpl() const
{
    return MobileWebViewCapabilities::isFindSupported();
}

bool AndroidWebViewPrivate::hasNativeFindPanelImpl() const
{
    return MobileWebViewCapabilities::hasNativeFindPanel();
}

bool AndroidWebViewPrivate::inPageMediaPlaybackSupportedImpl() const
{
    return MobileWebViewCapabilities::isInPageMediaPlaybackSupported();
}

bool AndroidWebViewPrivate::pdfViewerSupportedImpl() const
{
    return MobileWebViewCapabilities::isPdfViewerSupported();
}

void AndroidWebViewPrivate::captureSnapshotImpl(quint64 requestId)
{
    QMutexLocker locker(&m_jniMutex);

    QPointer<MobileWebViewBackend> guard(q_ptr);

    if (!m_jniInitialized || !m_webViewObject || !m_captureSnapshotForFreezeMethod) {
        QMetaObject::invokeMethod(q_ptr, [guard, this, requestId]() {
            if (!guard) {
                return;
            }
            notifySnapshotReady(requestId, QImage());
        }, Qt::QueuedConnection);
        return;
    }

    QJniEnvironment env;
    if (!env.isValid()) {
        QMetaObject::invokeMethod(q_ptr, [guard, this, requestId]() {
            if (!guard) {
                return;
            }
            notifySnapshotReady(requestId, QImage());
        }, Qt::QueuedConnection);
        return;
    }

    env->CallVoidMethod(m_webViewObject, m_captureSnapshotForFreezeMethod, static_cast<jlong>(requestId));
    clearJniExceptionIfAny(env);
}

void AndroidWebViewPrivate::onFindResultChanged(int activeMatchIndex, int matchCount)
{
    emit q_ptr->findTextResult(activeMatchIndex, matchCount);
}

void AndroidWebViewPrivate::onClearCompleted(quint64 requestId)
{
    completeClearRequest(requestId);
}

// Callback handlers
void AndroidWebViewPrivate::onWebMessageReceived(const QString &message, const QString &origin, bool isMainFrame)
{
    // Spelled as in url: WebView names the hosts of other alphabets in ASCII.
    const QString sender = extractOrigin(QUrl(origin));
    if (!sender.isEmpty()) {
        onPageMessage(message, sender, isMainFrame);
    }
}

void AndroidWebViewPrivate::onLinkLongPressedPx(const QUrl &linkUrl, const QUrl &imageUrl,
                                                QPointF posPx)
{
    // Physical WebView px → logical (view matches item geometry; ÷ dpr).
    qreal dpr = 1.0;
    if (QQuickWindow *win = q_ptr->window())
        dpr = win->devicePixelRatio();
    if (dpr <= 0)
        dpr = 1.0;
    emitLinkLongPressed(linkUrl, imageUrl, posPx / dpr);
}

void AndroidWebViewPrivate::onNavigationStarted(const QString &url)
{
    // Update origins before user scripts / QWebChannel handshake on the next pass.
    if (!url.isEmpty()) {
        updateUrlState(QUrl(url));
    }
    setLoading(true);
    setLoaded(false);
    setLoadProgress(0);
    setFavicon(QString());
}

void AndroidWebViewPrivate::onNavigationFinished()
{
    setLoading(false);
    setLoaded(true);
    setLoadProgress(100);
}

void AndroidWebViewPrivate::onPageOnShow(jlong load, const QString &url)
{
    if (load < m_awaitedLoad) {
        return; // The host's last load is still on its way to WebView.
    }
    if (url.isEmpty() || url == QLatin1String("about:blank")) {
        // WebView has no name for a page of loadHtml(), and is not asked about a file that was refused.
        loadOpenedNothing();
    } else {
        updateUrlState(QUrl(url));
    }
}

void AndroidWebViewPrivate::onNavigationFailed()
{
    setLoading(false);
    setLoaded(false);
}

void AndroidWebViewPrivate::onTitleChanged(const QString &title)
{
    setTitle(title);
}

void AndroidWebViewPrivate::onNavigationStateChanged(bool canGoBack, bool canGoForward)
{
    setCanGoBack(canGoBack);
    setCanGoForward(canGoForward);
}

void AndroidWebViewPrivate::onHistoryChanged(const QVariantList &historyItems, int currentHistoryIndex)
{
    setHistoryState(historyItems, currentHistoryIndex);
}

void AndroidWebViewPrivate::onNewWindowRequested(const QString &url, bool userInitiated)
{
    q_ptr->emitNewWindowRequested(QUrl(url), userInitiated);
}

void AndroidWebViewPrivate::onJavaScriptResult(const QString &result, const QString &error)
{
    QVariant qResult;
    if (error.isEmpty()) {
        // Android's evaluateJavascript JSON-encodes every result; decode it so the
        // javaScriptResult signal carries the same value types as the Apple backend.
        qResult = decodeAndroidEvaluateJsResult(result);
    }
    emit q_ptr->javaScriptResult(qResult, error);
}

void AndroidWebViewPrivate::onLoadProgressChanged(int progress)
{
    setLoadProgress(progress);
}

void AndroidWebViewPrivate::onFaviconReceived(const QString &faviconUrl)
{
    setFavicon(faviconUrl);
}

void AndroidWebViewPrivate::terminateRendererImpl()
{
    callSimpleVoidMethod(m_terminateRendererMethod);
}

void AndroidWebViewPrivate::restoreStateImpl(const QByteArray &state)
{
    QMutexLocker locker(&m_jniMutex);
    if (!m_jniInitialized) {
        return;
    }

    QJniEnvironment env;
    if (!env.isValid() || !m_webViewObject || !m_restoreStateMethod) {
        return;
    }

    jbyteArray jState = env->NewByteArray(state.size());
    if (!jState) {
        clearJniExceptionIfAny(env);
        return;
    }
    env->SetByteArrayRegion(jState, 0, state.size(),
                            reinterpret_cast<const jbyte *>(state.constData()));
    jstring jFallbackUrl = env->NewStringUTF(m_url.toString().toUtf8().constData());
    env->CallVoidMethod(m_webViewObject, m_restoreStateMethod, jState, jFallbackUrl);
    env->DeleteLocalRef(jState);
    env->DeleteLocalRef(jFallbackUrl);

    clearJniExceptionIfAny(env);
}

// =============================================================================
// Factory function for Android
// =============================================================================

MobileWebViewBackendPrivate *createPlatformBackend(MobileWebViewBackend *q)
{
    return new AndroidWebViewPrivate(q);
}

// =============================================================================
// JNI callback implementations
// =============================================================================

namespace {

// Inbound JNI marshalling helpers.
//
// Threading contract: every nativeOn* entry point runs on a JNI (Java) thread.
// All JNIEnv/jstring access must happen there, BEFORE the queued hop to the Qt
// thread; the hop lambda may only capture already-converted values by value.

QString toQString(JNIEnv *env, jstring value)
{
    if (!value) {
        return {};
    }
    const char *chars = env->GetStringUTFChars(value, nullptr);
    QString out = QString::fromUtf8(chars);
    env->ReleaseStringUTFChars(value, chars);
    return out;
}

// Guard the native pointer, cast it, and queue `fn(backend)` onto the Qt
// thread (context object = the backend's public QObject, so the invocation is
// dropped if it is destroyed before delivery).
template <typename Fn>
void dispatchToBackend(jlong nativePtr, Fn &&fn)
{
    if (nativePtr == 0) {
        return;
    }
    auto *backend = reinterpret_cast<AndroidWebViewPrivate *>(nativePtr);
    QMetaObject::invokeMethod(backend->q_ptr,
                              [backend, fn = std::forward<Fn>(fn)]() { fn(backend); },
                              Qt::QueuedConnection);
}

} // namespace

extern "C" {

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnWebMessageReceived(JNIEnv *env, jobject,
                                                         jlong nativePtr, jstring message,
                                                         jstring origin, jboolean isMainFrame)
{
    const QString qMessage = toQString(env, message);
    const QString qOrigin = toQString(env, origin);
    const bool mainFrame = isMainFrame == JNI_TRUE;
    dispatchToBackend(nativePtr, [qMessage, qOrigin, mainFrame](AndroidWebViewPrivate *backend) {
        backend->onWebMessageReceived(qMessage, qOrigin, mainFrame);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnNavigationStarted(JNIEnv *env, jobject,
                                                               jlong nativePtr, jstring url)
{
    const QString qUrl = toQString(env, url);
    dispatchToBackend(nativePtr, [qUrl](AndroidWebViewPrivate *backend) {
        backend->onNavigationStarted(qUrl);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnNavigationFinished(JNIEnv *, jobject, jlong nativePtr)
{
    dispatchToBackend(nativePtr, [](AndroidWebViewPrivate *backend) {
        backend->onNavigationFinished();
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnPageOnShow(JNIEnv *env, jobject, jlong nativePtr,
                                                        jlong load, jstring url)
{
    const QString qUrl = toQString(env, url);
    dispatchToBackend(nativePtr, [load, qUrl](AndroidWebViewPrivate *backend) {
        backend->onPageOnShow(load, qUrl);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnNavigationFailed(JNIEnv *, jobject, jlong nativePtr)
{
    dispatchToBackend(nativePtr, [](AndroidWebViewPrivate *backend) {
        backend->onNavigationFailed();
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnJavaScriptResult(JNIEnv *env, jobject,
                                                      jlong nativePtr, jstring result, jstring error)
{
    const QString qResult = toQString(env, result);
    const QString qError = toQString(env, error);
    dispatchToBackend(nativePtr, [qResult, qError](AndroidWebViewPrivate *backend) {
        backend->onJavaScriptResult(qResult, qError);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnTitleChanged(JNIEnv *env, jobject,
                                                          jlong nativePtr, jstring title)
{
    const QString qTitle = toQString(env, title);
    dispatchToBackend(nativePtr, [qTitle](AndroidWebViewPrivate *backend) {
        backend->onTitleChanged(qTitle);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnNavigationStateChanged(JNIEnv *, jobject,
                                                                    jlong nativePtr, jboolean canGoBack,
                                                                    jboolean canGoForward)
{
    const bool back = canGoBack == JNI_TRUE;
    const bool forward = canGoForward == JNI_TRUE;
    dispatchToBackend(nativePtr, [back, forward](AndroidWebViewPrivate *backend) {
        backend->onNavigationStateChanged(back, forward);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnBackRequested(JNIEnv *, jobject, jlong nativePtr,
                                                           jboolean pressed)
{
    const QEvent::Type type = (pressed == JNI_TRUE) ? QEvent::KeyPress : QEvent::KeyRelease;
    dispatchToBackend(nativePtr, [type](AndroidWebViewPrivate *backend) {
        QQuickWindow *win = backend->q_ptr->window();
        if (!win) return;
        QCoreApplication::postEvent(win, new QKeyEvent(type, Qt::Key_Back, Qt::NoModifier));
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnHistoryChanged(JNIEnv *env, jobject,
                                                            jlong nativePtr, jobjectArray urls,
                                                            jobjectArray titles, jint currentHistoryIndex)
{
    QVariantList historyItems;

    const jsize urlCount = urls ? env->GetArrayLength(urls) : 0;
    const jsize titleCount = titles ? env->GetArrayLength(titles) : 0;
    historyItems.reserve(urlCount);

    for (jsize i = 0; i < urlCount; ++i) {
        auto *urlString = static_cast<jstring>(env->GetObjectArrayElement(urls, i));
        auto *titleString = i < titleCount ? static_cast<jstring>(env->GetObjectArrayElement(titles, i)) : nullptr;

        QVariantMap item;
        item.insert(QStringLiteral("url"), toQString(env, urlString));
        item.insert(QStringLiteral("title"), toQString(env, titleString));
        historyItems.append(item);

        if (urlString) {
            env->DeleteLocalRef(urlString);
        }
        if (titleString) {
            env->DeleteLocalRef(titleString);
        }
    }

    const int index = static_cast<int>(currentHistoryIndex);
    dispatchToBackend(nativePtr, [historyItems, index](AndroidWebViewPrivate *backend) {
        backend->onHistoryChanged(historyItems, index);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnNewWindowRequested(JNIEnv *env, jobject,
                                                                jlong nativePtr, jstring url,
                                                                jboolean userInitiated)
{
    const QString qUrl = toQString(env, url);
    const bool user = userInitiated == JNI_TRUE;
    dispatchToBackend(nativePtr, [qUrl, user](AndroidWebViewPrivate *backend) {
        backend->onNewWindowRequested(qUrl, user);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnLoadProgressChanged(JNIEnv *, jobject,
                                                                  jlong nativePtr, jint progress)
{
    const int qProgress = static_cast<int>(progress);
    dispatchToBackend(nativePtr, [qProgress](AndroidWebViewPrivate *backend) {
        backend->onLoadProgressChanged(qProgress);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnFaviconReceived(JNIEnv *env, jobject,
                                                              jlong nativePtr, jstring faviconUrl)
{
    const QString qUrl = toQString(env, faviconUrl);
    dispatchToBackend(nativePtr, [qUrl](AndroidWebViewPrivate *backend) {
        backend->onFaviconReceived(qUrl);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnFindResultChanged(JNIEnv *, jobject,
                                                                jlong nativePtr,
                                                                jint activeMatchIndex,
                                                                jint matchCount)
{
    const int active = static_cast<int>(activeMatchIndex);
    const int count = static_cast<int>(matchCount);
    dispatchToBackend(nativePtr, [active, count](AndroidWebViewPrivate *backend) {
        backend->onFindResultChanged(active, count);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnFreezeSnapshotReady(JNIEnv *env, jobject,
                                                                 jlong nativePtr,
                                                                 jlong requestId,
                                                                 jint width,
                                                                 jint height,
                                                                 jbyteArray jdata)
{
    // Copy the pixel buffer on the JNI thread; the QImage is built on the Qt thread.
    QByteArray pixels;
    if (jdata && width > 0 && height > 0) {
        const jsize len = env->GetArrayLength(jdata);
        const jsize expected = static_cast<jsize>(width) * static_cast<jsize>(height) * 4;
        if (len == expected) {
            jbyte *bytes = env->GetByteArrayElements(jdata, nullptr);
            if (bytes) {
                pixels = QByteArray(reinterpret_cast<const char *>(bytes), len);
                env->ReleaseByteArrayElements(jdata, bytes, JNI_ABORT);
            }
        }
    }

    const quint64 rid = static_cast<quint64>(requestId);
    const int w = static_cast<int>(width);
    const int h = static_cast<int>(height);

    dispatchToBackend(nativePtr, [rid, w, h, pixels](AndroidWebViewPrivate *backend) {
        QImage img;
        if (!pixels.isEmpty() && w > 0 && h > 0) {
            img = QImage(reinterpret_cast<const uchar *>(pixels.constData()),
                         w, h, w * 4, QImage::Format_RGBA8888)
                      .copy();
        }
        backend->notifySnapshotReady(rid, img);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnClearHttpCacheCompleted(JNIEnv *, jobject,
                                                                      jlong nativePtr,
                                                                      jlong requestId)
{
    const quint64 rid = static_cast<quint64>(requestId);
    dispatchToBackend(nativePtr, [rid](AndroidWebViewPrivate *backend) {
        backend->onClearCompleted(rid);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnDeleteAllCookiesCompleted(JNIEnv *, jobject,
                                                                        jlong nativePtr,
                                                                        jlong requestId)
{
    const quint64 rid = static_cast<quint64>(requestId);
    dispatchToBackend(nativePtr, [rid](AndroidWebViewPrivate *backend) {
        backend->onClearCompleted(rid);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnClearDomStorageCompleted(JNIEnv *, jobject,
                                                                       jlong nativePtr,
                                                                       jlong requestId)
{
    const quint64 rid = static_cast<quint64>(requestId);
    dispatchToBackend(nativePtr, [rid](AndroidWebViewPrivate *backend) {
        backend->onClearCompleted(rid);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnClearSiteDataCompleted(JNIEnv *, jobject,
                                                                    jlong nativePtr,
                                                                    jlong requestId)
{
    const quint64 rid = static_cast<quint64>(requestId);
    dispatchToBackend(nativePtr, [rid](AndroidWebViewPrivate *backend) {
        backend->onClearCompleted(rid);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnDownloadDetected(JNIEnv *env, jobject,
        jlong nativePtr, jstring url, jstring contentDisposition, jstring mimeType,
        jlong contentLength, jstring /*userAgent*/, jstring token)
{
    const QString qUrl = toQString(env, url);
    const QString qDisposition = toQString(env, contentDisposition);
    const QString qMime = toQString(env, mimeType);
    const QString qToken = toQString(env, token);
    const qint64 total = contentLength > 0 ? static_cast<qint64>(contentLength) : -1;

    dispatchToBackend(nativePtr,
                      [qUrl, qDisposition, qMime, total, qToken](AndroidWebViewPrivate *backend) {
        backend->onDownloadDetected(QUrl(qUrl), QString(), qDisposition, qMime, total, qToken);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnDownloadProgress(JNIEnv *, jobject,
        jlong nativePtr, jlong downloadId, jlong receivedBytes, jlong totalBytes)
{
    const quint64 id = static_cast<quint64>(downloadId);
    const qint64 received = static_cast<qint64>(receivedBytes);
    const qint64 total = totalBytes >= 0 ? static_cast<qint64>(totalBytes) : -1;
    dispatchToBackend(nativePtr, [id, received, total](AndroidWebViewPrivate *backend) {
        backend->onDownloadProgress(id, received, total);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnLinkLongPressed(JNIEnv *env, jobject,
        jlong nativePtr, jstring linkUrl, jstring imageUrl, jfloat x, jfloat y)
{
    const QString qLink = toQString(env, linkUrl);
    const QString qImage = toQString(env, imageUrl);
    const QPointF posPx(x, y);
    dispatchToBackend(nativePtr, [qLink, qImage, posPx](AndroidWebViewPrivate *backend) {
        backend->onLinkLongPressedPx(QUrl(qLink), QUrl(qImage), posPx);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnDownloadFinished(JNIEnv *env, jobject,
        jlong nativePtr, jlong downloadId, jboolean ok, jstring error)
{
    const QString qError = toQString(env, error);
    const quint64 id = static_cast<quint64>(downloadId);
    const bool success = ok == JNI_TRUE;
    dispatchToBackend(nativePtr, [id, success, qError](AndroidWebViewPrivate *backend) {
        backend->onDownloadFinished(id, success, qError);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnRenderProcessGone(JNIEnv *, jobject,
        jlong nativePtr, jboolean crashed, jboolean willRevive)
{
    const bool didCrash = crashed == JNI_TRUE;
    const bool revives = willRevive == JNI_TRUE;
    dispatchToBackend(nativePtr, [didCrash, revives](AndroidWebViewPrivate *backend) {
        backend->notifyRenderProcessGone(didCrash, revives);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnMediaPlaybackChanged(JNIEnv *, jobject,
        jlong nativePtr, jboolean playing)
{
    const bool isPlaying = playing == JNI_TRUE;
    dispatchToBackend(nativePtr, [isPlaying](AndroidWebViewPrivate *backend) {
        backend->setPlayingAudio(isPlaying);
    });
}

JNIEXPORT void JNICALL
Java_org_mobilewebview_MobileWebView_nativeOnStateSaved(JNIEnv *env, jobject,
        jlong nativePtr, jbyteArray state)
{
    QByteArray bytes;
    if (state) {
        const jsize len = env->GetArrayLength(state);
        bytes.resize(len);
        env->GetByteArrayRegion(state, 0, len, reinterpret_cast<jbyte *>(bytes.data()));
    }
    dispatchToBackend(nativePtr, [bytes](AndroidWebViewPrivate *backend) {
        backend->setSavedState(bytes);
    });
}

} // extern "C"

#endif // Q_OS_ANDROID
