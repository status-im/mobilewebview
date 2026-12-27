#include "downloaddelegate.h"
#include "MobileWebView/mobilewebviewbackend.h"
#include "MobileWebView/mobilewebviewdownload.h"

#if defined(Q_OS_MACOS) || defined(Q_OS_IOS)

#import <Foundation/Foundation.h>
#include <QMetaObject>
#include <QPointer>
#include <QUrl>
#include <sys/stat.h>
#include <unistd.h>

namespace {

QString qStringFromNS(NSString *value)
{
    return value ? QString::fromNSString(value) : QString();
}

bool isUnsupportedScheme(NSURL *url)
{
    NSString *scheme = url.scheme.lowercaseString;
    return [scheme isEqualToString:@"blob"] || [scheme isEqualToString:@"data"];
}

/// Paths of the files that downloads own until they end, across all views.
NSMutableSet<NSString *> *ownedPaths()
{
    static NSMutableSet<NSString *> *paths = [[NSMutableSet alloc] init];
    return paths;
}

} // namespace

/// Per-download state: active WKDownload, destination handoff, pause resumeData, file on disk.
@interface MWVDownloadEntry : NSObject
@property (nonatomic, retain) WKDownload *download; // WebKit lets go of a stopped one
@property (nonatomic, copy) void (^destinationHandler)(NSURL *_Nullable);
@property (nonatomic, copy) NSString *pendingPath;
@property (nonatomic, copy) NSData *resumeData;
@property (nonatomic, assign) BOOL pausing;
/// Host called resume() before WK cancel finished providing resumeData.
@property (nonatomic, assign) BOOL resumeWhenReady;
@property (nonatomic, assign) WKWebView *pendingResumeWebView;
@property (nonatomic, assign) BOOL observingProgress;
@property (nonatomic, assign) DownloadDelegate *observer;
/// Path of the file WebKit makes for this download; nil when the file is not its own.
@property (nonatomic, copy) NSString *ownPath;
/// Its inode at the last pause: another file may take its place before the resume.
@property (nonatomic, assign) ino_t pausedInode;
@property (nonatomic, assign) int64_t pausedSize;
/// Where it was, once it is removed.
@property (nonatomic, copy) NSString *removedPath;
/// Status of the first answer when it is an error, 0 otherwise.
@property (nonatomic, assign) NSInteger httpError;
/// Size of the whole file as in the first answer, -1 when it is not there.
@property (nonatomic, assign) int64_t expectedSize;
@property (nonatomic, assign) BOOL resumed;

- (void)detachActive; // drop WKDownload + handler + pending; keep resumeData
- (void)destroy;      // detachActive + wipe resumeData; the file stays
- (void)noteResponse:(NSURLResponse *)response;
/// Gives WebKit the path once both are there: its question and the host's answer.
/// Returns why there will be no file, nil when there will be one.
- (NSError *)answerDestination;
- (void)noteFileOnPause;
- (void)noteFileOnResume;
/// WebKit does not tell how the server answered a resume and finishes with
/// whatever came, such as an error page in place of the file.
- (BOOL)fileIsWhole;
- (void)disownFile;
- (void)removeFile;
/// Cancels the download and removes its file.
- (void)discard:(WKDownload *)download;
@end

@implementation MWVDownloadEntry

- (void)detachActive
{
    if (self.download && self.observingProgress && self.observer) {
        @try {
            [self.download.progress removeObserver:self.observer
                                        forKeyPath:@"completedUnitCount"];
        } @catch (NSException *) {
        }
        self.observingProgress = NO;
    }
    self.download = nil;
    if (self.destinationHandler) {
        self.destinationHandler = nil;
    }
    self.pendingPath = nil;
    // Keep pausing / resumeWhenReady / resumeData — pause finalizer clears them
    // after WK cancel + didFailWithError have had a chance to deliver resumeData.
}

- (void)destroy
{
    [self detachActive];
    self.resumeData = nil;
    self.resumeWhenReady = NO;
    self.pendingResumeWebView = nil;
}

- (void)noteResponse:(NSURLResponse *)response
{
    self.expectedSize = response.expectedContentLength;
    if (![response isKindOfClass:[NSHTTPURLResponse class]])
        return;
    NSHTTPURLResponse *http = (NSHTTPURLResponse *)response;
    if ([http valueForHTTPHeaderField:@"Content-Encoding"])
        self.expectedSize = -1; // that was the size of the compressed file
    if (http.statusCode < 200 || http.statusCode >= 300)
        self.httpError = http.statusCode;
}

- (NSError *)answerDestination
{
    if (!self.destinationHandler || self.pendingPath.length == 0)
        return nil;

    void (^completion)(NSURL *) = [self.destinationHandler retain];
    NSString *path = [self.pendingPath retain];
    self.destinationHandler = nil;
    self.pendingPath = nil;

    // WebKit refuses a path where a file is. It would let two downloads race for
    // the same path, so the second one is refused here, with the same outcome.
    NSURL *url = nil;
    NSString *refusal = nil;
    struct stat st;
    if (self.httpError) {
        refusal = [NSString stringWithFormat:@"HTTP %ld", (long)self.httpError];
    } else if ([ownedPaths() containsObject:path]) {
        refusal = @"Another download has this path";
    } else {
        url = [NSURL fileURLWithPath:path];
        if (lstat(path.fileSystemRepresentation, &st) != 0) {
            self.ownPath = path;
            [ownedPaths() addObject:path];
        }
    }
    completion(url);
    [completion release];
    [path release];
    return refusal ? [NSError errorWithDomain:NSURLErrorDomain
                                         code:NSURLErrorCancelled
                                     userInfo:@{NSLocalizedDescriptionKey : refusal}]
                   : nil;
}

- (void)disownFile
{
    if (self.ownPath)
        [ownedPaths() removeObject:self.ownPath];
    self.ownPath = nil;
}

- (void)noteFileOnPause
{
    struct stat st;
    if (self.ownPath && lstat(self.ownPath.fileSystemRepresentation, &st) == 0) {
        self.pausedInode = st.st_ino;
        self.pausedSize = MAX(self.pausedSize, st.st_size);
    }
}

- (void)noteFileOnResume
{
    struct stat st;
    self.resumed = YES;
    if (self.ownPath && lstat(self.ownPath.fileSystemRepresentation, &st) != 0)
        self.pausedInode = 0; // WebKit makes the file anew
}

- (BOOL)fileIsWhole
{
    if (!self.resumed)
        return YES;
    struct stat st;
    if (!self.ownPath || lstat(self.ownPath.fileSystemRepresentation, &st) != 0)
        return NO;
    return self.expectedSize < 0 ? st.st_size >= self.pausedSize : st.st_size == self.expectedSize;
}

- (void)removeFile
{
    struct stat st;
    if (self.ownPath && lstat(self.ownPath.fileSystemRepresentation, &st) == 0
        && (!self.pausedInode || self.pausedInode == st.st_ino)) {
        unlink(self.ownPath.fileSystemRepresentation);
        self.removedPath = self.ownPath;
    }
    [self disownFile];
}

- (void)discard:(WKDownload *)download
{
    download.delegate = nil; // or WebKit may still ask for the path
    [self discard:download looksLeft:500];
}

- (void)discard:(WKDownload *)download looksLeft:(int)looksLeft
{
    // WebKit makes the file a moment after it was given the path, and does so for
    // a cancelled download too. So cancel once it is there, or after five seconds.
    struct stat st;
    if (download && self.ownPath && looksLeft > 0
        && lstat(self.ownPath.fileSystemRepresentation, &st) != 0) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_MSEC),
                       dispatch_get_main_queue(), ^{
            [self discard:download looksLeft:looksLeft - 1];
        });
        return;
    }
    [self removeFile];
    [download cancel:^(NSData *) {
        // A resume may have made it once more
        if (self.removedPath && ![ownedPaths() containsObject:self.removedPath])
            unlink(self.removedPath.fileSystemRepresentation);
    }];
}

- (void)dealloc
{
    [self destroy];
    [self disownFile];
    self.removedPath = nil;
    [super dealloc];
}

@end

@interface DownloadDelegate ()
@property (nonatomic, strong) NSMutableDictionary<NSNumber *, MWVDownloadEntry *> *entriesById;
@property (nonatomic, strong) NSMapTable<WKDownload *, NSNumber *> *idsByDownload;
@end

@implementation DownloadDelegate

- (instancetype)init
{
    self = [super init];
    if (self) {
        _entriesById = [[NSMutableDictionary alloc] init];
        _idsByDownload = [[NSMapTable alloc] initWithKeyOptions:NSPointerFunctionsWeakMemory
                                                   valueOptions:NSPointerFunctionsStrongMemory
                                                       capacity:0];
    }
    return self;
}

- (void)dealloc
{
    [self cancelAll];
    [_entriesById release];
    _entriesById = nil;
    [_idsByDownload release];
    _idsByDownload = nil;
    [super dealloc];
}

- (MWVDownloadEntry *)entryForId:(uint64_t)downloadId create:(BOOL)create
{
    NSNumber *key = @(downloadId);
    MWVDownloadEntry *entry = self.entriesById[key];
    if (!entry && create) {
        entry = [[MWVDownloadEntry alloc] init];
        entry.observer = self;
        self.entriesById[key] = entry;
        [entry release];
        entry = self.entriesById[key];
    }
    return entry;
}

- (void)destroyEntryId:(uint64_t)downloadId
{
    NSNumber *key = @(downloadId);
    MWVDownloadEntry *entry = self.entriesById[key];
    if (!entry)
        return;
    if (entry.download)
        [self.idsByDownload removeObjectForKey:entry.download];
    [entry destroy];
    [self.entriesById removeObjectForKey:key];
}

- (void)detachActiveForId:(uint64_t)downloadId
{
    MWVDownloadEntry *entry = self.entriesById[@(downloadId)];
    if (entry.download)
        [self.idsByDownload removeObjectForKey:entry.download];
    [entry detachActive];
}

- (void)forgetDownloadId:(uint64_t)downloadId
{
    [self destroyEntryId:downloadId];
}

- (void)observeProgressForDownload:(WKDownload *)download downloadId:(uint64_t)downloadId
{
    if (!download.progress)
        return;
    MWVDownloadEntry *entry = [self entryForId:downloadId create:NO];
    if (!entry)
        return;
    [download.progress addObserver:self
                        forKeyPath:@"completedUnitCount"
                           options:NSKeyValueObservingOptionNew
                           context:(void *)(uintptr_t)downloadId];
    entry.observingProgress = YES;
}

- (void)observeValueForKeyPath:(NSString *)keyPath
                      ofObject:(id)object
                        change:(NSDictionary *)change
                       context:(void *)context
{
    Q_UNUSED(change);
    if (![keyPath isEqualToString:@"completedUnitCount"] || ![object isKindOfClass:[NSProgress class]])
        return;

    const uint64_t downloadId = (uint64_t)(uintptr_t)context;
    NSProgress *progress = (NSProgress *)object;
    const qint64 received = static_cast<qint64>(progress.completedUnitCount);
    const qint64 total = progress.totalUnitCount > 0
        ? static_cast<qint64>(progress.totalUnitCount)
        : -1;

    MobileWebViewBackend *owner = self.owner;
    if (!owner)
        return;
    QPointer<MobileWebViewBackend> guard(owner);
    QMetaObject::invokeMethod(owner, [guard, downloadId, received, total]() {
        if (guard)
            guard->reportDownloadProgress(downloadId, received, total);
    }, Qt::QueuedConnection);
}

- (void)registerDownload:(WKDownload *)download downloadId:(uint64_t)downloadId
{
    MWVDownloadEntry *entry = [self entryForId:downloadId create:YES];
    entry.download = download;
    [self.idsByDownload setObject:@(downloadId) forKey:download];
    [self observeProgressForDownload:download downloadId:downloadId];
}

- (void)attachDownload:(WKDownload *)download
{
    if (!download || !self.owner)
        return;

    NSURL *url = download.originalRequest.URL;
    // Reject blob:/data: WKDownload attachments — Inline Download script owns those.
    if (!url || isUnsupportedScheme(url)) {
        [download cancel:^(NSData *) {}];
        return;
    }

    download.delegate = self;
}

- (BOOL)provideDestinationPath:(NSString *)path forDownloadId:(uint64_t)downloadId
{
    if (path.length == 0)
        return NO;

    MWVDownloadEntry *entry = [self entryForId:downloadId create:NO];
    if (!entry || (!entry.download && !entry.destinationHandler)) {
        // Unknown id — caller should start an explicit WKDownload (downloadUrl).
        return NO;
    }

    entry.pendingPath = path;
    [self answerDestinationForEntry:entry];
    return YES;
}

- (void)answerDestinationForEntry:(MWVDownloadEntry *)entry
{
    // Told here: WebKit may stay silent about a download without a path
    NSError *refusal = [entry answerDestination];
    if (refusal)
        [self download:entry.download didFailWithError:refusal resumeData:nil];
}

- (void)startExplicitDownloadWithURL:(NSURL *)url
                          downloadId:(uint64_t)downloadId
                     destinationPath:(NSString *)path
                             webView:(WKWebView *)webView
{
    auto fail = ^(MobileWebViewBackend *owner) {
        if (!owner)
            return;
        QPointer<MobileWebViewBackend> guard(owner);
        QMetaObject::invokeMethod(owner, [guard, downloadId]() {
            if (guard)
                guard->reportDownloadFinished(downloadId, false,
                                              QStringLiteral("Failed to start download"));
        }, Qt::QueuedConnection);
    };

    if (!webView || !url || path.length == 0) {
        fail(self.owner);
        return;
    }

    MWVDownloadEntry *entry = [self entryForId:downloadId create:YES];
    entry.pendingPath = path;

    NSURLRequest *request = [NSURLRequest requestWithURL:url];
    [webView startDownloadUsingRequest:request completionHandler:^(WKDownload *download) {
        if (!download) {
            fail(self.owner);
            return;
        }
        if (![self entryForId:downloadId create:NO]) {
            [entry discard:download]; // cancelled meanwhile
            return;
        }
        download.delegate = self;
        [self registerDownload:download downloadId:downloadId];
    }];
}

- (void)cancelDownloadId:(uint64_t)downloadId
{
    MWVDownloadEntry *entry = [self entryForId:downloadId create:NO];
    if (!entry) {
        [self destroyEntryId:downloadId];
        return;
    }

    if (entry.destinationHandler) {
        void (^completion)(NSURL *) = [entry.destinationHandler retain];
        entry.destinationHandler = nil;
        completion(nil);
        [completion release];
    }
    [entry discard:entry.download];
    [self destroyEntryId:downloadId];
}

- (void)pauseDownloadId:(uint64_t)downloadId
{
    NSNumber *key = @(downloadId);
    MWVDownloadEntry *entry = self.entriesById[key];
    if (!entry || !entry.download) {
        // Still Requested (destination handler pending) — release like cancel.
        if (entry && entry.destinationHandler) {
            void (^completion)(NSURL *) = [entry.destinationHandler retain];
            entry.destinationHandler = nil;
            completion(nil);
            [completion release];
        }
        return;
    }

    entry.pausing = YES;
    [entry noteFileOnPause];
    WKDownload *download = entry.download;
    [download cancel:^(NSData *resumeData) {
        MWVDownloadEntry *paused = self.entriesById[key];
        if (!paused)
            return;
        if (resumeData)
            paused.resumeData = resumeData;

        // Do NOT detach yet — didFailWithError:resumeData: looks up the WKDownload
        // in idsByDownload and is where resumeData usually arrives.
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.5 * NSEC_PER_SEC)),
                       dispatch_get_main_queue(), ^{
            MWVDownloadEntry *entry = self.entriesById[key];
            if (!entry || !entry.pausing)
                return;
            const BOOL wantResume = entry.resumeWhenReady;
            WKWebView *resumeWebView = entry.pendingResumeWebView;
            entry.resumeWhenReady = NO;
            entry.pendingResumeWebView = nil;
            entry.pausing = NO;
            if (entry.download)
                [self detachActiveForId:downloadId];
            if (wantResume) {
                [self resumeDownloadId:downloadId webView:resumeWebView];
                return;
            }
            if (!entry.resumeData) {
                [entry removeFile];
                MobileWebViewBackend *owner = self.owner;
                if (!owner)
                    return;
                QPointer<MobileWebViewBackend> guard(owner);
                QMetaObject::invokeMethod(owner, [guard, downloadId]() {
                    if (guard)
                        guard->reportDownloadFinished(
                            downloadId, false,
                            QStringLiteral("Pause not supported (no resume data)"));
                }, Qt::QueuedConnection);
            }
        });
    }];
}

- (void)resumeDownloadId:(uint64_t)downloadId webView:(WKWebView *)webView
{
    NSNumber *key = @(downloadId);
    MWVDownloadEntry *entry = self.entriesById[key];
    auto fail = ^(MobileWebViewBackend *owner, const QString &message) {
        [self cancelDownloadId:downloadId];
        if (!owner)
            return;
        QPointer<MobileWebViewBackend> guard(owner);
        QMetaObject::invokeMethod(owner, [guard, downloadId, message]() {
            if (guard)
                guard->reportDownloadFinished(downloadId, false, message);
        }, Qt::QueuedConnection);
    };

    if (!webView || !entry) {
        fail(self.owner, QStringLiteral("Resume data unavailable"));
        return;
    }

    // pause() sets Paused immediately, but WK only delivers resumeData in the
    // cancel completion — host resume() often arrives first. Queue it.
    if (!entry.resumeData) {
        if (entry.pausing) {
            entry.resumeWhenReady = YES;
            entry.pendingResumeWebView = webView;
            return;
        }
        fail(self.owner, QStringLiteral("Resume data unavailable"));
        return;
    }

    NSData *resumeData = [[entry.resumeData retain] autorelease];
    [self detachActiveForId:downloadId]; // the stopped one: the next pause is not for it
    entry.resumeData = nil;
    entry.pausing = NO; // the pause finalizer may still be on its way
    entry.resumeWhenReady = NO;
    entry.pendingResumeWebView = nil;
    [entry noteFileOnResume];
    [webView resumeDownloadFromResumeData:resumeData completionHandler:^(WKDownload *download) {
        if (!download) {
            fail(self.owner, QStringLiteral("Resume data unavailable"));
            return;
        }
        if (![self entryForId:downloadId create:NO]) {
            [entry discard:download]; // cancelled meanwhile
            return;
        }
        download.delegate = self;
        [self registerDownload:download downloadId:downloadId];
    }];
}

- (void)cancelAll
{
    NSArray<NSNumber *> *keys = [self.entriesById.allKeys copy];
    for (NSNumber *key in keys)
        [self cancelDownloadId:key.unsignedLongLongValue];
    [keys release];

    for (NSNumber *key in self.entriesById.allKeys) {
        MWVDownloadEntry *entry = self.entriesById[key];
        if (entry.destinationHandler) {
            void (^completion)(NSURL *) = [entry.destinationHandler retain];
            entry.destinationHandler = nil;
            completion(nil);
            [completion release];
        }
        [entry destroy];
    }
    [self.entriesById removeAllObjects];
    [self.idsByDownload removeAllObjects];
}

- (void)download:(WKDownload *)download
    decideDestinationUsingResponse:(NSURLResponse *)response
                 suggestedFilename:(NSString *)suggestedFilename
                 completionHandler:(void (^)(NSURL * _Nullable))completionHandler
API_AVAILABLE(macos(11.3), ios(14.5))
{
    MobileWebViewBackend *owner = self.owner;
    if (!owner) {
        completionHandler(nil);
        return;
    }

    NSURL *url = response.URL ?: download.originalRequest.URL;
    if (!url || isUnsupportedScheme(url)) {
        completionHandler(nil);
        return;
    }

    NSNumber *existingId = [self.idsByDownload objectForKey:download];
    if (existingId) {
        MWVDownloadEntry *entry = [self entryForId:existingId.unsignedLongLongValue create:NO];
        entry.destinationHandler = completionHandler;
        [entry noteResponse:response];
        [self answerDestinationForEntry:entry];
        return;
    }

    const QUrl qUrl = QUrl::fromNSURL(url);
    QString suggested = qStringFromNS(suggestedFilename);
    if (suggested.isEmpty())
        suggested = qStringFromNS(url.lastPathComponent);
    QString mime = qStringFromNS(response.MIMEType);
    qint64 total = -1;
    if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
        NSHTTPURLResponse *http = (NSHTTPURLResponse *)response;
        id lengthValue = http.allHeaderFields[@"Content-Length"];
        if ([lengthValue respondsToSelector:@selector(longLongValue)])
            total = [lengthValue longLongValue];
    } else if (response.expectedContentLength > 0) {
        total = response.expectedContentLength;
    }

    MobileWebViewDownload *item = owner->createDownload(qUrl, suggested, mime, total);
    if (!item) {
        completionHandler(nil);
        return;
    }

    const uint64_t downloadId = item->downloadId();
    [self registerDownload:download downloadId:downloadId];
    MWVDownloadEntry *entry = [self entryForId:downloadId create:NO];
    entry.destinationHandler = completionHandler;
    [entry noteResponse:response];

    // The host is told one turn later: the view may be closed or switched by then.
    QPointer<MobileWebViewBackend> guard(owner);
    QPointer<MobileWebViewDownload> request(item);
    QMetaObject::invokeMethod(owner, [guard, request]() {
        if (guard && request && request->state() == MobileWebViewDownload::State::Requested)
            guard->emitDownloadRequested(request);
    }, Qt::QueuedConnection);
}

- (void)downloadDidFinish:(WKDownload *)download
API_AVAILABLE(macos(11.3), ios(14.5))
{
    NSNumber *idNumber = [self.idsByDownload objectForKey:download];
    if (!idNumber)
        return;

    const uint64_t downloadId = idNumber.unsignedLongLongValue;
    MobileWebViewBackend *owner = self.owner;
    MWVDownloadEntry *entry = [self entryForId:downloadId create:NO];
    const BOOL whole = [entry fileIsWhole];
    if (whole)
        [entry disownFile];
    else
        [entry removeFile];
    [self destroyEntryId:downloadId];
    if (!owner)
        return;

    QPointer<MobileWebViewBackend> guard(owner);
    QMetaObject::invokeMethod(owner, [guard, downloadId, whole]() {
        if (guard)
            guard->reportDownloadFinished(
                downloadId, whole,
                whole ? QString() : QStringLiteral("The server did not send the rest of the file"));
    }, Qt::QueuedConnection);
}

- (void)download:(WKDownload *)download
    didFailWithError:(NSError *)error
          resumeData:(NSData *)resumeData
API_AVAILABLE(macos(11.3), ios(14.5))
{
    NSNumber *idNumber = [self.idsByDownload objectForKey:download];
    if (!idNumber)
        return;

    const uint64_t downloadId = idNumber.unsignedLongLongValue;
    NSNumber *key = @(downloadId);
    MWVDownloadEntry *entry = self.entriesById[key];
    if (!entry)
        return;

    // Pause path: WK often delivers resumeData here (not in cancel's completion).
    // Detach while \a download is still a live map key; pause finalizer keeps the entry.
    if (entry.pausing) {
        if (resumeData && !entry.resumeData)
            entry.resumeData = resumeData;
        [self detachActiveForId:downloadId];
        entry.pausing = YES;
        return;
    }
    if (entry.resumeData) {
        // Already paused with data; ignore late failure.
        return;
    }

    [entry removeFile];

    const QString message = qStringFromNS(error.localizedDescription);
    MobileWebViewBackend *owner = self.owner;
    [self detachActiveForId:downloadId];

    if (!owner)
        return;

    QPointer<MobileWebViewBackend> guard(owner);
    QMetaObject::invokeMethod(owner, [guard, downloadId, message]() {
        if (guard)
            guard->reportDownloadFinished(downloadId, false, message);
    }, Qt::QueuedConnection);
}

@end

#endif // Q_OS_MACOS || Q_OS_IOS
