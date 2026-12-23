#include "webview2sitedata.h"

#include "webview2devtools.h"
#include "webview2view.h"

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

} // namespace

void clearWebView2Data(ICoreWebView2Profile2 *profile, COREWEBVIEW2_BROWSING_DATA_KINDS kinds,
                       const std::shared_ptr<void> &done)
{
    profile->ClearBrowsingData(kinds, Callback<ICoreWebView2ClearBrowsingDataCompletedHandler>(
        [end = done](HRESULT) mutable -> HRESULT {
            end.reset();
            return S_OK;
        }).Get());
}

void clearWebView2SiteData(const WebView2View &view, WebView2DevTools *devTools,
                           const QUrl &origin, const std::shared_ptr<void> &done)
{
    for (const QString &each : originsOf(origin)) {
        devTools->call("Storage.clearDataForOrigin",
                       {{QStringLiteral("origin"), each}, {QStringLiteral("storageTypes"), QStringLiteral("all")}},
                       [done](HRESULT, const QJsonObject &) {});
    }

    // The call above leaves the cookies that the site set for a domain above it.
    ComPtr<ICoreWebView2CookieManager> cookies;
    view.web->get_CookieManager(&cookies);
    cookies->GetCookies(L"", Callback<ICoreWebView2GetCookiesCompletedHandler>(
        [cookies, host = origin.host(), end = done](HRESULT, ICoreWebView2CookieList *all) mutable -> HRESULT {
            const UINT32 count = valueOf(all, &ICoreWebView2CookieList::get_Count);
            for (UINT32 i = 0; i < count; ++i) {
                ComPtr<ICoreWebView2Cookie> cookie;
                all->GetValueAtIndex(i, &cookie);
                if (cookie && isCookieOf(host, textOf(cookie.Get(), &ICoreWebView2Cookie::get_Domain)))
                    cookies->DeleteCookie(cookie.Get());
            }
            end.reset();
            return S_OK;
        }).Get());

    // The HTTP cache cannot be cleared for one site.
    clearWebView2Data(view.profile.Get(), COREWEBVIEW2_BROWSING_DATA_KINDS_DISK_CACHE, done);
}
