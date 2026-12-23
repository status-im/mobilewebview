package org.mobilewebview;

import android.webkit.WebView;

interface BridgeInjectorHost {
    WebView webView();
    BridgeState snapshot();
    /** Whether a page is heard, under its own origin, even before onPageStarted() names it. */
    boolean hearsPagesFromTheStart();
}
