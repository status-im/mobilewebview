#include "webview2runtime.h"

#include "webview2support.h"

#include "MobileWebView/mobilewebviewcapabilities.h"

bool MobileWebViewCapabilities::isAvailable()
{
    return !WebView2Runtime::version().isEmpty();
}

bool MobileWebViewCapabilities::isFindSupported()
{
    // The first Runtime with ICoreWebView2Find.
    int order = -1;
    return isAvailable()
        && SUCCEEDED(CompareBrowserVersions(wide(WebView2Runtime::version()), L"139.0.3405.78", &order))
        && order >= 0;
}

bool MobileWebViewCapabilities::hasNativeFindPanel()
{
    return false;
}

bool MobileWebViewCapabilities::isClearSiteDataSupported()
{
    return isAvailable();
}

bool MobileWebViewCapabilities::isInPageMediaPlaybackSupported()
{
    return isAvailable();
}

bool MobileWebViewCapabilities::isPdfViewerSupported()
{
    return isAvailable();
}

bool MobileWebViewCapabilities::isPlayingAudioSupported()
{
    return isAvailable();
}

bool MobileWebViewCapabilities::isStateRestoreSupported()
{
    return false;
}

bool MobileWebViewCapabilities::isTerminateRendererSupported()
{
    return false;
}
