package org.mobilewebview;

import java.util.Arrays;
import java.util.Collections;
import java.util.List;

public final class ScriptGuardTest {
    private static final List<PageScript> SCRIPTS = Arrays.asList(new PageScript("first();", true),
        new PageScript("second(); // the end", false), new PageScript("third()", false));

    public static void main(String[] args) {
        List<String> scripts = ScriptGuard.atDocumentStart(SCRIPTS);
        TestAssert.assertEquals(6, scripts.size());
        // In a frame the names of the scripts for the page alone are taken first.
        TestAssert.assertContains(scripts.get(0), "if(window===window.top)return;[1,2,].forEach(");
        TestAssert.assertContains(scripts.get(0), "'__mwvScript'+i,{value:true}");
        TestAssert.assertEquals("first();\n;function __mwvScript0(){}", scripts.get(1));
        TestAssert.assertEquals("if(typeof __mwvScript1==='number')(function(){second(); // the end\n}).call(window);",
            scripts.get(2));
        TestAssert.assertEquals("second(); // the end\n;let __mwvScript1=1;", scripts.get(3));
        TestAssert.assertEquals("if(typeof __mwvScript2==='number')(function(){third()\n}).call(window);",
            scripts.get(4));
        TestAssert.assertEquals("third()\n;let __mwvScript2=1;", scripts.get(5));

        scripts = ScriptGuard.later(SCRIPTS);
        TestAssert.assertEquals(3, scripts.size());
        TestAssert.assertEquals("first();\n;let __mwvScript0=1;", scripts.get(0));
        TestAssert.assertEquals("second(); // the end\n;let __mwvScript1=1;", scripts.get(1));
        TestAssert.assertEquals("third()\n;let __mwvScript2=1;", scripts.get(2));

        TestAssert.assertEquals(0, ScriptGuard.later(Collections.emptyList()).size());
        System.out.println("ScriptGuardTest passed");
    }
}
