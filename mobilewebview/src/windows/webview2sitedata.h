#pragma once

#include "webview2support.h"

#include <QUrl>

class WebView2DevTools;
class WebView2View;

/// Clears what one site keeps in the profile of the view. The end is the last
/// copy of \a done.
void clearWebView2SiteData(const WebView2View &view, WebView2DevTools *devTools,
                           const QUrl &origin, const std::shared_ptr<void> &done);

/// Clears these kinds of data of the whole profile.
void clearWebView2Data(ICoreWebView2Profile2 *profile, COREWEBVIEW2_BROWSING_DATA_KINDS kinds,
                       const std::shared_ptr<void> &done);
