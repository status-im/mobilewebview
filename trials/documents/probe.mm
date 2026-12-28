// What WebKit tells and shows for a file of each kind, with rules that block the files of a page.
// clang++ -fobjc-arc -framework WebKit -framework AppKit probe.mm -o probe && ./probe <folder>
#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>

@interface Probe : NSObject <WKNavigationDelegate>
@property NSMutableArray<NSString *> *said;
@property WKContentRuleList *rules;
@property BOOL dropAtAnswer;
@property BOOL ended;
@end

@implementation Probe
- (void)webView:(WKWebView *)view didStartProvisionalNavigation:(WKNavigation *)n { [self.said addObject:@"start"]; }
- (void)webView:(WKWebView *)view didCommitNavigation:(WKNavigation *)n { [self.said addObject:@"commit"]; }
- (void)webView:(WKWebView *)view didFinishNavigation:(WKNavigation *)n { [self.said addObject:@"FINISH"]; self.ended = YES; }
- (void)webView:(WKWebView *)view didFailNavigation:(WKNavigation *)n withError:(NSError *)e
{
    [self.said addObject:[NSString stringWithFormat:@"FAIL(%@ %ld %@)", e.domain, (long)e.code, e.localizedDescription]];
    self.ended = YES;
}
- (void)webView:(WKWebView *)view didFailProvisionalNavigation:(WKNavigation *)n withError:(NSError *)e
{
    [self.said addObject:[NSString stringWithFormat:@"FAIL-EARLY(%@ %ld %@)", e.domain, (long)e.code, e.localizedDescription]];
    self.ended = YES;
}
- (void)webView:(WKWebView *)view decidePolicyForNavigationResponse:(WKNavigationResponse *)answer decisionHandler:(void (^)(WKNavigationResponsePolicy))decide
{
    [self.said addObject:[NSString stringWithFormat:@"answer(%@%@)", answer.response.MIMEType, answer.canShowMIMEType ? @"" : @", cannot show"]];
    if (self.dropAtAnswer && self.rules)
        [view.configuration.userContentController removeContentRuleList:self.rules];
    decide(answer.canShowMIMEType ? WKNavigationResponsePolicyAllow : WKNavigationResponsePolicyCancel);
}
@end

static void spin(double seconds, BOOL (^until)(void))
{
    NSDate *end = [NSDate dateWithTimeIntervalSinceNow:seconds];
    while (end.timeIntervalSinceNow > 0 && !(until && until()))
        [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
}

static WKContentRuleList *compiled(NSString *name, NSString *json)
{
    __block WKContentRuleList *list = nil;
    __block BOOL done = NO;
    [WKContentRuleListStore.defaultStore compileContentRuleListForIdentifier:name encodedContentRuleList:json
        completionHandler:^(WKContentRuleList *made, NSError *error) {
            if (error) printf("RULES %s: %s\n", name.UTF8String, error.description.UTF8String);
            list = made;
            done = YES;
        }];
    spin(20, ^{ return done; });
    return list;
}

static NSString *evaluated(WKWebView *view, NSString *script)
{
    __block NSString *text = @"(no answer)";
    __block BOOL done = NO;
    [view evaluateJavaScript:script completionHandler:^(id result, NSError *error) {
        text = error ? [@"error: " stringByAppendingString:error.localizedDescription] : [NSString stringWithFormat:@"%@", result];
        done = YES;
    }];
    spin(5, ^{ return done; });
    return text;
}

// The colour in the middle, and whether there is any green.
static NSString *colours(WKWebView *view)
{
    __block NSImage *picture = nil;
    __block BOOL done = NO;
    [view takeSnapshotWithConfiguration:nil completionHandler:^(NSImage *image, NSError *) { picture = image; done = YES; }];
    spin(5, ^{ return done; });
    if (!picture) return @"no picture";
    NSBitmapImageRep *bits = [NSBitmapImageRep imageRepWithData:picture.TIFFRepresentation];
    NSInteger green = 0, all = 0;
    for (NSInteger y = 0; y < bits.pixelsHigh; y += 4) {
        for (NSInteger x = 0; x < bits.pixelsWide; x += 4) {
            NSColor *c = [[bits colorAtX:x y:y] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
            ++all;
            green += c.greenComponent > c.redComponent + 0.15 && c.greenComponent > c.blueComponent + 0.15;
        }
    }
    return [NSString stringWithFormat:@"green %ld%%", (long)(all ? 100 * green / all : 0)];
}

static void look(NSWindow *window, NSURL *file, NSString *name, WKContentRuleList *rules, BOOL dropAtAnswer)
{
    @autoreleasepool {
        WKWebView *view = [[WKWebView alloc] initWithFrame:window.contentView.bounds configuration:[WKWebViewConfiguration new]];
        [window.contentView addSubview:view];
        Probe *probe = [Probe new];
        probe.said = [NSMutableArray array];
        probe.rules = rules;
        probe.dropAtAnswer = dropAtAnswer;
        view.navigationDelegate = probe;
        if (rules)
            [view.configuration.userContentController addContentRuleList:rules];
        [view loadFileURL:file allowingReadAccessToURL:file];
        spin(10, ^{ return probe.ended; });
        spin(1.5, nil);
        NSString *media = evaluated(view, @"(() => { const m = document.querySelector('video, audio');"
            "return m ? m.tagName + ' ' + m.duration + ' s, ready ' + m.readyState + ', error ' + (m.error && m.error.code) : 'none' })()");
        printf("%-12s %-22s %-14s media: %-45s loading %d  %s\n", file.lastPathComponent.UTF8String, name.UTF8String,
               colours(view).UTF8String, media.UTF8String, view.loading, [probe.said componentsJoinedByString:@" "].UTF8String);
        fflush(stdout);
        [view removeFromSuperview];
    }
}

int main(int, char **argv)
{
    @autoreleasepool {
        [NSApplication sharedApplication].activationPolicy = NSApplicationActivationPolicyRegular;
        NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(100, 100, 400, 400) styleMask:NSWindowStyleMaskTitled
                                                         backing:NSBackingStoreBuffered defer:NO];
        [window makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];

        NSArray *types = @[@"image", @"style-sheet", @"script", @"font", @"raw", @"svg-document", @"media", @"popup", @"ping", @"fetch",
                           @"websocket", @"other"];
        NSString *one = @"{\"trigger\": {\"url-filter\": \"^file:\", \"resource-type\": [\"%@\"]}, \"action\": {\"type\": \"block\"}}";
        NSString *frame = @"{\"trigger\": {\"url-filter\": \"^file:\", \"resource-type\": [\"document\"], \"load-context\": [\"child-frame\"]}, \"action\": {\"type\": \"block\"}}";
        NSMutableDictionary<NSString *, NSString *> *single = [NSMutableDictionary dictionary];
        for (NSString *type in types)
            single[type] = [NSString stringWithFormat:@"[%@]", [NSString stringWithFormat:one, type]];
        single[@"child-frame"] = [NSString stringWithFormat:@"[%@]", frame];
        NSString *all = [NSString stringWithFormat:@"[%@, %@]", [NSString stringWithFormat:one, [types componentsJoinedByString:@"\", \""]], frame];
        WKContentRuleList *own = compiled(@"probe-all", all);

        NSURL *folder = [NSURL fileURLWithPath:@(argv[1])].URLByResolvingSymlinksInPath;
        NSArray<NSURL *> *files = [[NSFileManager.defaultManager contentsOfDirectoryAtURL:folder includingPropertiesForKeys:nil options:0 error:nil]
            sortedArrayUsingComparator:^(NSURL *a, NSURL *b) { return [a.path compare:b.path]; }];
        for (NSURL *file in files) {
            look(window, file, @"no rules", nil, NO);
            look(window, file, @"rules", own, NO);
            look(window, file, @"rules till the answer", own, YES);
        }
        for (NSURL *file in files) {
            if (![@[@"page.pdf", @"sound.wav", @"film.mp4"] containsObject:file.lastPathComponent])
                continue;
            for (NSString *type in [single.allKeys sortedArrayUsingSelector:@selector(compare:)])
                look(window, file, [@"only " stringByAppendingString:type], compiled([@"probe-" stringByAppendingString:type], single[type]), NO);
        }
    }
    return 0;
}
