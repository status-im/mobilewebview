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
    // What ScriptGuard writes.
    private static final Pattern NAMES = Pattern.compile("\\[([\\d,]*)\\]\\.forEach\\(.*window,'(\\w+)'\\+i");
    private static final Pattern AGAIN = Pattern.compile(
        "if\\(typeof (\\w+)==='number'\\)\\(function\\(\\)\\{(.*)\n\\}\\)\\.call\\(window\\);");
    private static final Pattern NAMED = Pattern.compile("(.*)\n;(let|function) (\\w+)(=1;|;|\\(\\)\\{\\})");

    boolean refusesDocumentStartScripts = false;
    /** How many scripts the pages refused. */
    int refused = 0;
    private Scope mPage = new Scope(false);
    private final Queue<Runnable> mAnswers = new ArrayDeque<>();

    FakePages() {
        super(new Context());
    }

    /** A new page; the document-start scripts run with it. */
    void open() {
        commit();
        start();
    }

    /** A new page that has yet to begin: it has no root element. */
    void commit() {
        mPage = new Scope(false);
    }

    /** The page on show begins, and the document-start scripts run. */
    void start() {
        documentStartScripts().forEach(mPage::run);
    }

    /** The page calls document.open(): what ran is gone, what it declared is not. */
    void beginAnew() {
        mPage.ran.clear();
        start();
    }

    /** The scripts the page on show has run, in order, without what ScriptGuard adds to them. */
    List<String> ran() {
        return mPage.ran;
    }

    /** The scripts a new frame inside the page runs. */
    List<String> ranInAFrame() {
        final Scope frame = new Scope(true);
        documentStartScripts().forEach(frame::run);
        return frame.ran;
    }

    void answer() {
        for (Runnable answer = mAnswers.poll(); answer != null; answer = mAnswers.poll()) {
            answer.run();
        }
    }

    @Override
    public void evaluateJavascript(String script, ValueCallback<String> callback) {
        if (callback == null) {
            mPage.run(script);
            return;
        }
        // The only question the injector asks: whether the page misses the scripts.
        final String missing = String.valueOf(!String.join("", ran()).contains("__SQ_USER_SCRIPTS_LOADED__=true"));
        mAnswers.add(() -> callback.onReceiveValue(missing));
    }

    @Override
    public Runnable addDocumentStartJavaScript(String script) {
        // Not the first ones: the page must not get a part of the scripts.
        if (refusesDocumentStartScripts && documentStartScripts().size() > 1) {
            throw new IllegalStateException("refused");
        }
        return super.addDocumentStartJavaScript(script);
    }

    /** What a page or a frame has declared and run. It takes a script as V8 does. */
    private final class Scope {
        final List<String> ran = new ArrayList<>();
        private final Map<String, String> mDeclared = new HashMap<>();
        private final boolean mIsFrame;

        Scope(boolean isFrame) {
            mIsFrame = isFrame;
        }

        void run(String script) {
            final Matcher names = NAMES.matcher(script);
            final Matcher again = AGAIN.matcher(script);
            final Matcher named = NAMED.matcher(script);
            if (names.find()) {
                for (String number : mIsFrame ? names.group(1).split(",") : new String[0]) {
                    mDeclared.put(names.group(2) + number, "property");
                }
            } else if (again.matches()) {
                if ("let=1;".equals(mDeclared.get(again.group(1)))) {
                    ran.add(again.group(2));
                }
            } else if (named.matches()) {
                final boolean isFunction = named.group(2).equals("function");
                final String before = mDeclared.putIfAbsent(named.group(3), named.group(2) + named.group(4));
                if (before == null || isFunction && before.startsWith("function")) {
                    ran.add(named.group(1));
                } else if (!isFunction || ran.contains(named.group(1))) {
                    ++refused;
                } else {
                    throw new IllegalStateException("refused, but its variables stay declared: " + script);
                }
            } else {
                throw new IllegalStateException("nothing keeps it from running twice: " + script);
            }
        }
    }
}
