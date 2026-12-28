// What WKDownload tells when a paused download is resumed and the server answers in some way.
#import <WebKit/WebKit.h>
#import <TargetConditionals.h>
#if TARGET_OS_IPHONE
#import <UIKit/UIKit.h>
#else
#import <AppKit/AppKit.h>
#endif
#include <sys/stat.h>

static const int64_t kTotal = 400000;
static char oldAt(uint32_t i) { return 65 + ((uint32_t)(i * 2654435761u) >> 13) % 26; }
static char newAt(uint32_t i) { return 97 + ((uint32_t)(i * 2654435761u) >> 13) % 26; }

@interface Probe : NSObject <WKDownloadDelegate, WKNavigationDelegate>
@property (strong) NSMutableArray<NSString *> *left;
@property (strong) NSString *base, *dir, *name, *path;
@property (strong) WKWebView *view;
@property (strong) WKDownload *download;
@property (strong) NSProgress *watched;
@property (assign) CFAbsoluteTime began;
@property (assign) int phase, seen, run, ended, pausesLeft;
@property (assign) int64_t size, firstSize;
@property (strong) NSData *first;
@property (assign) ino_t inode;
@property (assign) BOOL busy;
@end

@implementation Probe

- (void)say:(NSString *)text
{
    fprintf(stderr, "  %6.0f ms  %s\n", (CFAbsoluteTimeGetCurrent() - self.began) * 1000, text.UTF8String);
}

- (NSString *)fileNow
{
    struct stat st;
    if (lstat(self.path.fileSystemRepresentation, &st) != 0)
        return @"no file";
    NSData *data = [NSData dataWithContentsOfFile:self.path];
    const char *bytes = (const char *)data.bytes;
    int64_t oldOnes = 0, newOnes = 0;
    while (oldOnes < (int64_t)data.length && oldOnes < kTotal && bytes[oldOnes] == oldAt((uint32_t)oldOnes)) oldOnes++;
    while (newOnes < (int64_t)data.length && bytes[newOnes] == newAt((uint32_t)newOnes)) newOnes++;
    return [NSString stringWithFormat:@"file %lld bytes, %@inode, old version right up to %lld, new one up to %lld%@",
            (long long)st.st_size, self.inode && st.st_ino == self.inode ? @"same " : @"other ", oldOnes, newOnes,
            data.length < 100 ? [@", text " stringByAppendingString:[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] ?: @"?"] : @""];
}

- (NSArray<NSString *> *)answers
{
    return [[self.name componentsSeparatedByString:@"/"][1] componentsSeparatedByString:@"+"];
}

- (NSString *)part:(NSUInteger)n
{
    NSArray<NSString *> *parts = [self.name componentsSeparatedByString:@"/"];
    return parts.count > n ? parts[n] : @"";
}

// Whether the answer to the last request brings nothing to wait for
- (BOOL)answerIsEmpty
{
    const NSInteger now = (NSInteger)[self answers].count - self.pausesLeft - 1;
    NSString *how = now >= 0 ? [self answers][now] : [self part:0];
    return [how isEqualToString:@"silent"] || [how isEqualToString:@"hold"];
}

- (void)next
{
#if TARGET_OS_IPHONE
    [self.view removeFromSuperview];
#endif
    self.run++;
    self.busy = NO;
    [self unwatch];
    self.download = nil;
    if (self.left.count == 0) {
        fprintf(stderr, "DONE\n");
        exit(0);
    }
    self.name = self.left.firstObject;
    [self.left removeObjectAtIndex:0];
    self.began = CFAbsoluteTimeGetCurrent();
    self.phase = 0;
    self.inode = 0;
    self.first = nil;
    // "part+rest" is two pauses: how each next request is answered
    self.pausesLeft = (int)[self answers].count;
    self.path = [self.dir stringByAppendingPathComponent:[NSString stringWithFormat:@"file-%d.bin", self.run]];
    unlink(self.path.fileSystemRepresentation);
    fprintf(stderr, "== %s\n", self.name.UTF8String);
    WKWebViewConfiguration *configuration = [WKWebViewConfiguration new];
    configuration.websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    self.view = [[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 240) configuration:configuration];
    self.view.navigationDelegate = self;
#if TARGET_OS_IPHONE
    // Out of a window the network process of WebKit is put to sleep
    [UIApplication.sharedApplication.delegate.window.rootViewController.view addSubview:self.view];
#endif
    [self.view loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[self.base stringByAppendingString:@"/page"]]]];
    const int run = self.run;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 25 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        if (run == self.run) {
            [self say:[@"TIMEOUT, " stringByAppendingString:[self fileNow]]];
            [self next];
        }
    });
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation
{
    if (self.phase != 0)
        return;
    self.phase = 1;
    NSURL *url = [NSURL URLWithString:[NSString stringWithFormat:@"%@/f/%@/%u", self.base, self.name, arc4random()]];
    const int run = self.run;
    [webView startDownloadUsingRequest:[NSURLRequest requestWithURL:url] completionHandler:^(WKDownload *download) {
        if (run == self.run)
            [self watch:download];
    }];
}

// What there is to read in the resume data
- (void)dump:(NSData *)data plist:(NSDictionary *)plist
{
    [self say:[NSString stringWithFormat:@"data %lu bytes, begin with %@", (unsigned long)data.length,
               [data subdataWithRange:NSMakeRange(0, MIN(16, data.length))]]];
    [self say:[NSString stringWithFormat:@"keys %@", [plist.allKeys componentsJoinedByString:@", "]]];
    for (id one in plist[@"$objects"])
        fprintf(stderr, "            %s\n", [[one description] stringByReplacingOccurrencesOfString:@"\n" withString:@" "].UTF8String);
    if (!plist[@"$objects"])
        fprintf(stderr, "            %s\n", plist.description.UTF8String);
}

- (void)watch:(WKDownload *)download
{
    [self unwatch];
    self.download = download;
    self.seen = 0;
    download.delegate = self;
    self.watched = download.progress;
    [self say:[NSString stringWithFormat:@"download, progress %lld of %lld", (long long)self.watched.completedUnitCount, (long long)self.watched.totalUnitCount]];
    [self.watched addObserver:self forKeyPath:@"completedUnitCount" options:NSKeyValueObservingOptionNew context:nil];
}

- (void)unwatch
{
    [self.watched removeObserver:self forKeyPath:@"completedUnitCount"];
    self.watched = nil;
}

- (void)observeValueForKeyPath:(NSString *)keyPath ofObject:(id)object change:(NSDictionary *)change context:(void *)context
{
    NSProgress *progress = object;
    if (++self.seen <= 3)
        [self say:[NSString stringWithFormat:@"progress %lld of %lld", (long long)progress.completedUnitCount, (long long)progress.totalUnitCount]];
}

- (void)download:(WKDownload *)download decideDestinationUsingResponse:(NSURLResponse *)response
    suggestedFilename:(NSString *)name completionHandler:(void (^)(NSURL *))completionHandler
{
    NSHTTPURLResponse *http = (NSHTTPURLResponse *)response;
    [self say:[NSString stringWithFormat:@"asks for the path (part %d): status %ld, expected %lld, Content-Length %@, encoding %@", self.phase,
               (long)http.statusCode, (long long)response.expectedContentLength, [http valueForHTTPHeaderField:@"Content-Length"],
               [http valueForHTTPHeaderField:@"Content-Encoding"]]];
    if ([self.name hasSuffix:@"/nil"]) {
        completionHandler(nil);
        return;
    }
    completionHandler([NSURL fileURLWithPath:self.path]);
    [self pauseWhenQuiet:-1 since:CFAbsoluteTimeGetCurrent() run:self.run];
}

// The server sends a part and holds; so pause once the file has not grown for 300 ms
- (void)pauseWhenQuiet:(int64_t)before since:(CFAbsoluteTime)since run:(int)run
{
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 20 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        if (run != self.run || self.pausesLeft == 0 || self.ended == run)
            return;
        struct stat st;
        const int64_t size = lstat(self.path.fileSystemRepresentation, &st) == 0 ? (int64_t)st.st_size : -1;
        if (size != before || size < 0 || (self.phase == 2 && self.seen == 0 && ![self answerIsEmpty])) {
            [self pauseWhenQuiet:size since:CFAbsoluteTimeGetCurrent() run:run];
            return;
        }
        if (CFAbsoluteTimeGetCurrent() - since < 0.3) {
            [self pauseWhenQuiet:size since:since run:run];
            return;
        }
        self.phase = 2;
        self.pausesLeft--;
        self.inode = st.st_ino;
        [self say:[NSString stringWithFormat:@"pause at %lld bytes, progress %lld of %lld", size,
                   (long long)self.watched.completedUnitCount, (long long)self.watched.totalUnitCount]];
        [self.download cancel:^(NSData *data) {
            NSDictionary *plist = data ? [NSPropertyListSerialization propertyListWithData:data options:0 format:nil error:nil] : nil;
            [self say:[NSString stringWithFormat:@"resume data: %@; received %@, %@", data ? @"yes" : @"NO",
                       plist[@"NSURLSessionResumeBytesReceived"], [self fileNow]]];
            if (!data && (!self.first || [[self part:3] isEqualToString:@"newest"])) {
                [self say:@"FAILED no data"];
                [self next];
                return;
            }
            NSString *during = [self part:2], *mode = [self part:3];
            if ([during isEqualToString:@"dump"])
                [self dump:data plist:plist];
            if (!self.first) {
                self.first = data;
                self.firstSize = size;
            }
            const char *file = self.path.fileSystemRepresentation;
            if ([during isEqualToString:@"rm"] || [during isEqualToString:@"swap"])
                unlink(file);
            if ([during isEqualToString:@"swap"])
                [[@"0123456789" dataUsingEncoding:NSUTF8StringEncoding] writeToFile:self.path atomically:NO];
            if ([during isEqualToString:@"cut"])
                truncate(file, 100000);
            if ([during isEqualToString:@"grow"])
                truncate(file, 250000);
            if ([mode isEqualToString:@"cut"])
                truncate(file, self.firstSize);
            if (during.length || [mode isEqualToString:@"cut"])
                [self say:[@"meanwhile: " stringByAppendingString:[self fileNow]]];
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 700 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
                [self say:@"resume"];
                [self.view resumeDownloadFromResumeData:[mode isEqualToString:@"newest"] ? data : self.first completionHandler:^(WKDownload *download) {
                    if (run == self.run) {
                        [self watch:download];
                        [self pauseWhenQuiet:-1 since:CFAbsoluteTimeGetCurrent() run:run];
                    } else
                        fprintf(stderr, "  late download of an earlier run\n");
                }];
            });
        }];
    });
}

- (void)download:(WKDownload *)download willPerformHTTPRedirection:(NSHTTPURLResponse *)response
    newRequest:(NSURLRequest *)request decisionHandler:(void (^)(WKDownloadRedirectPolicy))decisionHandler
{
    [self say:[NSString stringWithFormat:@"redirect %ld to %@", (long)response.statusCode, request.URL]];
    decisionHandler(WKDownloadRedirectPolicyAllow);
}

- (void)download:(WKDownload *)download didReceiveAuthenticationChallenge:(NSURLAuthenticationChallenge *)challenge
    completionHandler:(void (^)(NSURLSessionAuthChallengeDisposition, NSURLCredential *))completionHandler
{
    [self say:[NSString stringWithFormat:@"challenge %@", challenge.protectionSpace.authenticationMethod]];
    completionHandler(NSURLSessionAuthChallengeRejectProtectionSpace, nil);
}

- (void)end:(NSString *)how
{
    if (self.ended == self.run)
        return;
    self.ended = self.run;
    [self say:[NSString stringWithFormat:@"%@ (progress %lld of %lld, %d times), %@", how, (long long)self.watched.completedUnitCount,
               (long long)self.watched.totalUnitCount, self.seen, [self fileNow]]];
    const int run = self.run;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 300 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        if (run != self.run)
            return;
        [self say:[@"later: " stringByAppendingString:[self fileNow]]];
        [self next];
    });
}

- (void)downloadDidFinish:(WKDownload *)download { [self end:@"FINISHED"]; }

- (void)download:(WKDownload *)download didFailWithError:(NSError *)error resumeData:(NSData *)resumeData
{
    [self end:[NSString stringWithFormat:@"FAILED %@ %ld %@, resume data %@", error.domain, (long)error.code, error.localizedDescription, resumeData ? @"yes" : @"no"]];
}

@end

static Probe *probe;

static void begin(void)
{
    NSArray<NSString *> *arguments = NSProcessInfo.processInfo.arguments;
    probe = [Probe new];
    probe.base = arguments[1];
    probe.dir = [NSTemporaryDirectory() stringByAppendingPathComponent:@"refused"];
    [NSFileManager.defaultManager createDirectoryAtPath:probe.dir withIntermediateDirectories:YES attributes:nil error:nil];
    probe.left = [[arguments subarrayWithRange:NSMakeRange(2, arguments.count - 2)] mutableCopy];
    fprintf(stderr, "%s\n", NSProcessInfo.processInfo.operatingSystemVersionString.UTF8String);
    [probe next];
}

#if TARGET_OS_IPHONE
@interface AppDelegate : UIResponder <UIApplicationDelegate>
@property (strong) UIWindow *window;
@end
@implementation AppDelegate
- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options
{
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = [UIViewController new];
    [self.window makeKeyAndVisible];
    begin();
    return YES;
}
@end
int main(int argc, char **argv)
{
    @autoreleasepool { return UIApplicationMain(argc, argv, nil, NSStringFromClass(AppDelegate.class)); }
}
#else
int main(int argc, char **argv)
{
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
        dispatch_async(dispatch_get_main_queue(), ^{ begin(); });
        [NSApp run];
    }
    return 0;
}
#endif
