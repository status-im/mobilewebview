package org.mobilewebview;

import android.webkit.WebView;

import java.util.Arrays;

final class FakeBridgeInjectorHost implements BridgeInjectorHost {
    FakePages pages = new FakePages();
    boolean hearsPagesFromTheStart = true;
    BridgeState state = new BridgeState(
        true,
        Arrays.asList(new UserScript("everywhere", true), new UserScript("pageOnly", false)),
        "page",
        "bridge",
        "download",
        "media");

    @Override
    public WebView webView() {
        return pages;
    }

    @Override
    public BridgeState snapshot() {
        return state;
    }

    @Override
    public boolean hearsPagesFromTheStart() {
        return hearsPagesFromTheStart;
    }
}
