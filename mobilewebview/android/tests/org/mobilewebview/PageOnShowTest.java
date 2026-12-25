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

        TestAssert.assertFalse(page.isNamed(NEXT));
        TestAssert.assertFalse(page.isNamed(null));
        TestAssert.assertFalse(page.isNamed(NEXT));
    }

    private static void aLoadThatOpensNothingLeavesThePage() {
        final PageOnShow page = at(PAGE);
        final String same = PAGE + "file";
        page.onHostLoad(same);

        TestAssert.assertTrue(page.isNamed(PAGE));
        // The page may move there later on.
        TestAssert.assertTrue(page.isNamed(same));
    }

    private static void aPageMovesWithinItsSite() {
        final PageOnShow page = at(PAGE);

        TestAssert.assertTrue(page.isNamed(PAGE + "#part"));
        TestAssert.assertTrue(page.isNamed(PAGE + "moved?a|b"));
    }

    private static void aPageOfAnotherSiteWaitsForItsStart() {
        final PageOnShow page = at(PAGE);

        TestAssert.assertFalse(page.isNamed(NEXT));
        TestAssert.assertFalse(page.isNamed("https://page.example:8080/"));
        TestAssert.assertFalse(page.isNamed("https://page.example.other/"));
        page.onPageStarted(NEXT);
        TestAssert.assertTrue(page.isNamed(NEXT));
        TestAssert.assertFalse(page.isNamed(PAGE));
    }

    private static void htmlOfTheHostHasNoNameOfItsOwn() {
        final PageOnShow page = new PageOnShow();
        page.onHostLoad("about:blank");
        page.onPageStarted(PAGE);
        TestAssert.assertFalse(page.isNamed("about:blank"));

        page.onHostLoad(NEXT);
        TestAssert.assertTrue(page.isNamed("about:blank"));
    }

    private static void aFileStaysAFile() {
        final PageOnShow page = at("file:///data/page.html");
        page.onHostLoad(NEXT);

        TestAssert.assertTrue(page.isNamed("file:///data/page.html"));
    }
}
