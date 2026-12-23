#include "webview2navigation.h"

#include "webview2bridge.h"
#include "webview2content.h"
#include "webview2devtools.h"

#include "common/mobilewebviewbackend_p.h"

#include <QJsonArray>

using Microsoft::WRL::ComPtr;

namespace {

// WebView2 names no progress, only these stages.
constexpr int kStarted = 10;
constexpr int kContentArrives = 50;
constexpr int kDocumentRead = 80;
constexpr int kFinished = 100;

QVariantMap historyItem(const QJsonObject &entry)
{
    QString url = entry.value(QLatin1String("url")).toString();
    // How NavigateToString() is kept, with the whole page in the address.
    if (url.startsWith(QLatin1String("data:text/html;charset=utf-8;base64,")))
        url = QStringLiteral("about:blank");
    return {{QStringLiteral("url"), url},
            {QStringLiteral("title"), entry.value(QLatin1String("title")).toString()}};
}

} // namespace

WebView2Navigation::WebView2Navigation(MobileWebViewBackendPrivate *backend, ICoreWebView2_27 *web,
                                       WebView2DevTools *devTools, WebView2Bridge *bridge,
                                       WebView2Content *content, const ViewGuard &guard)
    : m_backend(backend)
    , m_web(web)
    , m_devTools(devTools)
    , m_bridge(bridge)
    , m_content(content)
    , m_guard(guard)
{
    on(web, &ICoreWebView2::add_NavigationStarting, guard,
       [this](ICoreWebView2NavigationStartingEventArgs *args) { onStarting(args); });
    on(web, &ICoreWebView2::add_SourceChanged, guard,
       [this](ICoreWebView2SourceChangedEventArgs *args) { onSourceChanged(args); });
    on(web, &ICoreWebView2::add_ContentLoading, guard,
       [this](ICoreWebView2ContentLoadingEventArgs *args) { onContentLoading(args); });
    on(web, &ICoreWebView2_2::add_DOMContentLoaded, guard, [this](ICoreWebView2DOMContentLoadedEventArgs *args) {
        if (valueOf(args, &ICoreWebView2DOMContentLoadedEventArgs::get_NavigationId) == m_navigation)
            report([this]() { m_backend->setLoadProgress(kDocumentRead); });
    });
    on(web, &ICoreWebView2::add_NavigationCompleted, guard,
       [this](ICoreWebView2NavigationCompletedEventArgs *args) { onCompleted(args); });
    on(web, &ICoreWebView2::add_HistoryChanged, guard, [this](IUnknown *) { refreshHistoryLater(); });
    on(web, &ICoreWebView2::add_DocumentTitleChanged, guard, [this](IUnknown *) { refreshHistoryLater(); });
}

void WebView2Navigation::report(std::function<void()> work)
{
    m_guard.post([this, load = m_load, work = std::move(work)]() {
        if (load == m_load)
            work();
    });
}

void WebView2Navigation::beginLoad()
{
    ++m_load;
    m_navigation = 0;
}

void WebView2Navigation::failLoad()
{
    report([this]() {
        m_backend->setLoading(true);
        m_backend->setLoaded(false);
        m_backend->setLoadProgress(0);
        m_backend->setLoading(false);
    });
}

void WebView2Navigation::onStarting(ICoreWebView2NavigationStartingEventArgs *args)
{
    const UINT64 navigation = valueOf(args, &ICoreWebView2NavigationStartingEventArgs::get_NavigationId);
    const QString address = textOf(args, &ICoreWebView2NavigationStartingEventArgs::get_Uri);
    ComPtr<ICoreWebView2NavigationStartingEventArgs3> more;
    args->QueryInterface(IID_PPV_ARGS(&more));
    if (!m_content->mayGoTo(address, valueOf(more.Get(), &ICoreWebView2NavigationStartingEventArgs3::get_NavigationKind))) {
        args->put_Cancel(TRUE);
        if (!m_navigation)
            m_navigation = navigation; // the host hears of the end of its load
        return;
    }

    m_navigation = navigation;
    m_address = address;
    report([this]() {
        m_backend->setLoading(true);
        m_backend->setLoaded(false);
        m_backend->setLoadProgress(kStarted);
        m_backend->setFavicon(QString());
    });
}

void WebView2Navigation::readAddress()
{
    // It is empty for a data: page.
    const QString source = textOf(m_web.Get(), &ICoreWebView2::get_Source);
    m_documentUrl = QUrl(source.isEmpty() ? m_address : source);
}

void WebView2Navigation::reportAddress()
{
    report([this, url = m_documentUrl]() { m_backend->updateUrlState(url); });
}

void WebView2Navigation::onSourceChanged(ICoreWebView2SourceChangedEventArgs *args)
{
    if (valueOf(args, &ICoreWebView2SourceChangedEventArgs::get_IsNewDocument))
        return; // onContentLoading() comes next, also when the address is the same
    readAddress();
    if (m_navigation)
        reportAddress();
    else
        showDocument(); // the host went to another part of the page
}

void WebView2Navigation::onContentLoading(ICoreWebView2ContentLoadingEventArgs *args)
{
    m_rendererGone = false;
    m_document = valueOf(args, &ICoreWebView2ContentLoadingEventArgs::get_NavigationId);
    m_documentLoads = true;
    m_documentLoaded = false;
    readAddress();
    m_bridge->connectDocument();
    if (m_document != m_navigation)
        return; // the host has left it meanwhile
    reportAddress();
    report([this]() { m_backend->setLoadProgress(kContentArrives); });
}

void WebView2Navigation::onCompleted(ICoreWebView2NavigationCompletedEventArgs *args)
{
    const UINT64 navigation = valueOf(args, &ICoreWebView2NavigationCompletedEventArgs::get_NavigationId);
    if (navigation == m_document) {
        ComPtr<ICoreWebView2NavigationCompletedEventArgs2> more;
        args->QueryInterface(IID_PPV_ARGS(&more));
        // The page of an HTTP error is a page too.
        m_documentLoads = false;
        m_documentLoaded = valueOf(args, &ICoreWebView2NavigationCompletedEventArgs::get_IsSuccess)
            || valueOf(more.Get(), &ICoreWebView2NavigationCompletedEventArgs2::get_HttpStatusCode) >= 400;
    }
    if (navigation == m_navigation)
        showDocument();
}

// The end of a navigation. After one that led to no page, like a download, the
// last page is still on show.
void WebView2Navigation::showDocument()
{
    m_navigation = m_document;
    if (m_document)
        reportAddress();
    if (m_documentLoads)
        return;
    // The title and the history are known when the host hears of the end.
    refreshHistory([this, navigation = m_navigation]() {
        if (navigation != m_navigation)
            return;
        m_backend->setLoading(false);
        m_backend->setLoaded(m_documentLoaded);
        m_backend->setLoadProgress(m_documentLoaded ? kFinished : 0);
        if (m_documentLoaded)
            findIcon();
    });
}

void WebView2Navigation::findIcon()
{
    m_bridge->evaluate(pageIconScript(), WebView2Bridge::Gesture::None,
                       [this, guard = m_guard, navigation = m_navigation](const QVariant &value, const QString &) {
        if (!guard.alive())
            return;
        report([this, navigation, icon = value.toString()]() {
            if (navigation != m_navigation)
                return;
            const QUrl page = m_backend->m_url;
            const bool web = page.scheme() == QLatin1String("http") || page.scheme() == QLatin1String("https");
            if (!icon.isEmpty())
                m_backend->setFavicon(icon);
            else if (web)
                m_backend->setFavicon(page.resolved(QUrl(QStringLiteral("/favicon.ico"))).toString());
        });
    });
}

void WebView2Navigation::refreshHistoryLater()
{
    if (m_refreshQueued)
        return;
    m_refreshQueued = true;
    m_guard.post([this]() {
        m_refreshQueued = false;
        refreshHistory();
    });
}

void WebView2Navigation::refreshHistory(std::function<void()> then)
{
    m_devTools->call("Page.getNavigationHistory", {},
                     [this, guard = m_guard, load = m_load, then = std::move(then)](HRESULT code, const QJsonObject &history) {
        guard.post([this, load, then, code, history]() {
            if (load != m_load)
                return;
            if (SUCCEEDED(code))
                showHistory(history);
            if (then)
                then();
        });
    });
}

void WebView2Navigation::showHistory(const QJsonObject &history)
{
    const QJsonArray entries = history.value(QLatin1String("entries")).toArray();
    const int current = history.value(QLatin1String("currentIndex")).toInt(-1);
    QVariantList items;
    for (const QJsonValue &entry : entries)
        items.append(historyItem(entry.toObject()));

    if (current >= 0 && current < items.size())
        m_backend->setTitle(items.at(current).toMap().value(QStringLiteral("title")).toString());
    m_backend->setCanGoBack(current > 0);
    m_backend->setCanGoForward(current + 1 < items.size());
    m_backend->setHistoryState(items, current);
}

void WebView2Navigation::goBackOrForward(int offset)
{
    m_devTools->call("Page.getNavigationHistory", {}, [this, guard = m_guard, offset](HRESULT, const QJsonObject &history) {
        const QJsonArray entries = history.value(QLatin1String("entries")).toArray();
        const int target = history.value(QLatin1String("currentIndex")).toInt(-1) + offset;
        if (!guard.alive() || offset == 0 || target < 0 || target >= entries.size())
            return;
        m_devTools->call("Page.navigateToHistoryEntry",
                         {{QStringLiteral("entryId"), entries.at(target).toObject().value(QLatin1String("id"))}});
    });
}

void WebView2Navigation::reload(bool pastCache)
{
    if (m_address.isEmpty())
        return; // nothing was loaded yet
    if (pastCache && !m_rendererGone)
        m_devTools->call("Page.reload", {{QStringLiteral("ignoreCache"), true}});
    else
        m_web->Reload();
}

void WebView2Navigation::clearHistory()
{
    m_devTools->call("Page.resetNavigationHistory");
    refreshHistory();
}

void WebView2Navigation::rendererGone()
{
    m_rendererGone = true;
    m_navigation = 0;
    m_documentLoads = false;
    m_documentLoaded = false;
}
