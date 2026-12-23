package org.mobilewebview;

/**
 * WebView starts a document-start script in every frame of a page. A script for the page alone
 * gets a last line that declares a name taken in the frames: a script engine checks what a script
 * declares before it runs the first line, and refuses all of it there. The rest of the script
 * stays as the host wrote it, so the scripts after it still see what it declares.
 */
final class MainFrameOnly {
    private static final String NAME = "__mwvMainFrameOnly";

    private MainFrameOnly() {
    }

    /** Takes the names in the frames; starts before the scripts. */
    static String takeNames(int count) {
        return "(function(){"
            + "if(window===window.top)return;"
            + "for(var i=0;i<" + count + ";i++)Object.defineProperty(window,'" + NAME + "'+i,{value:true});"
            + "})();";
    }

    static String confine(String source, int index) {
        return source + "\n;let " + NAME + index + ";";
    }
}
