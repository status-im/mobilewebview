#pragma once

#import <WebKit/WebKit.h>

class MobileWebViewBackend;
@class DownloadDelegate;

@interface NavigationDelegate : NSObject <WKNavigationDelegate>
@property (nonatomic, assign) MobileWebViewBackend *owner;
@property (nonatomic, assign) DownloadDelegate *downloadDelegate;
/// The host's last load that WebKit has got: loadUrl(), loadFileUrl() or loadHtml().
@property (nonatomic, retain) WKNavigation *askedLoad;
@end

