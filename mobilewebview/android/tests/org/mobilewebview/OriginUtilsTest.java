package org.mobilewebview;

public final class OriginUtilsTest {
    public static void main(String[] args) {
        shouldExtractOrigin();
        shouldCompleteTheOriginOfASender();
        shouldCompareAddressesUpToThePath();
        System.out.println("OriginUtilsTest passed");
    }

    private static void shouldExtractOrigin() {
        assertEquals("https://example.com",
            OriginUtils.extractOrigin("https://example.com/path"));
        assertEquals("http://example.com:8080",
            OriginUtils.extractOrigin("http://example.com:8080/path"));
        assertEquals("http://example.com",
            OriginUtils.extractOrigin("http://example.com:80/path"));
        assertEquals("https://example.com",
            OriginUtils.extractOrigin("https://example.com:443/path"));
        assertEquals("https://example.com:80",
            OriginUtils.extractOrigin("https://example.com:80/path"));
        assertEquals("http://example.com:443",
            OriginUtils.extractOrigin("http://example.com:443/path"));
        assertEquals("http://[::1]:8080",
            OriginUtils.extractOrigin("http://[::1]:8080/path"));
        assertEquals("https://example.com:8080",
            OriginUtils.extractOrigin("blob:https://example.com:8080/9c4a"));
        assertEquals("",
            OriginUtils.extractOrigin("blob:null/9c4a"));
        assertEquals("",
            OriginUtils.extractOrigin("invalid-url"));
        assertEquals("",
            OriginUtils.extractOrigin(""));
        assertEquals("",
            OriginUtils.extractOrigin(null));
    }

    private static void shouldCompleteTheOriginOfASender() {
        assertEquals("myapp://ui", OriginUtils.ofSender("myapp://", "myapp://ui"));

        // Nothing else depends on the page on show: the sender may have left it already.
        assertEquals("https://sender.example", OriginUtils.ofSender("https://sender.example", "https://page.example"));
        assertEquals("myapp://", OriginUtils.ofSender("myapp://", "https://page.example"));
        assertEquals("myapp://", OriginUtils.ofSender("myapp://", ""));
        assertEquals("null", OriginUtils.ofSender("null", "https://page.example"));
    }

    private static void shouldCompareAddressesUpToThePath() {
        final String page = "https://example.com/";
        assertSameUpToPath(true, page, "https://example.com/moved?a|b#part");
        assertSameUpToPath(true, "file:///data/page.html", "file:///data/page.html#part");
        assertSameUpToPath(false, page, "https://example.com.other.example/");
        assertSameUpToPath(false, page, "https://example.com:8080/");
        assertSameUpToPath(false, page, "http://example.com/");
        assertSameUpToPath(false, page, "about:blank");
        assertSameUpToPath(false, page, "");
    }

    private static void assertSameUpToPath(boolean expected, String url, String other) {
        if (OriginUtils.isSameUpToPath(url, other) != expected) {
            throw new AssertionError(url + (expected ? " and not " : " and ") + other);
        }
    }

    private static void assertEquals(String expected, String actual) {
        if (!expected.equals(actual)) {
            throw new AssertionError("Expected [" + expected + "], got [" + actual + "]");
        }
    }
}
