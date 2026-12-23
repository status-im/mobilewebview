package org.mobilewebview;

import java.util.ArrayList;
import java.util.List;

/**
 * Keeps scripts from where they must not run: one for the page alone out of the frames, and one
 * that comes late out of a page that has it. Each gets a last line that declares a name of its
 * own, and a script engine refuses a script, before the first line of it, where the name is
 * taken. The rest stays as the host wrote it, so the scripts after it see what it declares.
 */
final class ScriptGuard {
    private static final String NAME = "__mwvScript";

    private ScriptGuard() {
    }

    /** What to run whenever a page or a frame begins, in this order. */
    static List<String> atDocumentStart(List<PageScript> scripts) {
        final List<String> sources = new ArrayList<>();
        final StringBuilder pageOnly = new StringBuilder();
        for (int i = 0; i < scripts.size(); i++) {
            // A function may be declared again: a page begins anew when it calls document.open().
            sources.add(scripts.get(i).source + "\n;function " + NAME + i + "(){}");
            if (!scripts.get(i).runOnSubFrames) {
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
            // A variable may be declared once, and not where a function has its name.
            sources.add(scripts.get(i).source + "\n;let " + NAME + i + ";");
        }
        return sources;
    }
}
