#include "webview2content.h"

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
                                 const ViewGuard &guard)
    : m_environment(environment)
    , m_web(web)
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
    return SUCCEEDED(m_web->Navigate(wide(url.toString(QUrl::FullyEncoded))));
}

bool WebView2Content::showFile(const QString &fileUrl, const QString &readGrant)
{
    m_readGrant = readGrant;
    return SUCCEEDED(m_web->Navigate(wide(fileUrl)));
}

bool WebView2Content::showHtml(const QString &html, const QUrl &baseUrl)
{
    const bool web = baseUrl.scheme() == QLatin1String("http") || baseUrl.scheme() == QLatin1String("https");
    if (!web || baseUrl.host().isEmpty()) {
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
    m_htmlStarts = SUCCEEDED(m_web->Navigate(wide(baseUrl.toString(QUrl::FullyEncoded))));
    return m_htmlStarts;
}

void WebView2Content::watchSite(const QString &site)
{
    constexpr auto documents = COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT;
    constexpr auto pages = COREWEBVIEW2_WEB_RESOURCE_REQUEST_SOURCE_KINDS_DOCUMENT;
    const QString filter = site + QStringLiteral("/*");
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
    // A link to the same address leads to the server, a reload and a step in
    // the history lead to the HTML again.
    m_htmlIsNext = isHtmlAddress(address) && (m_htmlStarts || kind != COREWEBVIEW2_NAVIGATION_KIND_NEW_DOCUMENT);
    if (m_htmlIsNext)
        m_htmlStarts = false;
    return !isFileAddress(address) || ReadGrant::covers(m_readGrant, address);
}

void WebView2Content::answer(ICoreWebView2WebResourceRequestedEventArgs *args)
{
    ComPtr<ICoreWebView2WebResourceRequest> request;
    args->get_Request(&request);
    const QString address = textOf(request.Get(), &ICoreWebView2WebResourceRequest::get_Uri);
    ComPtr<ICoreWebView2WebResourceResponse> response;

    if (isFileAddress(address)) {
        if (ReadGrant::covers(m_readGrant, address))
            return;
        m_environment->CreateWebResourceResponse(nullptr, 403, L"Forbidden", L"", &response);
    } else if (m_htmlIsNext && isHtmlAddress(address)) {
        // Only the page: a frame in it may have the same address.
        m_htmlIsNext = false;
        ComPtr<IStream> body;
        body.Attach(SHCreateMemStream(reinterpret_cast<const BYTE *>(m_html.constData()), UINT(m_html.size())));
        m_environment->CreateWebResourceResponse(
            body.Get(), 200, L"OK", L"Content-Type: text/html; charset=utf-8\r\nCache-Control: no-store", &response);
    }
    if (response)
        args->put_Response(response.Get());
}
