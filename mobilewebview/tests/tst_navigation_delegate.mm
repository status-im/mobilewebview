#include <QtTest/QtTest>

#include "MobileWebView/mobilewebviewbackend.h"
#include "../src/darwin/navigationdelegate.h"
#include "../src/darwin/origin_utils.h"

#import <WebKit/WebKit.h>

class NavigationDelegateTest : public QObject
{
    Q_OBJECT

private slots:
    void navigationDelegateUpdatesStates();
    void extractOriginFromFrameInfoHandlesNull();
};

void NavigationDelegateTest::navigationDelegateUpdatesStates()
{
    MobileWebViewBackend backend;
    NavigationDelegate *delegate = [[NavigationDelegate alloc] init];
    delegate.owner = &backend;
    WKWebView *webView = [[WKWebView alloc] initWithFrame:CGRectZero];
    NSError *navError = [NSError errorWithDomain:@"test" code:1 userInfo:nil];

    [delegate webView:webView didStartProvisionalNavigation:nil];
    QCOMPARE(backend.loading(), true);
    QCOMPARE(backend.loaded(), false);

    [delegate webView:webView didFinishNavigation:nil];
    QCOMPARE(backend.loading(), false);
    QCOMPARE(backend.loaded(), true);

    [delegate webView:webView didFailNavigation:nil withError:navError];
    QCOMPARE(backend.loading(), false);
    QCOMPARE(backend.loaded(), false);

    [delegate webView:webView didFailProvisionalNavigation:nil withError:navError];
    QCOMPARE(backend.loading(), false);
    QCOMPARE(backend.loaded(), false);

    [webView release];
    [delegate release];
}

void NavigationDelegateTest::extractOriginFromFrameInfoHandlesNull()
{
    NSString *origin = extractOriginFromFrameInfo(nil);
    QVERIFY([origin isEqualToString:@""]);
}

QTEST_MAIN(NavigationDelegateTest)
#include "tst_navigation_delegate.moc"
