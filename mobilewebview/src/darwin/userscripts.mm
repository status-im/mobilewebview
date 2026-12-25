#include "MobileWebView/mobilewebviewbackend.h"

#if defined(Q_OS_MACOS) || defined(Q_OS_IOS)

#include "userscripts.h"
#include "../common/bridgemessage.h"
#include "../common/inlinedownloadmessage.h"
#include "../common/origin_utils.h"
#include "../common/pagescripts.h"
#include "origin_utils.h"
#include "dispatch_utils.h"

#import <WebKit/WebKit.h>
#import <dispatch/dispatch.h>

#include <QDebug>

#pragma mark - WorldContext Implementations

// PageWorldContext - Executes all scripts and handlers in the default page world
// Compatible with all macOS/iOS versions (no WKContentWorld API required)
class PageWorldContext : public WorldContext
{
public:
    void addMessageHandler(WKUserContentController *ucc,
                          id<WKScriptMessageHandler> handler,
                          NSString *name) override
    {
        [ucc addScriptMessageHandler:handler name:name];
    }

    void removeMessageHandler(WKUserContentController *ucc,
                              NSString *name) override
    {
        [ucc removeScriptMessageHandlerForName:name];
    }

    void evaluateScript(WKWebView *webView,
                       NSString *script,
                       void (^completionHandler)(id, NSError *)) override
    {
        runOnMainThread(^{
            [webView evaluateJavaScript:script completionHandler:completionHandler];
        });
    }

    WKUserScript *createUserScript(NSString *source,
                                   BOOL forMainFrameOnly,
                                   BOOL forcePageWorld = NO) override
    {
        // PageWorldContext always creates scripts in page world, so forcePageWorld is ignored
        return [[WKUserScript alloc]
            initWithSource:source
            injectionTime:WKUserScriptInjectionTimeAtDocumentStart
            forMainFrameOnly:forMainFrameOnly];
    }

    void deliverMessage(WKWebView *webView,
                       const QString &json,
                       const QString &bridgeNamespace,
                       void (^completionHandler)(id, NSError *)) override
    {
        // Inline deliver_direct.js - delivers message directly to __deliverMessage in page world
        static const char* kDeliverScript =
            "(function(ns, msg) {"
            "  var t = window[ns] && window[ns].__deliverMessage;"
            "  if (typeof t === 'function') {"
            "    try { t(msg); return 'ok'; }"
            "    catch (e) { console.error('[QtBridge] __deliverMessage error:', e); return 'error: ' + e.message; }"
            "  } else {"
            "    console.warn('[QtBridge] No __deliverMessage function');"
            "    return 'no_transport';"
            "  }"
            "})('%1', '%2');";

        QString script = QString::fromLatin1(kDeliverScript).arg(bridgeNamespace, escapeJsonForJs(json));
        evaluateScript(webView, script.toNSString(), completionHandler);
    }

    bool isIsolated() const override { return false; }
};

// IsolatedWorldContext - Executes scripts and handlers in an isolated WKContentWorld
// Requires macOS 11.0+ or iOS 14.0+ for WKContentWorld API
class API_AVAILABLE(macos(11.0), ios(14.0)) IsolatedWorldContext : public WorldContext
{
    WKContentWorld *m_world;

public:
    IsolatedWorldContext()
    {
        // worldWithName: returns an autoreleased instance; retain it so the world
        // outlives the current autorelease pool (the bridge may be installed in a
        // later event-loop turn, e.g. via Qt.callLater), otherwise it dangles and
        // removeScriptMessageHandlerForName:contentWorld: crashes on a freed object.
        m_world = [[WKContentWorld worldWithName:@"MobileWebViewBridge"] retain];
    }

    ~IsolatedWorldContext() override
    {
        [m_world release];
        m_world = nil;
    }

    void addMessageHandler(WKUserContentController *ucc,
                          id<WKScriptMessageHandler> handler,
                          NSString *name) override
    {
        [ucc addScriptMessageHandler:handler contentWorld:m_world name:name];
    }

    void removeMessageHandler(WKUserContentController *ucc,
                              NSString *name) override
    {
        [ucc removeScriptMessageHandlerForName:name contentWorld:m_world];
    }

    void evaluateScript(WKWebView *webView,
                       NSString *script,
                       void (^completionHandler)(id, NSError *)) override
    {
        runOnMainThread(^{
            [webView evaluateJavaScript:script
                                inFrame:nil
                         inContentWorld:m_world
                      completionHandler:completionHandler];
        });
    }

    WKUserScript *createUserScript(NSString *source,
                                   BOOL forMainFrameOnly,
                                   BOOL forcePageWorld = NO) override
    {
        if (forcePageWorld) {
            // Caller explicitly wants page world, even though we're isolated context
            return [[WKUserScript alloc]
                initWithSource:source
                injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                forMainFrameOnly:forMainFrameOnly];
        }

        // Default: use isolated world
        return [[WKUserScript alloc]
            initWithSource:source
            injectionTime:WKUserScriptInjectionTimeAtDocumentStart
            forMainFrameOnly:forMainFrameOnly
            inContentWorld:m_world];
    }

    void deliverMessage(WKWebView *webView,
                       const QString &json,
                       const QString &bridgeNamespace,
                       void (^completionHandler)(id, NSError *)) override
    {
        const QString script = pushMessageScript(json);
        evaluateScript(webView, script.toNSString(), completionHandler);
    }

    bool isIsolated() const override { return true; }
};

// Factory function to create appropriate WorldContext based on OS availability
static std::unique_ptr<WorldContext> createWorldContext()
{
    if (@available(macOS 11.0, iOS 14.0, *)) {
        return std::make_unique<IsolatedWorldContext>();
    }
    return std::make_unique<PageWorldContext>();
}

#pragma mark - QtBridgeHandler Implementation

@implementation QtBridgeHandler

- (void)userContentController:(WKUserContentController *)userContentController
      didReceiveScriptMessage:(WKScriptMessage *)message
{
    if (!self.owner) {
        NSLog(@"[QtBridgeHandler] Warning: owner is nil, ignoring message");
        return;
    }

    // Only accept messages from main frame
    if (!message.frameInfo || !message.frameInfo.isMainFrame) {
        NSLog(@"[QtBridgeHandler] Security: Ignoring message from non-main frame");
        return;
    }

    // Extract origin from native frameInfo (not from JS payload)
    NSString *origin = extractOriginFromFrameInfo(message.frameInfo);
    QString qOrigin = QString::fromNSString(origin);

    // Validate origin against allowlist (convert NSSet to QStringList for Qt validation)
    QStringList allowedOriginsList;
    for (NSString *allowed in self.allowedOrigins) {
        allowedOriginsList.append(QString::fromNSString(allowed));
    }

    if (!isOriginAllowed(qOrigin, allowedOriginsList)) {
        NSLog(@"[QtBridgeHandler] Security: Rejecting message from disallowed origin: %@", origin);
        return;
    }

    // Extract message body
    NSString *body = nil;
    if ([message.body isKindOfClass:[NSString class]]) {
        body = (NSString *)message.body;
    } else {
        body = [NSString stringWithFormat:@"%@", message.body];
    }

    // Forward to Qt on the main queue for thread safety
    MobileWebViewBackend *backend = self.owner;
    QString qBody = QString::fromNSString(body);
    // The page world, used without WKContentWorld, sends the body alone.
    if (const auto message = parseBridgeMessage(qBody)) {
        qBody = message->body;
    }

    runOnMainThread(^{
        if (!backend)
            return;
        // Inline Download envelopes bypass WebChannel entirely.
        if (MobileWebView::tryHandleInlineDownloadMessage(backend, qBody))
            return;
        emit backend->webMessageReceived(qBody, qOrigin, true);
    });
}

@end

#pragma mark - UserScriptsManager Implementation

UserScriptsManager::UserScriptsManager(WKWebView *webView, MobileWebViewBackend *owner)
    : m_webView(webView)
    , m_owner(owner)
{
    // Create bridge handler
    m_bridgeHandler = [[QtBridgeHandler alloc] init];
    m_bridgeHandler.owner = owner;
    
    // Create appropriate WorldContext based on OS availability
    m_worldContext = createWorldContext();
}

UserScriptsManager::~UserScriptsManager()
{
    if (m_webView && m_bridgeInstalled) {
        WKUserContentController *ucc = m_webView.configuration.userContentController;
        
        // WKUserContentController only has removeAllUserScripts (no removeUserScript), safe to remove all when destroying
        [ucc removeAllUserScripts];
        
        // Clean up message handler
        m_worldContext->removeMessageHandler(ucc, @"qtbridge");
    }

    if (m_bridgeHandler) {
        m_bridgeHandler.owner = nullptr;
        [m_bridgeHandler release];
        m_bridgeHandler = nil;
    }
}

bool UserScriptsManager::installMessageBridge(const QString &ns,
                                               const QStringList &allowedOrigins,
                                               const QString &invokeKey,
                                               const QString &webChannelScriptPath,
                                               const QList<UserScriptInfo> &userScripts)
{
    if (!m_webView) {
        qWarning() << "[UserScriptsManager] Cannot install bridge: webView is null";
        return false;
    }

    // Store bridge parameters and convert allowedOrigins to NSSet for the handler
    m_bridgeNs = ns;
    m_invokeKey = invokeKey;
    m_allowedOrigins = allowedOrigins;
    NSMutableSet<NSString *> *nsAllowedOrigins = [NSMutableSet set];
    for (const QString &origin : allowedOrigins) {
        [nsAllowedOrigins addObject:origin.toNSString()];
    }
    m_bridgeHandler.allowedOrigins = nsAllowedOrigins;

    WKUserContentController *ucc = m_webView.configuration.userContentController;

    // Remove all previously injected scripts (WKUserContentController only has removeAllUserScripts)
    [ucc removeAllUserScripts];
    
    // Remove existing and register new message handler
    m_worldContext->removeMessageHandler(ucc, @"qtbridge");
    m_worldContext->addMessageHandler(ucc, m_bridgeHandler, @"qtbridge");

    const QList<PageScript> scripts = pageScripts(ns, invokeKey, webChannelScriptPath, userScripts);
    if (scripts.isEmpty()) {
        return false;
    }
    for (const PageScript &script : scripts) {
        if (!script.bridgeWorld || m_worldContext->isIsolated()) {
            injectScript(script.source, script.mainFrameOnly, script.bridgeWorld);
        }
    }

    m_bridgeInstalled = true;
    return true;
}

void UserScriptsManager::postMessageToJavaScript(const QString &json)
{
    if (!m_webView || !m_bridgeInstalled) {
        qWarning() << "[UserScriptsManager] Cannot post message: bridge not installed";
        return;
    }

    // Delegate to WorldContext - it knows how to deliver messages in its world
    m_worldContext->deliverMessage(m_webView, json, m_bridgeNs, ^(id result, NSError *error) {
        if (error) {
            qWarning() << "[UserScriptsManager] postMessageToJavaScript error:"
                       << QString::fromNSString(error.localizedDescription);
        }
    });
}

void UserScriptsManager::evaluateJavaScript(const QString &script, void (^completionHandler)(id, NSError *))
{
    if (!m_webView) {
        if (completionHandler) {
            NSError *error = [NSError errorWithDomain:@"UserScriptsManager"
                                                 code:-1
                                             userInfo:@{NSLocalizedDescriptionKey: @"WebView is null"}];
            completionHandler(nil, error);
        }
        return;
    }

    m_worldContext->evaluateScript(m_webView, script.toNSString(), completionHandler);
}

void UserScriptsManager::removeAllUserScripts()
{
    if (!m_webView) {
        return;
    }

    WKUserContentController *ucc = m_webView.configuration.userContentController;
    [ucc removeAllUserScripts];
}

void UserScriptsManager::updateAllowedOrigins(const QStringList &allowedOrigins)
{
    m_allowedOrigins = allowedOrigins;
    
    if (m_bridgeHandler) {
        NSMutableSet<NSString *> *nsAllowedOrigins = [NSMutableSet set];
        for (const QString &origin : allowedOrigins) {
            [nsAllowedOrigins addObject:origin.toNSString()];
        }
        m_bridgeHandler.allowedOrigins = nsAllowedOrigins;
    }
}

void UserScriptsManager::injectScript(const QString &source, bool forMainFrameOnly, bool inIsolatedWorld)
{
    if (!m_webView || source.isEmpty()) {
        return;
    }

    NSString *nsSource = source.toNSString();
    WKUserContentController *ucc = m_webView.configuration.userContentController;
    
    // Let WorldContext decide: use isolated world if requested and available, otherwise page world
    BOOL forcePageWorld = !inIsolatedWorld;  // If not requesting isolated, force page world
    WKUserScript *userScript = m_worldContext->createUserScript(nsSource,
                                                                 forMainFrameOnly ? YES : NO,
                                                                 forcePageWorld);
    
    [ucc addUserScript:userScript];
    [userScript release];
}

#endif // Q_OS_MACOS || Q_OS_IOS
