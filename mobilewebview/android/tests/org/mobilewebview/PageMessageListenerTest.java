package org.mobilewebview;

import android.content.Context;
import android.net.Uri;
import android.webkit.WebView;

import androidx.webkit.WebMessageCompat;
import androidx.webkit.WebViewCompat;
import androidx.webkit.WebViewFeature;

import java.util.Arrays;
import java.util.Collections;

public final class PageMessageListenerTest {
    private static final Uri SPEAKER = Uri.parse("https://speaker.example");

    public static void main(String[] args) {
        theBrowserNamesWhoSpeaks();
        framesAreNotHeard();
        mediaIsReportedFromAnyFrame();
        binaryMessagesAreLeftAlone();
        nothingIsHeardAfterTheNativeSideIsGone();
        installTellsWhetherTheWebViewCanListen();
        System.out.println("PageMessageListenerTest passed");
    }

    private static void theBrowserNamesWhoSpeaks() {
        FakeNativeBridgeHost host = new FakeNativeBridgeHost();
        host.pageOrigin = "https://before.example";

        hear(host, new WebMessageCompat("hello"), true);

        TestAssert.assertEquals(Collections.singletonList("https://speaker.example hello (page)"), host.messages);
    }

    private static void framesAreNotHeard() {
        FakeNativeBridgeHost host = new FakeNativeBridgeHost();

        hear(host, new WebMessageCompat("hello"), false);

        TestAssert.assertEquals(Collections.emptyList(), host.messages);
    }

    private static void mediaIsReportedFromAnyFrame() {
        FakeNativeBridgeHost host = new FakeNativeBridgeHost();

        hear(host, new WebMessageCompat("mwvMedia:1:d1"), true);
        hear(host, new WebMessageCompat("mwvMedia:0:d2"), false);

        TestAssert.assertEquals(Arrays.asList("d1 true", "d2 false"), host.mediaReports);
        TestAssert.assertEquals(Collections.emptyList(), host.messages);
    }

    private static void binaryMessagesAreLeftAlone() {
        FakeNativeBridgeHost host = new FakeNativeBridgeHost();

        hear(host, new WebMessageCompat(new byte[] {1, 2}), true);

        TestAssert.assertEquals(Collections.emptyList(), host.messages);
    }

    private static void nothingIsHeardAfterTheNativeSideIsGone() {
        FakeNativeBridgeHost host = new FakeNativeBridgeHost();
        host.nativePtr = 0;

        hear(host, new WebMessageCompat("hello"), true);
        hear(host, new WebMessageCompat("mwvMedia:1:d1"), true);

        TestAssert.assertEquals(Collections.emptyList(), host.messages);
        TestAssert.assertEquals(Collections.emptyList(), host.mediaReports);
    }

    private static void installTellsWhetherTheWebViewCanListen() {
        FakeNativeBridgeHost host = new FakeNativeBridgeHost();
        WebView webView = new WebView(new Context());

        WebViewFeature.setWebMessageListenerSupported(false);
        TestAssert.assertFalse(PageMessageListener.install(webView, host));
        TestAssert.assertNull(webView.webMessageListener("NativeBridge"));

        WebViewFeature.setWebMessageListenerSupported(true);
        TestAssert.assertTrue(PageMessageListener.install(webView, host));
        ((WebViewCompat.WebMessageListener) webView.webMessageListener("NativeBridge"))
            .onPostMessage(webView, new WebMessageCompat("hello"), SPEAKER, true, null);
        TestAssert.assertEquals(1, host.messages.size());

        WebView refusing = new WebView(new Context()) {
            @Override
            public void addWebMessageListener(String jsObjectName, Object listener) {
                throw new IllegalStateException("refused");
            }
        };
        TestAssert.assertFalse(PageMessageListener.install(refusing, host));
    }

    private static void hear(FakeNativeBridgeHost host, WebMessageCompat message, boolean isMainFrame) {
        new PageMessageListener(host).onPostMessage(null, message, SPEAKER, isMainFrame, null);
    }
}
