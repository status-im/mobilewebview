#pragma once

#include "webview2support.h"

#include <QByteArray>
#include <QUrl>

class WebView2DevTools;

/// Starts the loads of the host, and answers the requests of the page that only
/// the host can: its own HTML under its address, and local files.
class WebView2Content
{
public:
    WebView2Content(ICoreWebView2Environment *environment, ICoreWebView2_22 *web, WebView2DevTools *devTools,
                    const ViewGuard &guard);

    /// False when there is nothing to load.
    bool showUrl(const QUrl &url);
    bool showHtml(const QString &html, const QUrl &baseUrl);
    bool showFile(const QString &fileUrl, const QString &readGrant);

    /// Asked about every navigation of the page before it starts, and again when
    /// it is redirected.
    bool mayGoTo(const QString &address, COREWEBVIEW2_NAVIGATION_KIND kind, bool redirected);
    /// The last load of the host has brought its page or ended without one.
    void loadIsOver() { m_htmlStarts = false; }

private:
    void answer(ICoreWebView2WebResourceRequestedEventArgs *request);
    void watchSite(const QString &site);
    void passServiceWorkers(bool pass);
    bool isHtmlAddress(const QString &address) const;

    Microsoft::WRL::ComPtr<ICoreWebView2Environment> m_environment;
    Microsoft::WRL::ComPtr<ICoreWebView2_22> m_web;
    WebView2DevTools *m_devTools;
    ViewGuard m_guard;
    QByteArray m_html;
    QUrl m_htmlUrl;
    QString m_htmlFilter;
    bool m_htmlStarts = false;
    bool m_htmlIsNext = false;
    bool m_passesServiceWorkers = false;
    QString m_readGrant;
};
