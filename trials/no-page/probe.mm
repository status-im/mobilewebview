// What WebKit tells about a load that opens no page: who calls, and what URL and loading are then.
// clang++ -fobjc-arc -framework WebKit -framework AppKit probe.mm -o probe && ./probe <port>
#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>

@interface Probe : NSObject <WKNavigationDelegate>
@property NSDate *begin;
@end

@implementation Probe
- (void)note:(NSString *)what in:(WKWebView *)view
{
    printf("   %5.0f ms  %-42s url %-10s loading %d progress %.1f\n", -1000 * self.begin.timeIntervalSinceNow, what.UTF8String,
           [NSString stringWithFormat:@"%@%@", view.URL.path, view.URL.query ? [@"?" stringByAppendingString:view.URL.query] : @""].UTF8String,
           view.loading, view.estimatedProgress);
}
- (void)observeValueForKeyPath:(NSString *)path ofObject:(id)object change:(NSDictionary *)change context:(void *)context
{
    [self note:[@"kvo " stringByAppendingString:path] in:object];
}
- (void)webView:(WKWebView *)view didStartProvisionalNavigation:(WKNavigation *)n { [self note:@"start" in:view]; }
- (void)webView:(WKWebView *)view didCommitNavigation:(WKNavigation *)n { [self note:@"commit" in:view]; }
- (void)webView:(WKWebView *)view didFinishNavigation:(WKNavigation *)n { [self note:@"finish" in:view]; }
- (void)webView:(WKWebView *)view didFailNavigation:(WKNavigation *)n withError:(NSError *)e
{
    [self note:[NSString stringWithFormat:@"fail %@ %ld", e.domain, (long)e.code] in:view];
}
- (void)webView:(WKWebView *)view didFailProvisionalNavigation:(WKNavigation *)n withError:(NSError *)e
{
    [self note:[NSString stringWithFormat:@"fail early %@ %ld", e.domain, (long)e.code] in:view];
}
- (void)webView:(WKWebView *)view decidePolicyForNavigationAction:(WKNavigationAction *)a decisionHandler:(void (^)(WKNavigationActionPolicy))decide
{
    [self note:@"may it go there" in:view];
    decide(WKNavigationActionPolicyAllow);
}
- (void)webView:(WKWebView *)view decidePolicyForNavigationResponse:(WKNavigationResponse *)answer decisionHandler:(void (^)(WKNavigationResponsePolicy))decide
{
    NSHTTPURLResponse *http = (NSHTTPURLResponse *)answer.response;
    [self note:[NSString stringWithFormat:@"answer %ld", (long)http.statusCode] in:view];
    decide(http.allHeaderFields[@"Content-Disposition"] ? WKNavigationResponsePolicyCancel : WKNavigationResponsePolicyAllow);
}
@end

static void spin(double seconds)
{
    NSDate *end = [NSDate dateWithTimeIntervalSinceNow:seconds];
    while (end.timeIntervalSinceNow > 0)
        [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:end];
}

int main(int, char **argv)
{
    @autoreleasepool {
        [NSApplication sharedApplication].activationPolicy = NSApplicationActivationPolicyRegular;
        NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(100, 100, 400, 400) styleMask:NSWindowStyleMaskTitled
                                                         backing:NSBackingStoreBuffered defer:NO];
        [window makeKeyAndOrderFront:nil];
        NSString *site = [NSString stringWithFormat:@"http://127.0.0.1:%s", argv[1]];
        for (NSString *next in @[@"/empty", @"/reset", @"/file", @"/late"]) {
            for (NSString *who in @[@"host", @"page"]) {
                WKWebView *view = [[WKWebView alloc] initWithFrame:window.contentView.bounds configuration:[WKWebViewConfiguration new]];
                [window.contentView addSubview:view];
                Probe *probe = [Probe new];
                probe.begin = [NSDate date];
                [view loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:site]]];
                spin(3);
                printf("== %s asks for %s, on show %s\n", who.UTF8String, next.UTF8String, view.URL.path.UTF8String);
                view.navigationDelegate = probe;
                for (NSString *path in @[@"URL", @"loading"])
                    [view addObserver:probe forKeyPath:path options:0 context:nil];
                probe.begin = [NSDate date];
                NSURL *url = [NSURL URLWithString:[site stringByAppendingString:next]];
                if ([who isEqualToString:@"host"])
                    [view loadRequest:[NSURLRequest requestWithURL:url]];
                else
                    [view evaluateJavaScript:[NSString stringWithFormat:@"location.href = '%@'; 1", next] completionHandler:nil];
                [probe note:@"asked" in:view];
                spin(1.5);
                if ([next isEqualToString:@"/late"]) {
                    [probe note:@"stop" in:view];
                    [view stopLoading];
                    [probe note:@"stopped" in:view];
                }
                spin(1.5);
                [probe note:@"in the end" in:view];
                fflush(stdout);
                for (NSString *path in @[@"URL", @"loading"])
                    [view removeObserver:probe forKeyPath:path];
                [view removeFromSuperview];
            }
        }
    }
    return 0;
}
