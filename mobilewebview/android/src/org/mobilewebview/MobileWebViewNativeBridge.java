package org.mobilewebview;

import android.webkit.JavascriptInterface;

/**
 * NativeBridge.postMessage() of the pages for a WebView without message listeners. Nothing tells
 * who speaks here: a message goes under the origin of the page that onPageStarted() named last.
 */
final class MobileWebViewNativeBridge {
    static final String NAME = "NativeBridge";

    private final NativeBridgeHost mHost;

    MobileWebViewNativeBridge(NativeBridgeHost host) {
        mHost = host;
    }

    @JavascriptInterface
    public void postMessage(String message) {
        if (mHost.nativePtr() == 0 || message == null
                || MediaPlaybackTracker.forwardReport(message, mHost)) {
            return;
        }

        // Runs on the JavaBridge thread, so the origin comes from navigation tracking,
        // never from the WebView. No origin yet means the message is dropped.
        final String origin = mHost.currentMainFrameOrigin();
        if (!origin.isEmpty()) {
            mHost.onWebMessage(message, origin, false);
        }
    }
}
