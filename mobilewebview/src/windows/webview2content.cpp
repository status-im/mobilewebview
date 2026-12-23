#include "webview2content.h"

#include "webview2devtools.h"

#include "common/readgrant.h"

#include <QDebug>

using Microsoft::WRL::ComPtr;

namespace {

bool isFileAddress(const QString &address)
{
    return address.startsWith(QLatin1String("file:"), Qt::CaseInsensitive);
}

} // namespace

WebView2Content::WebView2Content(ICoreWebView2Environment *environment, ICoreWebView2_22 *web,
                                 WebView2DevTools *devTools, const ViewGuard &guard)
    : m_environment(environment)
    , m_web(web)
    , m_devTools(devTools)
    , m_guard(guard)
{
    m_web->AddWebResourceRequestedFilterWithRequestSourceKinds(
        L"file://*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL, COREWEBVIEW2_WEB_RESOURCE_REQUEST_SOURCE_KINDS_ALL);
    on(m_web.Get(), &ICoreWebView2::add_WebResourceRequested, m_guard,
       [this](ICoreWebView2WebResourceRequestedEventArgs *request) { answer(request); });
}

bool WebView2Content::showUrl(const QUrl &url)
{
    // Local files need a Read Grant, see loadFileUrl().
    if (url.isLocalFile()) {
        qWarning() << "MobileWebViewBackend: a local file is shown only by loadFileUrl():" << url;
        return false;
    }
    const QString address = url.toString(QUrl::FullyEncoded);
    passServiceWorkers(false);
    m_htmlStarts = false;
    if (isHtmlAddress(address))
        m_htmlUrl.clear(); // the page of the server is there again
    // Newer Runtimes do not load the part of a page again that is on show.
    if (url.hasFragment() && address == textOf(m_web.Get(), &ICoreWebView2::get_Source))
        return SUCCEEDED(m_web->Reload());
    const HRESULT code = m_web->Navigate(wide(address));
    trace(QStringLiteral("navigate %1 %2").arg(address, errorText(code)));
    return SUCCEEDED(code);
}

bool WebView2Content::showFile(const QString &fileUrl, const QString &readGrant)
{
    m_readGrant = readGrant;
    passServiceWorkers(false);
    return SUCCEEDED(m_web->Navigate(wide(fileUrl)));
}

bool WebView2Content::showHtml(const QString &html, const QUrl &baseUrl)
{
    const bool web = (baseUrl.scheme() == QLatin1String("http") || baseUrl.scheme() == QLatin1String("https"))
        && !baseUrl.host().isEmpty();
    passServiceWorkers(web);
    if (!web) {
        const HRESULT code = m_web->NavigateToString(wide(html));
        if (FAILED(code))
            qWarning() << "MobileWebViewBackend: WebView2 takes up to 2 MB of HTML without a base URL:" << errorText(code);
        return SUCCEEDED(code);
    }

    // The address itself is loaded, so the page has its origin, and answer()
    // gives the HTML in place of the server.
    m_html = html.toUtf8();
    m_htmlUrl = baseUrl;
    if (baseUrl.port() == (baseUrl.scheme() == QLatin1String("https") ? 443 : 80))
        m_htmlUrl.setPort(-1);
    watchSite(m_htmlUrl.toString(QUrl::FullyEncoded | QUrl::RemoveUserInfo | QUrl::RemovePath
                                 | QUrl::RemoveQuery | QUrl::RemoveFragment));
    m_htmlStarts = true;
    // With a fragment the page at this address would only scroll.
    const bool onShow = isHtmlAddress(textOf(m_web.Get(), &ICoreWebView2::get_Source));
    const QString address = baseUrl.toString(onShow ? QUrl::FullyEncoded | QUrl::RemoveFragment : QUrl::FullyEncoded);
    m_htmlStarts = SUCCEEDED(m_web->Navigate(wide(address)));
    return m_htmlStarts;
}

// The one of a site would answer in place of answer().
void WebView2Content::passServiceWorkers(bool pass)
{
    if (pass == m_passesServiceWorkers)
        return;
    m_passesServiceWorkers = pass;
    m_devTools->call(pass ? "Network.enable" : "Network.disable");
    if (pass)
        m_devTools->call("Network.setBypassServiceWorker", {{QStringLiteral("bypass"), true}});
}

void WebView2Content::watchSite(const QString &site)
{
    constexpr auto documents = COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT;
    constexpr auto pages = COREWEBVIEW2_WEB_RESOURCE_REQUEST_SOURCE_KINDS_DOCUMENT;
    const QString variant = qEnvironmentVariable("MWV_VARIANT");
    const QUrl siteUrl(site);
    const QString filter = variant == QLatin1String("anysite") ? QStringLiteral("http://*")
        : variant == QLatin1String("unicode") ? siteUrl.scheme() + QStringLiteral("://") + QUrl::fromAce(siteUrl.host(QUrl::FullyEncoded).toLatin1(), QUrl::IgnoreIDNWhitelist) + QStringLiteral("/*")
        : site + QStringLiteral("/*");
    trace(QStringLiteral("content: filter %1").arg(filter));
    if (filter == m_htmlFilter)
        return;
    if (!m_htmlFilter.isEmpty())
        m_web->RemoveWebResourceRequestedFilterWithRequestSourceKinds(wide(m_htmlFilter), documents, pages);
    m_htmlFilter = filter;
    m_web->AddWebResourceRequestedFilterWithRequestSourceKinds(wide(m_htmlFilter), documents, pages);
}

bool WebView2Content::isHtmlAddress(const QString &address) const
{
    return !m_htmlUrl.isEmpty()
        && m_htmlUrl.matches(QUrl(address), QUrl::RemoveUserInfo | QUrl::RemoveFragment
                                                | QUrl::NormalizePathSegments | QUrl::StripTrailingSlash);
}

bool WebView2Content::mayGoTo(const QString &address, COREWEBVIEW2_NAVIGATION_KIND kind)
{
    m_htmlIsNext = false;
    if (isHtmlAddress(address)) {
        // A reload and a step in the history lead to the HTML again, a link to
        // the same address leads to the server.
        m_htmlIsNext = m_htmlStarts || kind != COREWEBVIEW2_NAVIGATION_KIND_NEW_DOCUMENT;
        m_htmlStarts = false;
        if (!m_htmlIsNext)
            m_htmlUrl.clear();
    }
    return !isFileAddress(address) || ReadGrant::covers(m_readGrant, address);
}

void WebView2Content::answer(ICoreWebView2WebResourceRequestedEventArgs *args)
{
    ComPtr<ICoreWebView2WebResourceRequest> request;
    args->get_Request(&request);
    const QString address = textOf(request.Get(), &ICoreWebView2WebResourceRequest::get_Uri);
    ComPtr<ICoreWebView2WebResourceResponse> response;
    trace(QStringLiteral("content: asked for %1, html next %2, same %3").arg(address).arg(m_htmlIsNext).arg(isHtmlAddress(address)));

    if (isFileAddress(address)) {
        if (ReadGrant::covers(m_readGrant, address))
            return;
        m_environment->CreateWebResourceResponse(nullptr, 403, L"Forbidden", L"", &response);
    } else if (m_htmlIsNext && isHtmlAddress(address)) {
        // Only the page: a frame in it may have the same address.
        m_htmlIsNext = false;
        passServiceWorkers(false);
        ComPtr<IStream> body;
        body.Attach(SHCreateMemStream(reinterpret_cast<const BYTE *>(m_html.constData()), UINT(m_html.size())));
        m_environment->CreateWebResourceResponse(
            body.Get(), 200, L"OK", L"Content-Type: text/html; charset=utf-8\r\nCache-Control: no-store", &response);
    }
    if (response)
        args->put_Response(response.Get());
}
