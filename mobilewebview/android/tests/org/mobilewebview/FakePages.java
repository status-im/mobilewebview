package org.mobilewebview;

import android.content.Context;
import android.webkit.ValueCallback;
import android.webkit.WebView;

import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.List;
import java.util.Queue;

/** A WebView that remembers which scripts the page on show has run, and answers when told to. */
final class FakePages extends WebView {
    boolean refusesDocumentStartScripts = false;
    private final List<String> mRan = new ArrayList<>();
    private final Queue<Runnable> mAnswers = new ArrayDeque<>();

    FakePages() {
        super(new Context());
    }

    /** A new page; the document-start scripts run with it. */
    void open() {
        mRan.clear();
        mRan.addAll(documentStartScripts());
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
            mRan.add(script);
            return;
        }
        // The only question the injector asks: whether the page has run all the scripts.
        final String loaded = String.valueOf(String.join("", mRan).contains("__SQ_USER_SCRIPTS_LOADED__=true"));
        mAnswers.add(() -> callback.onReceiveValue(loaded));
    }

    @Override
    public Runnable addDocumentStartJavaScript(String script) {
        if (refusesDocumentStartScripts && !documentStartScripts().isEmpty()) {
            throw new IllegalStateException("refused");
        }
        return super.addDocumentStartJavaScript(script);
    }
}
