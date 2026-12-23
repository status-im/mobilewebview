#include "webview2sitedata.h"

#include "webview2devtools.h"
#include "webview2view.h"

#include <QDebug>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

// A page is sent the cookies of its host and of the domains above it.
bool isCookieOf(const QString &host, QString domain)
{
    if (domain.startsWith(QLatin1Char('.')))
        domain.remove(0, 1);
    return host == domain || host.endsWith(QLatin1Char('.') + domain);
}

QStringList originsOf(const QUrl &origin)
{
    QStringList origins{origin.toString(QUrl::FullyEncoded)};
    if (origin.port() == -1) {
        QUrl other = origin;
        other.setScheme(origin.scheme() == QLatin1String("https") ? QStringLiteral("http") : QStringLiteral("https"));
        origins.append(other.toString(QUrl::FullyEncoded));
    }
    return origins;
}

// One of several calls that clear: tells the log when it fails.
std::shared_ptr<Answer<>> partOf(const std::shared_ptr<void> &done)
{
    return std::make_shared<Answer<>>([done](HRESULT code) {
        if (FAILED(code))
            qWarning() << "MobileWebViewBackend: some data was not cleared:" << errorText(code);
    });
}

} // namespace

void clearWebView2Data(ICoreWebView2Profile2 *profile, COREWEBVIEW2_BROWSING_DATA_KINDS kinds,
                       const std::shared_ptr<void> &done)
{
    profile->ClearBrowsingData(kinds, Callback<ICoreWebView2ClearBrowsingDataCompletedHandler>(
        [part = partOf(done)](HRESULT code) -> HRESULT {
            part->give(code);
            return S_OK;
        }).Get());
}

void clearWebView2SiteData(const WebView2View &view, WebView2DevTools *devTools,
                           const QUrl &origin, const std::shared_ptr<void> &done)
{
    for (const QString &each : originsOf(origin)) {
        devTools->call("Storage.clearDataForOrigin",
                       {{QStringLiteral("origin"), each}, {QStringLiteral("storageTypes"), QStringLiteral("all")}},
                       [part = partOf(done)](HRESULT code, const QJsonObject &) { part->give(code); });
    }

    // The call above leaves the cookies that the site set for a domain above it.
    const auto part = partOf(done);
    ComPtr<ICoreWebView2CookieManager> cookies;
    if (FAILED(view.web->get_CookieManager(&cookies)))
        return; // the engine has ended
    cookies->GetCookies(L"", Callback<ICoreWebView2GetCookiesCompletedHandler>(
        [cookies, host = origin.host(QUrl::FullyEncoded), part](HRESULT code, ICoreWebView2CookieList *all) -> HRESULT {
            const UINT32 count = valueOf(all, &ICoreWebView2CookieList::get_Count);
            for (UINT32 i = 0; i < count; ++i) {
                ComPtr<ICoreWebView2Cookie> cookie;
                all->GetValueAtIndex(i, &cookie);
                if (cookie && isCookieOf(host, textOf(cookie.Get(), &ICoreWebView2Cookie::get_Domain)))
                    cookies->DeleteCookie(cookie.Get());
            }
            part->give(code);
            return S_OK;
        }).Get());

    // The HTTP cache cannot be cleared for one site.
    clearWebView2Data(view.profile.Get(), COREWEBVIEW2_BROWSING_DATA_KINDS_DISK_CACHE, done);
}
