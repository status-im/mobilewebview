// Trial, not for the repository: what a zoom of 2 does to a page on iOS, by pageZoom and by CSS.
#import <UIKit/UIKit.h>
#import <WebKit/WebKit.h>

@interface Probe : UIResponder <UIApplicationDelegate, WKNavigationDelegate>
@property (nonatomic, strong) UIWindow *window;
@property (nonatomic, strong) WKWebView *web;
@property (nonatomic) BOOL loaded;
@end

static BOOL waitFor(double seconds, BOOL (^done)(void))
{
    NSDate *end = [NSDate dateWithTimeIntervalSinceNow:seconds];
    while (!done()) {
        if (end.timeIntervalSinceNow < 0)
            return NO;
        [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
    }
    return YES;
}

static void rest(double seconds)
{
    waitFor(seconds, ^{ return NO; });
}

static void say(NSString *text)
{
    printf("%s\n", text.UTF8String);
    fflush(stdout);
}

@implementation Probe

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation { self.loaded = YES; }
- (void)webView:(WKWebView *)webView didFailProvisionalNavigation:(WKNavigation *)navigation withError:(NSError *)error { say([@"FAILED " stringByAppendingString:error.description]); }
- (void)webViewWebContentProcessDidTerminate:(WKWebView *)webView { say(@"THE PROCESS OF THE PAGE HAS ENDED"); }

- (NSString *)script:(NSString *)script world:(WKContentWorld *)world
{
    __block NSString *answer = nil;
    void (^then)(id, NSError *) = ^(id result, NSError *error) { answer = [NSString stringWithFormat:@"%@", error ?: result]; };
    if (world)
        [self.web evaluateJavaScript:script inFrame:nil inContentWorld:world completionHandler:then];
    else
        [self.web evaluateJavaScript:script completionHandler:then];
    NSDate *start = NSDate.date;
    if (!waitFor(20, ^BOOL { return answer != nil; }))
        return @"NO ANSWER IN 20 s";
    const double took = -start.timeIntervalSinceNow;
    return took < 1 ? answer : [answer stringByAppendingFormat:@" (after %.1f s)", took];
}

// The width of the black box on the picture of the page, in points.
- (double)widthOnScreen
{
    __block UIImage *image = nil;
    __block BOOL done = NO;
    WKSnapshotConfiguration *how = [[WKSnapshotConfiguration alloc] init];
    how.afterScreenUpdates = YES;
    [self.web takeSnapshotWithConfiguration:how completionHandler:^(UIImage *picture, NSError *error) { image = picture; done = YES; }];
    waitFor(20, ^BOOL { return done; });
    if (!image)
        return -1;
    const size_t width = CGImageGetWidth(image.CGImage), height = CGImageGetHeight(image.CGImage);
    NSMutableData *pixels = [NSMutableData dataWithLength:width * height * 4];
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGContextRef context = CGBitmapContextCreate(pixels.mutableBytes, width, height, 8, width * 4, space, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGContextDrawImage(context, CGRectMake(0, 0, width, height), image.CGImage);
    const unsigned char *all = pixels.bytes;
    size_t most = 0;
    for (size_t y = 0; y < height; ++y) {
        size_t black = 0;
        for (size_t x = 0; x < width; ++x) {
            const unsigned char *one = all + (y * width + x) * 4;
            black += one[0] > 200 && one[1] < 60 && one[2] < 60;
        }
        most = MAX(most, black);
    }
    CGContextRelease(context);
    CGColorSpaceRelease(space);
    return most * self.web.bounds.size.width / width;
}

- (void)tell:(NSString *)what
{
    rest(0.7);
    NSString *numbers = [self script:@"JSON.stringify({body: document.body.offsetWidth, inner: innerWidth, html: document.documentElement.clientWidth,"
                                      " box: document.getElementById('box').getBoundingClientRect().width, boxOffset: document.getElementById('box').offsetWidth,"
                                      " scale: visualViewport.scale, lines: Math.round(document.getElementById('text').getBoundingClientRect().height)})" world:nil];
    say([NSString stringWithFormat:@"    %-26s box of 50 is %5.1f points wide, %@", what.UTF8String, self.widthOnScreen, numbers]);
}

- (void)load:(NSString *)head at:(NSString *)address
{
    self.loaded = NO;
    NSString *page = [NSString stringWithFormat:@"<!doctype html><html><head>%@</head><body style='margin:0'><div id=box style='width:50px;height:50px;background:#f00'></div>"
                                                 "<div id=text>one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen seventeen eighteen</div></body></html>", head];
    [self.web loadHTMLString:page baseURL:[NSURL URLWithString:address]];
    if (!waitFor(60, ^BOOL { return self.loaded; }))
        say(@"NOT LOADED IN 60 s");
}

- (void)zoom:(double)factor byStyle:(BOOL)style
{
    if (style)
        [self script:[NSString stringWithFormat:@"document.documentElement.style.zoom = '%f'", factor] world:nil];
    else
        self.web.pageZoom = factor;
}

- (void)go
{
    say([NSString stringWithFormat:@"### iOS %@", UIDevice.currentDevice.systemVersion]);
    WKWebViewConfiguration *configuration = [[WKWebViewConfiguration alloc] init];
    configuration.websiteDataStore = WKWebsiteDataStore.nonPersistentDataStore;
    self.web = [[WKWebView alloc] initWithFrame:CGRectMake(0, 60, 320, 240) configuration:configuration];
    self.web.navigationDelegate = self;
    [self.window.rootViewController.view addSubview:self.web];

    [self load:@"" at:@"https://one.example/"];
    say([@"a script gives " stringByAppendingString:[self script:@"1 + 1" world:nil]]);
    say([@"a script in the world of the page gives " stringByAppendingString:[self script:@"1 + 1" world:WKContentWorld.pageWorld]]);
    say([@"a script in a world of its own gives " stringByAppendingString:[self script:@"1 + 1" world:[WKContentWorld worldWithName:@"own"]]]);

    for (NSString *head in @[ @"", @"<meta name=viewport content='width=device-width, initial-scale=1'>" ]) {
        for (NSNumber *style in @[ @NO, @YES ]) {
            say([NSString stringWithFormat:@"%@, %@", head.length ? @"page for phones" : @"page without a viewport", style.boolValue ? @"zoom by CSS" : @"pageZoom"]);
            [self load:head at:@"https://one.example/"];
            [self tell:@"at 1"];
            [self zoom:2 byStyle:style.boolValue];
            [self tell:@"at 2"];
            [self load:head at:@"https://two.example/"];
            [self tell:@"next page"];
            [self zoom:0.5 byStyle:style.boolValue];
            [self tell:@"at 0.5"];
            [self zoom:1 byStyle:style.boolValue];
            [self tell:@"at 1 again"];
        }
    }
    say(@"DONE");
    exit(0);
}

- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options
{
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = [[UIViewController alloc] init];
    self.window.rootViewController.view.backgroundColor = UIColor.whiteColor;
    [self.window makeKeyAndVisible];
    [self performSelector:@selector(go) withObject:nil afterDelay:1];
    return YES;
}

@end

int main(int argc, char *argv[])
{
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, @"Probe");
    }
}
