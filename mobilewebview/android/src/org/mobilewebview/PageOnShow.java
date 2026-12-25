package org.mobilewebview;

/**
 * Which of WebView's names for the page the host is to be told. A load of the host may open no
 * page: a download, an answer without content, a page the user stays on. WebView names the load
 * while it is under way, and the page on show again when nothing has opened.
 */
final class PageOnShow {
    // WebView's name for the host's last load, until it names anything else.
    private String mWaitingUrl = null;
    private String mStartedUrl = "";

    void onHostLoad(String name) {
        mWaitingUrl = name;
    }

    void onPageStarted(String url) {
        mStartedUrl = url;
    }

    /**
     * Returns whether WebView names the page on show now. A page of another site is not on show
     * yet: WebView names it a little before onPageStarted(), while messages of the page it
     * replaces are still on their way.
     */
    boolean onNamed(String name) {
        if (name == null || name.equals(mWaitingUrl)) {
            return false;
        }
        mWaitingUrl = null;
        // A page of loadHtml() is about:blank here, whatever address the host has given it.
        return name.equals("about:blank") || beforePath(name).equals(beforePath(mStartedUrl));
    }

    // Not by java.net.URI: it refuses addresses that browsers open, "https://example.com/?a|b".
    private static String beforePath(String url) {
        final int path = url.indexOf('/', url.indexOf("://") + 3);
        return path == -1 ? url : url.substring(0, path);
    }
}
