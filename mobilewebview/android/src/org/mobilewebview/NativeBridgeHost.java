package org.mobilewebview;

interface NativeBridgeHost {
    long nativePtr();
    String currentMainFrameOrigin();
    /** Any thread. */
    void onWebMessage(String message, String origin, boolean isMainFrame);
    /** Any thread. */
    void onMediaPlaybackChanged(String documentId, boolean playing);
}
