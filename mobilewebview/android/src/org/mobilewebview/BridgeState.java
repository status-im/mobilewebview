package org.mobilewebview;

import java.util.List;

final class BridgeState {
    final boolean bridgeInstalled;
    final List<PageScript> userScripts;
    final String bootstrapPageScript;
    final String bootstrapBridgeScript;
    final String inlineDownloadScript;
    final String mediaPlaybackScript;

    BridgeState(boolean bridgeInstalled, List<PageScript> userScripts,
                String bootstrapPageScript, String bootstrapBridgeScript,
                String inlineDownloadScript, String mediaPlaybackScript) {
        this.bridgeInstalled = bridgeInstalled;
        this.userScripts = userScripts;
        this.bootstrapPageScript = bootstrapPageScript;
        this.bootstrapBridgeScript = bootstrapBridgeScript;
        this.inlineDownloadScript = inlineDownloadScript;
        this.mediaPlaybackScript = mediaPlaybackScript;
    }
}
