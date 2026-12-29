// Does WebKit lose a load of html when several views load at once? No library, no Qt.
// probe <rounds> <base address>
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>

#include <signal.h>

static double now() { return NSProcessInfo.processInfo.systemUptime * 1000; }

@interface WKWebView (Probe)
@property (nonatomic, readonly) pid_t _webProcessIdentifier;
@end

@interface Watch : NSObject <WKNavigationDelegate>
@property (nonatomic) double asked, decided, started, finished;
@property (nonatomic, copy) NSString *end;
@end

@implementation Watch
- (void)webView:(WKWebView *)webView decidePolicyForNavigationAction:(WKNavigationAction *)action
    decisionHandler:(void (^)(WKNavigationActionPolicy))decide
{
    self.decided = now();
    decide(WKNavigationActionPolicyAllow);
}
- (void)webView:(WKWebView *)webView didStartProvisionalNavigation:(WKNavigation *)navigation { self.started = now(); }
- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation
{
    self.finished = now();
    self.end = @"finished";
}
- (void)webView:(WKWebView *)webView didFailNavigation:(WKNavigation *)navigation withError:(NSError *)error
{
    self.end = error.localizedDescription;
}
- (void)webView:(WKWebView *)webView didFailProvisionalNavigation:(WKNavigation *)navigation withError:(NSError *)error
{
    self.end = error.localizedDescription;
}
- (void)webViewWebContentProcessDidTerminate:(WKWebView *)webView { self.end = @"process gone"; }
@end

@interface Probe : NSObject <NSApplicationDelegate>
@property (nonatomic, strong) NSWindow *window;
@property (nonatomic, strong) NSArray<WKWebView *> *views;
@property (nonatomic, strong) NSArray<Watch *> *watches;
@property (nonatomic) int round, rounds, lost;
@property (nonatomic) double began, longest;
@property (nonatomic, copy) NSString *base;
@end

@implementation Probe

- (void)applicationDidFinishLaunching:(NSNotification *)notification
{
    self.window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 100, 900, 600) styleMask:NSWindowStyleMaskTitled
                                                backing:NSBackingStoreBuffered defer:NO];
    [self.window makeKeyAndOrderFront:nil];
    [self next];
}

- (WKWebsiteDataStore *)store:(int)index
{
    if (index == 2)
        return WKWebsiteDataStore.nonPersistentDataStore;
    NSString *name = index ? @"6F2B1D9A-3F57-4E0B-9E43-0C6C6A1F5B02" : @"6F2B1D9A-3F57-4E0B-9E43-0C6C6A1F5B01";
    return [WKWebsiteDataStore dataStoreForIdentifier:[[NSUUID alloc] initWithUUIDString:name]];
}

- (void)next
{
    for (WKWebView *view in self.views)
        [view removeFromSuperview];
    self.views = nil;
    if (self.round == self.rounds) {
        printf("RESULT %d of %d loads lost, longest load %.0f ms\n", self.lost, self.rounds * 3, self.longest);
        exit(0);
    }
    self.round++;
    NSMutableArray *views = [NSMutableArray array], *watches = [NSMutableArray array];
    for (int i = 0; i < 3; i++) {
        WKWebViewConfiguration *configuration = [[WKWebViewConfiguration alloc] init];
        configuration.websiteDataStore = [self store:i];
        WKWebView *view = [[WKWebView alloc] initWithFrame:NSMakeRect(300 * i, 0, 300, 600) configuration:configuration];
        Watch *watch = [[Watch alloc] init];
        view.navigationDelegate = watch;
        [self.window.contentView addSubview:view];
        [views addObject:view];
        [watches addObject:watch];
    }
    self.views = views;
    self.watches = watches;
    self.began = now();
    for (int i = 0; i < 3; i++) {
        self.watches[i].asked = now();
        [self.views[i] loadHTMLString:@"<!doctype html><title>page</title>html" baseURL:[NSURL URLWithString:self.base]];
    }
    [self performSelector:@selector(look) withObject:nil afterDelay:0.02];
}

- (void)look
{
    int left = 0;
    for (Watch *watch in self.watches)
        left += watch.end == nil;
    if (left && now() - self.began < 30000) {
        [self performSelector:@selector(look) withObject:nil afterDelay:0.02];
        return;
    }
    for (int i = 0; i < 3; i++) {
        Watch *watch = self.watches[i];
        if ([watch.end isEqualToString:@"finished"]) {
            self.longest = MAX(self.longest, watch.finished - watch.asked);
            continue;
        }
        self.lost++;
        const pid_t pid = self.views[i]._webProcessIdentifier;
        printf("LOST round %d view %d: end '%s', decided %.0f, started %.0f, progress %.2f, loading %d, process %d %s\n", self.round, i,
               watch.end.UTF8String ?: "none", watch.decided ? watch.decided - watch.asked : -1,
               watch.started ? watch.started - watch.asked : -1, self.views[i].estimatedProgress, self.views[i].loading, pid,
               pid && kill(pid, 0) == 0 ? "alive" : "gone");
        fflush(stdout);
        if (pid && self.lost <= 4)
            system([NSString stringWithFormat:@"sudo -n /usr/bin/sample %d 1 -mayDie 2>/dev/null | grep -v '^$' | head -70", pid].UTF8String);
    }
    if (self.round % 100 == 0) {
        printf("round %d, %d lost, longest %.0f ms\n", self.round, self.lost, self.longest);
        fflush(stdout);
    }
    [self performSelector:@selector(next) withObject:nil afterDelay:0];
}

@end

int main(int argc, char *argv[])
{
    @autoreleasepool {
        Probe *probe = [[Probe alloc] init];
        probe.rounds = argc > 1 ? atoi(argv[1]) : 10;
        probe.base = argc > 2 ? @(argv[2]) : @"https://storage-test.local/";
        NSApplication *app = NSApplication.sharedApplication;
        app.activationPolicy = NSApplicationActivationPolicyRegular;
        app.delegate = probe;
        [app run];
    }
    return 0;
}
