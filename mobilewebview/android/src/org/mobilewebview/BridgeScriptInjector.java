package org.mobilewebview;

import android.util.Log;
import android.webkit.WebView;

import androidx.webkit.ScriptHandler;
import androidx.webkit.WebViewCompat;
import androidx.webkit.WebViewFeature;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;

/**
 * Runs the scripts of the bridge and of the host in every page: together with the page where the
 * WebView can, otherwise as soon as the page has begun.
 */
final class BridgeScriptInjector {
    private static final String TAG = "MobileWebView";

    /** Runs last, so a page that has it has all the scripts. */
    private static final String MARK_LOADED_JS =
        "(function(){try{window.__SQ_USER_SCRIPTS_LOADED__=true;}catch(e){}})();";

    /** A page without its root element has yet to run the scripts that start with it. */
    private static final String IS_MISSING_JS =
        "(function(){return !!document.documentElement&&!window.__SQ_USER_SCRIPTS_LOADED__;})();";

    private final BridgeInjectorHost mHost;
    private final List<ScriptHandler> mDocumentStartScripts = new ArrayList<>();
    private boolean mScriptsStartWithThePage = false;
    /** For a page that has begun already. Put together in advance: such a page does not wait. */
    private List<String> mLateScripts = Collections.emptyList();

    BridgeScriptInjector(BridgeInjectorHost host) {
        mHost = host;
    }

    void injectOnce(ScriptInjectionPhase phase) {
        switch (phase) {
            case ON_PAGE_STARTED:
                if (!mScriptsStartWithThePage) {
                    injectScripts();
                }
                break;
            case ON_PAGE_COMMIT_VISIBLE:
                injectIfMissing();
                break;
            case NONE:
            default:
                break;
        }
    }

    void configureInjectionMode() {
        final BridgeState state = mHost.snapshot();
        if (mHost.webView() == null || !state.bridgeInstalled) {
            return;
        }
        final List<PageScript> scripts = scriptsOf(state);
        mLateScripts = ScriptGuard.later(scripts);
        clearDocumentStartScripts();
        mScriptsStartWithThePage = mHost.hearsPagesFromTheStart()
            && WebViewFeature.isFeatureSupported(WebViewFeature.DOCUMENT_START_SCRIPT)
            && registerDocumentStartScripts(scripts);
        if (!mScriptsStartWithThePage) {
            Log.i(TAG, "No scripts at document start in this WebView; they run once a page has begun");
        }
    }

    void clearDocumentStartScripts() {
        mScriptsStartWithThePage = false;
        for (ScriptHandler script : mDocumentStartScripts) {
            try {
                script.remove();
            } catch (RuntimeException e) {
                Log.w(TAG, "Failed to remove document-start script", e);
            }
        }
        mDocumentStartScripts.clear();
    }

    /**
     * A page may have begun before the scripts were there to start with it. Another one may be on
     * show by the time of the answer; ScriptGuard keeps them out of it.
     */
    private void injectIfMissing() {
        WebView webView = mHost.webView();
        if (webView == null || mLateScripts.isEmpty()) {
            return;
        }
        webView.evaluateJavascript(IS_MISSING_JS, missing -> {
            if ("true".equals(missing)) {
                injectScripts();
            }
        });
    }

    private void injectScripts() {
        WebView webView = mHost.webView();
        if (webView == null) {
            return;
        }
        for (String script : mLateScripts) {
            webView.evaluateJavascript(script, null);
        }
    }

    private static List<PageScript> scriptsOf(BridgeState state) {
        final List<PageScript> scripts = new ArrayList<>();
        // The scripts of the library find out themselves whether they are in a frame.
        for (String source : Arrays.asList(state.bootstrapPageScript, state.bootstrapBridgeScript,
                state.inlineDownloadScript, state.mediaPlaybackScript)) {
            scripts.add(new PageScript(source, true));
        }
        scripts.addAll(state.userScripts);
        scripts.add(new PageScript(MARK_LOADED_JS, true));
        scripts.removeIf(script -> script.source.isEmpty());
        return scripts;
    }

    private boolean registerDocumentStartScripts(List<PageScript> scripts) {
        try {
            for (String script : ScriptGuard.atDocumentStart(scripts)) {
                // For every page: the list of the host is kept by the bridge script and by the C++ side.
                mDocumentStartScripts.add(WebViewCompat.addDocumentStartJavaScript(
                        mHost.webView(), script, Collections.singleton("*")));
            }
            return true;
        } catch (RuntimeException e) {
            Log.w(TAG, "addDocumentStartJavaScript failed", e);
            clearDocumentStartScripts();
            return false;
        }
    }
}
