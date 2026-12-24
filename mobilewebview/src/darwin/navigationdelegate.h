#pragma once

#import <WebKit/WebKit.h>

class MobileWebViewBackend;
@class DownloadDelegate;

@interface NavigationDelegate : NSObject <WKNavigationDelegate>
@property (nonatomic, assign) MobileWebViewBackend *owner;
@property (nonatomic, assign) DownloadDelegate *downloadDelegate;
/// The newest of the host's loads: loadUrl(), loadFileUrl() or loadHtml().
@property (nonatomic, retain) WKNavigation *askedLoad;
@end

