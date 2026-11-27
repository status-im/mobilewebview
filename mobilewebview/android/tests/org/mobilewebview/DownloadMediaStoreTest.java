package org.mobilewebview;

public final class DownloadMediaStoreTest {
    public static void main(String[] args) {
        shouldDropAMimeThatContradictsTheExtension();
        shouldKeepTheMimeWhenTheNameCarriesNoExtension();
        shouldHandleMissingInput();
        shouldPublishASavedPreviewEvenOffTheRecord();
        System.out.println("DownloadMediaStoreTest passed");
    }

    // A site that names a PNG "photo.jpg" must not make the insert fail.
    private static void shouldDropAMimeThatContradictsTheExtension() {
        assertEquals(null, DownloadMediaStore.mimeForPublish("photo.jpg", "image/png"));
        assertEquals(null, DownloadMediaStore.mimeForPublish("photo.jpg", "image/jpeg"));
        assertEquals(null, DownloadMediaStore.mimeForPublish("archive.tar.gz", "application/gzip"));
    }

    private static void shouldKeepTheMimeWhenTheNameCarriesNoExtension() {
        assertEquals("application/pdf", DownloadMediaStore.mimeForPublish("report", "application/pdf"));
        assertEquals("image/png", DownloadMediaStore.mimeForPublish(".hidden", "image/png"));
        assertEquals("image/png", DownloadMediaStore.mimeForPublish("trailing.", "image/png"));
    }

    private static void shouldHandleMissingInput() {
        assertEquals(null, DownloadMediaStore.mimeForPublish("report", null));
        assertEquals(null, DownloadMediaStore.mimeForPublish("report", ""));
        assertEquals("image/png", DownloadMediaStore.mimeForPublish(null, "image/png"));
    }

    // Saving the previewed file is the user's own request; a page's download off the record is not published.
    private static void shouldPublishASavedPreviewEvenOffTheRecord() {
        assertTrue(DownloadMediaStore.publishes("https://example.com/a.pdf", false));
        assertTrue(!DownloadMediaStore.publishes("https://example.com/a.pdf", true));
        assertTrue(DownloadMediaStore.publishes("content://com.example.files/doc/1", true));
        assertTrue(DownloadMediaStore.publishes("file:///storage/emulated/0/a.mp4", true));
    }

    private static void assertTrue(boolean condition) {
        if (!condition) {
            throw new AssertionError("Expected true");
        }
    }

    private static void assertEquals(String expected, String actual) {
        if (expected == null ? actual != null : !expected.equals(actual)) {
            throw new AssertionError("Expected " + expected + " but got " + actual);
        }
    }
}
