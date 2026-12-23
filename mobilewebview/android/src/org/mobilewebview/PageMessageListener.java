package org.mobilewebview;

import android.net.Uri;
import android.util.Log;
import android.webkit.WebView;

import androidx.webkit.JavaScriptReplyProxy;
import androidx.webkit.WebMessageCompat;
import androidx.webkit.WebViewCompat;
import androidx.webkit.WebViewFeature;

import java.util.Collections;

/**
 * Hears NativeBridge.postMessage() of the pages. The browser tells the origin and the frame of
 * every message, so a page may speak before onPageStarted() has named it.
 */
final class PageMessageListener implements WebViewCompat.WebMessageListener {
    private static final String TAG = "MobileWebView";

    private final NativeBridgeHost mHost;

    PageMessageListener(NativeBridgeHost host) {
        mHost = host;
    }

    /** Returns false when the WebView cannot do this (before version 83). */
    static boolean install(WebView webView, NativeBridgeHost host) {
        try {
            if (!WebViewFeature.isFeatureSupported(WebViewFeature.WEB_MESSAGE_LISTENER)) {
                return false;
            }
            WebViewCompat.addWebMessageListener(webView, MobileWebViewNativeBridge.NAME,
                    Collections.singleton("*"), new PageMessageListener(host));
            return true;
        } catch (RuntimeException e) {
            Log.w(TAG, "addWebMessageListener failed", e);
            return false;
        }
    }

    @Override
    public void onPostMessage(WebView view, WebMessageCompat message, Uri sourceOrigin,
                              boolean isMainFrame, JavaScriptReplyProxy replyProxy) {
        // A page can send an ArrayBuffer too, and getData() throws on it.
        if (mHost.nativePtr() == 0 || message.getType() != WebMessageCompat.TYPE_STRING) {
            return;
        }
        final String text = message.getData();
        if (text == null || MediaPlaybackTracker.forwardReport(text, mHost) || !isMainFrame) {
            return;
        }
        mHost.onWebMessage(text, sourceOrigin.toString(), true);
    }
}
