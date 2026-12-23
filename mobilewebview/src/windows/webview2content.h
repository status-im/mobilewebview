#pragma once

#include "webview2support.h"

#include <QByteArray>
#include <QUrl>

/// Starts the loads of the host, and answers the requests of the page that only
/// the host can: its own HTML under its address, and local files.
class WebView2Content
{
public:
    WebView2Content(ICoreWebView2Environment *environment, ICoreWebView2_22 *web, const ViewGuard &guard);

    /// False when there is nothing to load.
    bool showUrl(const QUrl &url);
    bool showHtml(const QString &html, const QUrl &baseUrl);
    bool showFile(const QString &fileUrl, const QString &readGrant);

    /// Asked about every navigation of the page before it starts.
    bool mayGoTo(const QString &address, COREWEBVIEW2_NAVIGATION_KIND kind);

private:
    void answer(ICoreWebView2WebResourceRequestedEventArgs *request);
    void watchSite(const QString &site);
    bool isHtmlAddress(const QString &address) const;

    Microsoft::WRL::ComPtr<ICoreWebView2Environment> m_environment;
    Microsoft::WRL::ComPtr<ICoreWebView2_22> m_web;
    ViewGuard m_guard;
    QByteArray m_html;
    QUrl m_htmlUrl;
    QString m_htmlFilter;
    bool m_htmlStarts = false;
    bool m_htmlIsNext = false;
    QString m_readGrant;
};
