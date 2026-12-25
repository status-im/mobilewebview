package org.mobilewebview;

public final class PageOnShowTest {
    private static final String PAGE = "https://page.example/";
    private static final String NEXT = "https://next.example/file";

    public static void main(String[] args) {
        aLoadUnderWayIsNotOnShow();
        aLoadThatOpensNothingLeavesThePage();
        aPageMovesWithinItsSite();
        aPageOfAnotherSiteWaitsForItsStart();
        htmlOfTheHostHasNoNameOfItsOwn();
        aFileStaysAFile();
        System.out.println("PageOnShowTest passed");
    }

    private static PageOnShow at(String url) {
        final PageOnShow page = new PageOnShow();
        page.onHostLoad(url);
        page.onPageStarted(url);
        return page;
    }

    private static void aLoadUnderWayIsNotOnShow() {
        final PageOnShow page = at(PAGE);
        page.onHostLoad(NEXT);

        TestAssert.assertFalse(page.onNamed(NEXT));
        TestAssert.assertFalse(page.onNamed(null));
        TestAssert.assertFalse(page.onNamed(NEXT));
    }

    private static void aLoadThatOpensNothingLeavesThePage() {
        final PageOnShow page = at(PAGE);
        final String same = PAGE + "file";
        page.onHostLoad(same);

        TestAssert.assertTrue(page.onNamed(PAGE));
        // The page may move there later on.
        TestAssert.assertTrue(page.onNamed(same));
    }

    private static void aPageMovesWithinItsSite() {
        final PageOnShow page = at(PAGE);

        TestAssert.assertTrue(page.onNamed(PAGE + "#part"));
        TestAssert.assertTrue(page.onNamed(PAGE + "moved?a|b"));
    }

    private static void aPageOfAnotherSiteWaitsForItsStart() {
        final PageOnShow page = at(PAGE);

        TestAssert.assertFalse(page.onNamed(NEXT));
        TestAssert.assertFalse(page.onNamed("https://page.example:8080/"));
        TestAssert.assertFalse(page.onNamed("https://page.example.other/"));
        page.onPageStarted(NEXT);
        TestAssert.assertTrue(page.onNamed(NEXT));
        TestAssert.assertFalse(page.onNamed(PAGE));
    }

    private static void htmlOfTheHostHasNoNameOfItsOwn() {
        final PageOnShow page = new PageOnShow();
        page.onHostLoad("about:blank");
        page.onPageStarted(PAGE);
        TestAssert.assertFalse(page.onNamed("about:blank"));

        page.onHostLoad(NEXT);
        TestAssert.assertTrue(page.onNamed("about:blank"));
    }

    private static void aFileStaysAFile() {
        final PageOnShow page = at("file:///data/page.html");
        page.onHostLoad(NEXT);

        TestAssert.assertTrue(page.onNamed("file:///data/page.html"));
    }
}
