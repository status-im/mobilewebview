package org.mobilewebview;

import androidx.webkit.WebViewFeature;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;

public final class BridgeScriptInjectorTest {
    private static final String RUN_LATER = "page bridge download media everywhere pageOnly loaded";
    // "names" is the script of ScriptGuard that keeps others out of the frames.
    private static final String STARTED_WITH_THE_PAGE = "names " + RUN_LATER;
    private static final String NOTHING = "";

    public static void main(String[] args) {
        scriptsStartWithEveryPage();
        scriptsStartWithAPageThatBeginsAnew();
        scriptsWaitForThePageWhereTheyCannotStartWithIt();
        scriptsWaitForThePageWhenTheWebViewRefusesOne();
        aPageThatBeganWithoutTheScriptsGetsThemOnce();
        anAnswerAboutAPageLeftBehindRunsNothing();
        aPageRunsTheScriptsOnceWhenThePageBeforeItIsReportedLate();
        newScriptsReplaceTheOldOnes();
        emptyScriptsAreLeftOut();
        nothingRunsWithoutABridge();
        aMissingWebViewIsSafe();
        System.out.println("BridgeScriptInjectorTest passed");
    }

    private static void scriptsStartWithEveryPage() {
        FakeBridgeInjectorHost host = new FakeBridgeInjectorHost();
        BridgeScriptInjector injector = new BridgeScriptInjector(host);
        injector.configureInjectionMode();

        // The first page, a link, a reload: all the same to the injector.
        for (int page = 0; page < 3; ++page) {
            host.pages.open();
            TestAssert.assertEquals(STARTED_WITH_THE_PAGE, ran(host));
            begins(injector);
            becomesVisible(injector, host);
            TestAssert.assertEquals(STARTED_WITH_THE_PAGE, ran(host));
        }
        TestAssert.assertEquals(0, host.pages.refused);
    }

    private static void scriptsStartWithAPageThatBeginsAnew() {
        FakeBridgeInjectorHost host = new FakeBridgeInjectorHost();
        new BridgeScriptInjector(host).configureInjectionMode();
        host.pages.open();

        host.pages.beginAnew();
        TestAssert.assertEquals(STARTED_WITH_THE_PAGE, ran(host));
    }

    private static void scriptsWaitForThePageWhereTheyCannotStartWithIt() {
        WebViewFeature.setDocumentStartScriptSupported(false);
        scriptsRunOnceThePageHasBegun(new FakeBridgeInjectorHost());
        WebViewFeature.setDocumentStartScriptSupported(true);

        FakeBridgeInjectorHost deafToEarlyPages = new FakeBridgeInjectorHost();
        deafToEarlyPages.hearsPagesFromTheStart = false;
        scriptsRunOnceThePageHasBegun(deafToEarlyPages);
    }

    private static void scriptsWaitForThePageWhenTheWebViewRefusesOne() {
        FakeBridgeInjectorHost host = new FakeBridgeInjectorHost();
        host.pages.refusesDocumentStartScripts = true;
        scriptsRunOnceThePageHasBegun(host);
    }

    private static void scriptsRunOnceThePageHasBegun(FakeBridgeInjectorHost host) {
        BridgeScriptInjector injector = new BridgeScriptInjector(host);
        injector.configureInjectionMode();

        for (int page = 0; page < 3; ++page) {
            host.pages.open();
            TestAssert.assertEquals(NOTHING, ran(host));
            begins(injector);
            TestAssert.assertEquals(RUN_LATER, ran(host));
            becomesVisible(injector, host);
            TestAssert.assertEquals(RUN_LATER, ran(host));
        }
        TestAssert.assertEquals(0, host.pages.refused);
    }

    private static void aPageThatBeganWithoutTheScriptsGetsThemOnce() {
        FakeBridgeInjectorHost host = new FakeBridgeInjectorHost();
        BridgeScriptInjector injector = new BridgeScriptInjector(host);
        host.pages.open();
        injector.configureInjectionMode();

        begins(injector);
        becomesVisible(injector, host);
        TestAssert.assertEquals(RUN_LATER, ran(host));
        becomesVisible(injector, host);
        TestAssert.assertEquals(RUN_LATER, ran(host));
        TestAssert.assertEquals(0, host.pages.refused);
    }

    private static void anAnswerAboutAPageLeftBehindRunsNothing() {
        FakeBridgeInjectorHost host = new FakeBridgeInjectorHost();
        BridgeScriptInjector injector = new BridgeScriptInjector(host);
        host.pages.open();
        injector.configureInjectionMode();
        begins(injector);
        injector.injectOnce(ScriptInjectionPhase.ON_PAGE_COMMIT_VISIBLE);

        host.pages.open();
        begins(injector);
        host.pages.answer();

        TestAssert.assertEquals(STARTED_WITH_THE_PAGE, ran(host));
    }

    private static void aPageRunsTheScriptsOnceWhenThePageBeforeItIsReportedLate() {
        FakeBridgeInjectorHost host = new FakeBridgeInjectorHost();
        host.hearsPagesFromTheStart = false;
        BridgeScriptInjector injector = new BridgeScriptInjector(host);
        injector.configureInjectionMode();

        host.pages.open();
        host.pages.open();
        begins(injector);
        begins(injector);

        TestAssert.assertEquals(RUN_LATER, ran(host));
    }

    private static void newScriptsReplaceTheOldOnes() {
        FakeBridgeInjectorHost host = new FakeBridgeInjectorHost();
        BridgeScriptInjector injector = new BridgeScriptInjector(host);
        injector.configureInjectionMode();

        host.state = stateWith(new PageScript("new", true));
        injector.configureInjectionMode();
        host.pages.open();
        TestAssert.assertEquals("names page bridge download media new loaded", ran(host));

        injector.clearDocumentStartScripts();
        host.pages.open();
        TestAssert.assertEquals(NOTHING, ran(host));
    }

    private static void emptyScriptsAreLeftOut() {
        FakeBridgeInjectorHost host = new FakeBridgeInjectorHost();
        host.hearsPagesFromTheStart = false;
        host.state = new BridgeState(true,
            Arrays.asList(new PageScript("", true), new PageScript("user", true), new PageScript(null, true)),
            "", "", "", "");

        BridgeScriptInjector injector = new BridgeScriptInjector(host);
        injector.configureInjectionMode();
        begins(injector);

        TestAssert.assertEquals("user loaded", ran(host));
    }

    private static void nothingRunsWithoutABridge() {
        FakeBridgeInjectorHost host = new FakeBridgeInjectorHost();
        host.state = new BridgeState(false, Collections.emptyList(), "page", "bridge", "download", "media");
        BridgeScriptInjector injector = new BridgeScriptInjector(host);
        injector.configureInjectionMode();

        host.pages.open();
        begins(injector);
        becomesVisible(injector, host);

        TestAssert.assertEquals(NOTHING, ran(host));
    }

    private static void aMissingWebViewIsSafe() {
        FakeBridgeInjectorHost host = new FakeBridgeInjectorHost();
        host.pages = null;
        BridgeScriptInjector injector = new BridgeScriptInjector(host);

        injector.configureInjectionMode();
        begins(injector);
        injector.injectOnce(ScriptInjectionPhase.ON_PAGE_COMMIT_VISIBLE);
    }

    private static void begins(BridgeScriptInjector injector) {
        injector.injectOnce(ScriptInjectionPhase.ON_PAGE_STARTED);
    }

    private static void becomesVisible(BridgeScriptInjector injector, FakeBridgeInjectorHost host) {
        injector.injectOnce(ScriptInjectionPhase.ON_PAGE_COMMIT_VISIBLE);
        host.pages.answer();
        injector.injectOnce(ScriptInjectionPhase.NONE);
    }

    private static BridgeState stateWith(PageScript script) {
        return new BridgeState(true, Collections.singletonList(script), "page", "bridge", "download", "media");
    }

    /** The scripts the page on show has run, in order. */
    private static String ran(FakeBridgeInjectorHost host) {
        List<String> names = new ArrayList<>();
        for (String script : host.pages.ran()) {
            if (script.contains("__SQ_USER_SCRIPTS_LOADED__=true")) {
                names.add("loaded");
            } else if (script.contains("defineProperty")) {
                names.add("names");
            } else {
                names.add(script.replaceAll("\n;(let|function) __mwvScript\\d+\\S*$", ""));
            }
        }
        return String.join(" ", names);
    }
}
