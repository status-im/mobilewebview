package org.mobilewebview;

import java.util.Arrays;
import java.util.Collections;

public final class MobileWebViewNativeBridgeTest {
    public static void main(String[] args) {
        aMessageGoesUnderTheOriginOfThePage();
        aMessageBeforeThePageIsKnownIsDropped();
        mediaIsReportedEvenBeforeThePageIsKnown();
        nothingIsHeardAfterTheNativeSideIsGone();
        System.out.println("MobileWebViewNativeBridgeTest passed");
    }

    private static void aMessageGoesUnderTheOriginOfThePage() {
        FakeNativeBridgeHost host = new FakeNativeBridgeHost();
        host.pageOrigin = "https://status.app";

        new MobileWebViewNativeBridge(host).postMessage("hello");

        TestAssert.assertEquals(Collections.singletonList("https://status.app hello"), host.messages);
    }

    // postMessage runs on the JavaBridge thread: with no main-frame origin yet it
    // must drop the message, never ask the WebView (that throws off its UI thread).
    private static void aMessageBeforeThePageIsKnownIsDropped() {
        FakeNativeBridgeHost host = new FakeNativeBridgeHost();

        new MobileWebViewNativeBridge(host).postMessage("hello");
        host.pageOrigin = "https://status.app";
        new MobileWebViewNativeBridge(host).postMessage(null);

        TestAssert.assertEquals(Collections.emptyList(), host.messages);
    }

    private static void mediaIsReportedEvenBeforeThePageIsKnown() {
        FakeNativeBridgeHost host = new FakeNativeBridgeHost();

        MobileWebViewNativeBridge bridge = new MobileWebViewNativeBridge(host);
        bridge.postMessage("mwvMedia:1:d1");
        bridge.postMessage("mwvMedia:0:d1");

        TestAssert.assertEquals(Arrays.asList("d1 true", "d1 false"), host.mediaReports);
    }

    private static void nothingIsHeardAfterTheNativeSideIsGone() {
        FakeNativeBridgeHost host = new FakeNativeBridgeHost();
        host.nativePtr = 0;
        host.pageOrigin = "https://status.app";

        new MobileWebViewNativeBridge(host).postMessage("hello");
        new MobileWebViewNativeBridge(host).postMessage("mwvMedia:1:d1");

        TestAssert.assertEquals(Collections.emptyList(), host.messages);
        TestAssert.assertEquals(Collections.emptyList(), host.mediaReports);
    }
}
