package org.mobilewebview;

import android.content.Context;
import android.webkit.ValueCallback;
import android.webkit.WebView;

import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.Queue;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** A WebView that remembers which scripts the page on show has run, and answers when told to. */
final class FakePages extends WebView {
    private static final Pattern LAST_LINE = Pattern.compile("\n;(let|function) (\\w+)\\S*$");

    boolean refusesDocumentStartScripts = false;
    /** How many scripts the pages refused. */
    int refused = 0;
    private final List<String> mRan = new ArrayList<>();
    private final Map<String, String> mDeclared = new HashMap<>();
    private final Queue<Runnable> mAnswers = new ArrayDeque<>();

    FakePages() {
        super(new Context());
    }

    /** A new page; the document-start scripts run with it. */
    void open() {
        mDeclared.clear();
        beginAnew();
    }

    /** The page calls document.open(): what ran is gone, what it declared is not. */
    void beginAnew() {
        mRan.clear();
        documentStartScripts().forEach(this::run);
    }

    /** As a script engine does, a page takes a name twice for a function only. */
    private void run(String script) {
        final Matcher line = LAST_LINE.matcher(script);
        if (line.find()) {
            final String before = mDeclared.putIfAbsent(line.group(2), line.group(1));
            if (before != null && !(before + line.group(1)).equals("functionfunction")) {
                ++refused;
                return;
            }
        }
        mRan.add(script);
    }

    List<String> ran() {
        return mRan;
    }

    void answer() {
        for (Runnable answer = mAnswers.poll(); answer != null; answer = mAnswers.poll()) {
            answer.run();
        }
    }

    @Override
    public void evaluateJavascript(String script, ValueCallback<String> callback) {
        if (callback == null) {
            run(script);
            return;
        }
        // The only question the injector asks: whether the page misses the scripts.
        final String missing = String.valueOf(!String.join("", mRan).contains("__SQ_USER_SCRIPTS_LOADED__=true"));
        mAnswers.add(() -> callback.onReceiveValue(missing));
    }

    @Override
    public Runnable addDocumentStartJavaScript(String script) {
        if (refusesDocumentStartScripts && !documentStartScripts().isEmpty()) {
            throw new IllegalStateException("refused");
        }
        return super.addDocumentStartJavaScript(script);
    }
}
