package org.mobilewebview;

/** A script for every page, and for the frames inside it as well if it says so. */
final class PageScript {
    final String source;
    final boolean runOnSubFrames;

    PageScript(String source, boolean runOnSubFrames) {
        this.source = source != null ? source : "";
        this.runOnSubFrames = runOnSubFrames;
    }
}
