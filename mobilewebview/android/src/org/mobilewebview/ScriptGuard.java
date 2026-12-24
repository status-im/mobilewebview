package org.mobilewebview;

import java.util.ArrayList;
import java.util.List;

/**
 * Keeps a script for the page alone out of the frames, and a late copy of a script out of a page
 * that has run it. The last line of a script declares a name of its own: where the name is taken, a
 * script engine refuses the whole script before it runs the first line. The rest stays as the host
 * wrote it, so the scripts after it see what it declares.
 */
final class ScriptGuard {
    private static final String NAME = "__mwvScript";

    private ScriptGuard() {
    }

    /**
     * What to run whenever a page or a frame begins, in this order. One that calls document.open()
     * begins anew, with the names it has declared before.
     */
    static List<String> atDocumentStart(List<PageScript> scripts) {
        final List<String> sources = new ArrayList<>();
        final StringBuilder pageOnly = new StringBuilder();
        for (int i = 0; i < scripts.size(); i++) {
            final String source = scripts.get(i).source;
            if (scripts.get(i).runOnSubFrames) {
                // A function may be declared again.
                sources.add(source + "\n;function " + NAME + i + "(){}");
            } else {
                // Refused for a function, a script leaves its variables behind in V8, so a frame
                // needs once(). The copy before it is for a page that begins anew.
                sources.add("if(typeof " + NAME + i + "==='number')(function(){" + source + "\n}).call(window);");
                sources.add(once(source, i, "=1"));
                pageOnly.append(i).append(',');
            }
        }
        sources.add(0, "(function(){"
            + "if(window===window.top)return;"
            + "[" + pageOnly + "].forEach(function(i){"
            + "Object.defineProperty(window,'" + NAME + "'+i,{value:true});});"
            + "})();");
        return sources;
    }

    /** What to run in a page that has begun already, in this order. */
    static List<String> later(List<PageScript> scripts) {
        final List<String> sources = new ArrayList<>();
        for (int i = 0; i < scripts.size(); i++) {
            // No number: the page did not begin with the script.
            sources.add(once(scripts.get(i).source, i, ""));
        }
        return sources;
    }

    /** A variable is declared once, and not where a function or a property has its name. */
    private static String once(String source, int i, String value) {
        return source + "\n;let " + NAME + i + value + ";";
    }
}
