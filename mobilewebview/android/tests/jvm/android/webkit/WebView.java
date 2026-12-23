package android.webkit;

import android.content.Context;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Fake WebView for JVM unit tests; not used on device. */
public class WebView {
    private final List<DocumentStartScriptHandler> mDocumentStartScripts = new ArrayList<>();
    private final Map<String, Object> mWebMessageListeners = new HashMap<>();
    private final WebSettings mSettings = new WebSettings();

    private static int sClearCacheCount = 0;
    private static boolean sLastClearCacheIncludeDiskFiles = false;
    private static int sReloadCount = 0;

    public WebView(Context context) {}

    public WebSettings getSettings() {
        return mSettings;
    }

    public void clearCache(boolean includeDiskFiles) {
        ++sClearCacheCount;
        sLastClearCacheIncludeDiskFiles = includeDiskFiles;
    }

    public void reload() {
        ++sReloadCount;
    }

    public static int clearCacheCount() {
        return sClearCacheCount;
    }

    public static boolean lastClearCacheIncludeDiskFiles() {
        return sLastClearCacheIncludeDiskFiles;
    }

    public static int reloadCount() {
        return sReloadCount;
    }

    public static void resetDataClearCounters() {
        sClearCacheCount = 0;
        sLastClearCacheIncludeDiskFiles = false;
        sReloadCount = 0;
    }

    public void evaluateJavascript(String script, ValueCallback<String> callback) {}

    public Object addDocumentStartJavaScript(String script) {
        DocumentStartScriptHandler handler = new DocumentStartScriptHandler(script);
        mDocumentStartScripts.add(handler);
        return handler;
    }

    public List<String> documentStartScripts() {
        List<String> scripts = new ArrayList<>();
        for (DocumentStartScriptHandler handler : mDocumentStartScripts) {
            scripts.add(handler.mScript);
        }
        return scripts;
    }

    public void addWebMessageListener(String jsObjectName, Object listener) {
        mWebMessageListeners.put(jsObjectName, listener);
    }

    public Object webMessageListener(String jsObjectName) {
        return mWebMessageListeners.get(jsObjectName);
    }

    public final class DocumentStartScriptHandler {
        private final String mScript;

        private DocumentStartScriptHandler(String script) {
            mScript = script;
        }

        public void remove() {
            mDocumentStartScripts.remove(this);
        }
    }
}
