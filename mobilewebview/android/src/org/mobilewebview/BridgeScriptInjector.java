package org.mobilewebview;

import android.util.Log;
import android.webkit.WebView;

import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.Set;

/**
 * Runs the scripts of the bridge and of the host in every page: together with the page where the
 * WebView can, otherwise as soon as the page has begun.
 */
final class BridgeScriptInjector {
    private static final String TAG = "MobileWebView";

    /** Runs last, so a page that has it has all the scripts. */
    private static final String MARK_LOADED_JS =
        "(function(){try{window.__SQ_USER_SCRIPTS_LOADED__=true;}catch(e){}})();";

    private static final String IS_LOADED_JS =
        "(function(){return !!window.__SQ_USER_SCRIPTS_LOADED__;})();";

    private final BridgeInjectorHost mHost;
    private final List<Object> mDocumentStartScriptHandlers = new ArrayList<>();
    private boolean mScriptsStartWithThePage = false;
    /** The number of the page on show: an answer of the page before it says nothing about it. */
    private int mPage = 0;

    BridgeScriptInjector(BridgeInjectorHost host) {
        mHost = host;
    }

    void onNavigationStarted() {
        ++mPage;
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
        if (mHost.webView() == null || !mHost.snapshot().bridgeInstalled) {
            return;
        }
        clearDocumentStartScripts();
        mScriptsStartWithThePage = mHost.hearsPagesFromTheStart()
            && supportsDocumentStartScript()
            && registerDocumentStartScripts();
        if (!mScriptsStartWithThePage) {
            Log.i(TAG, "No scripts at document start in this WebView; they run once a page has begun");
        }
    }

    void clearDocumentStartScripts() {
        mScriptsStartWithThePage = false;
        for (Object handler : mDocumentStartScriptHandlers) {
            try {
                Method remove = handler.getClass().getMethod("remove");
                remove.invoke(handler);
            } catch (Exception e) {
                Log.w(TAG, "Failed to remove document-start script", e);
            }
        }
        mDocumentStartScriptHandlers.clear();
    }

    /** A page may have begun before the scripts were there to start with it. */
    private void injectIfMissing() {
        WebView webView = mHost.webView();
        if (webView == null || !mHost.snapshot().bridgeInstalled) {
            return;
        }
        final int page = mPage;
        webView.evaluateJavascript(IS_LOADED_JS, loaded -> {
            if (page == mPage && !"true".equals(loaded)) {
                injectScripts();
            }
        });
    }

    private void injectScripts() {
        BridgeState state = mHost.snapshot();
        WebView webView = mHost.webView();
        if (webView == null || !state.bridgeInstalled) {
            return;
        }
        for (String script : libraryScripts(state)) {
            evaluate(webView, script);
        }
        for (UserScript script : state.userScripts) {
            evaluate(webView, script.source);
        }
        evaluate(webView, MARK_LOADED_JS);
    }

    private static void evaluate(WebView webView, String script) {
        if (!script.isEmpty()) {
            webView.evaluateJavascript(script, null);
        }
    }

    private static List<String> libraryScripts(BridgeState state) {
        return Arrays.asList(state.bootstrapPageScript, state.bootstrapBridgeScript,
                state.inlineDownloadScript, state.mediaPlaybackScript);
    }

    private boolean registerDocumentStartScripts() {
        final BridgeState state = mHost.snapshot();
        final List<String> scripts = new ArrayList<>(libraryScripts(state));
        scripts.add(MainFrameOnly.takeNames(state.userScripts.size()));
        for (int i = 0; i < state.userScripts.size(); i++) {
            final UserScript script = state.userScripts.get(i);
            scripts.add(script.runOnSubFrames ? script.source : MainFrameOnly.confine(script.source, i));
        }
        scripts.add(MARK_LOADED_JS);

        for (String script : scripts) {
            if (script.isEmpty()) {
                continue;
            }
            Object handler = addDocumentStartJavaScript(script);
            if (handler == null) {
                clearDocumentStartScripts();
                return false;
            }
            mDocumentStartScriptHandlers.add(handler);
        }
        return true;
    }

    private static boolean supportsDocumentStartScript() {
        try {
            Class<?> featureClass = Class.forName("androidx.webkit.WebViewFeature");
            Object featureName = featureClass.getField("DOCUMENT_START_SCRIPT").get(null);
            Object supported = featureClass
                .getMethod("isFeatureSupported", String.class)
                .invoke(null, featureName);
            return supported instanceof Boolean && (Boolean) supported;
        } catch (Throwable t) {
            return false;
        }
    }

    /** For every page: the host's list is kept by the bridge script and by the C++ side. */
    private Object addDocumentStartJavaScript(String script) {
        try {
            Class<?> compatClass = Class.forName("androidx.webkit.WebViewCompat");
            return compatClass
                .getMethod("addDocumentStartJavaScript", WebView.class, String.class, Set.class)
                .invoke(null, mHost.webView(), script, Collections.singleton("*"));
        } catch (Throwable t) {
            Log.w(TAG, "addDocumentStartJavaScript failed", t);
            return null;
        }
    }
}
