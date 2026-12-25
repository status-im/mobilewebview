package org.mobilewebview;

public final class BridgeScriptBuilderTest {
    public static void main(String[] args) {
        shouldQuoteJsLiteral();
        shouldBuildDeliverScript();
        shouldAddressTheDeliverScript();
        System.out.println("BridgeScriptBuilderTest passed");
    }

    private static void shouldQuoteJsLiteral() {
        String quoted = BridgeScriptBuilder.quoteJsLiteral("a\"b\\c\n\r\t");
        assertEquals("\"a\\\"b\\\\c\\n\\r\\t\"", quoted);
    }

    private static void shouldBuildDeliverScript() {
        String script = BridgeScriptBuilder.buildDeliverScript("qt", "{\"k\":\"v\"}", "");
        assertContains(script, "window[ns] && window[ns].__deliverMessage");
        assertContains(script, "})(\"qt\", \"{\\\"k\\\":\\\"v\\\"}\", \"\");");
    }

    // The check comes before anything the page could have replaced.
    private static void shouldAddressTheDeliverScript() {
        String script = BridgeScriptBuilder.buildDeliverScript("qt", "{}", "https://listed.example");
        assertContains(script, "(function(ns, msg, recipient) {"
            + "  var scheme = location.protocol;"
            + "  var web = scheme === 'https:' || scheme === 'http:' || scheme === 'blob:';"
            + "  if (recipient && recipient !== (web ? location.origin : scheme + '//')) return 'other_page';");
        assertContains(script, "})(\"qt\", \"{}\", \"https://listed.example\");");
    }

    private static void assertEquals(String expected, String actual) {
        if (!expected.equals(actual)) {
            throw new AssertionError("Expected [" + expected + "], got [" + actual + "]");
        }
    }

    private static void assertContains(String actual, String needle) {
        if (!actual.contains(needle)) {
            throw new AssertionError("Expected substring [" + needle + "] in [" + actual + "]");
        }
    }
}
