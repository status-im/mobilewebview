package org.mobilewebview;

import java.util.ArrayList;
import java.util.List;

final class FakeNativeBridgeHost implements NativeBridgeHost {
    long nativePtr = 1;
    String pageOrigin = "";
    final List<String> messages = new ArrayList<>();
    final List<String> mediaReports = new ArrayList<>();

    @Override
    public long nativePtr() {
        return nativePtr;
    }

    @Override
    public String currentMainFrameOrigin() {
        return pageOrigin;
    }

    @Override
    public void onWebMessage(String message, String origin, boolean isMainFrame) {
        messages.add(origin + " " + message + (isMainFrame ? " (page)" : ""));
    }

    @Override
    public void onMediaPlaybackChanged(String documentId, boolean playing) {
        mediaReports.add(documentId + " " + playing);
    }
}
