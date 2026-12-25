package androidx.webkit;

import android.net.Uri;
import android.webkit.WebView;

import java.util.IdentityHashMap;
import java.util.Map;
import java.util.Set;

public final class WebViewCompat {
    public interface WebMessageListener {
        void onPostMessage(WebView view, WebMessageCompat message, Uri sourceOrigin,
                           boolean isMainFrame, JavaScriptReplyProxy replyProxy);
    }

    private static String sLastProfileName;
    private static final Map<WebView, String> sProfilesByView = new IdentityHashMap<>();

    private WebViewCompat() {}

    public static ScriptHandler addDocumentStartJavaScript(
            WebView webView, String script, Set<String> allowedOriginRules) {
        checkRules(allowedOriginRules);
        return webView.addDocumentStartJavaScript(script)::run;
    }

    public static void addWebMessageListener(
            WebView webView, String jsObjectName, Set<String> allowedOriginRules,
            WebMessageListener listener) {
        checkRules(allowedOriginRules);
        webView.addWebMessageListener(jsObjectName, listener);
    }

    /** As the real one does: "*", or a scheme and a host with "*." at most in front of it. */
    private static void checkRules(Set<String> rules) {
        for (String rule : rules) {
            if (!rule.equals("*") && !rule.matches("[a-z][a-z0-9+.-]*://((\\*\\.)?[^*/]+)?")) {
                throw new IllegalArgumentException("allowedOriginRules " + rule + " is invalid");
            }
        }
    }

    public static void setProfile(WebView webView, String profileName) {
        sLastProfileName = profileName;
        if (webView != null) {
            sProfilesByView.put(webView, profileName);
        }
    }

    public static Profile getProfile(WebView webView) {
        if (webView == null) {
            return null;
        }
        String name = sProfilesByView.get(webView);
        if (name == null) {
            return null;
        }
        return ProfileStore.getInstance().getOrCreateProfile(name);
    }

    public static String lastProfileName() {
        return sLastProfileName;
    }

    public static void reset() {
        sLastProfileName = null;
        sProfilesByView.clear();
    }
}
