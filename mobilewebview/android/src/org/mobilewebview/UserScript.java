package org.mobilewebview;

/** A script the host wants in every page, and in the frames inside it as well if it says so. */
final class UserScript {
    final String source;
    final boolean runOnSubFrames;

    UserScript(String source, boolean runOnSubFrames) {
        this.source = source != null ? source : "";
        this.runOnSubFrames = runOnSubFrames;
    }
}
