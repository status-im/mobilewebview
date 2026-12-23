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
            report({[this]() { m_backend->setLoadProgress(kDocumentRead); }});
    });
    on(web, &ICoreWebView2::add_NavigationCompleted, guard,
       [this](ICoreWebView2NavigationCompletedEventArgs *args) { onCompleted(args); });
    on(web, &ICoreWebView2::add_HistoryChanged, guard, [this](IUnknown *) { refreshHistoryLater(); });
    on(web, &ICoreWebView2::add_DocumentTitleChanged, guard, [this](IUnknown *) { refreshHistoryLater(); });
}

// In each step the host may start another load or drop the view. Then the rest
// is not true any more.
void WebView2Navigation::report(const Steps &steps)
{
    m_guard.post([this, guard = m_guard, load = m_load, steps]() {
        for (const auto &step : steps) {
            if (!guard.alive() || load != m_load)
                return;
            step();
        }
    });
}

void WebView2Navigation::beginLoad()
{
    trace(QStringLiteral("nav: begin"));
    // Newer Runtimes ignore a load of the address that is on its way already.
    if (m_navigation && m_navigation != m_document && qEnvironmentVariable("MWV_VARIANT") != QLatin1String("nostop"))
        m_web->Stop();
    ++m_load;
    m_navigation = 0;
}

void WebView2Navigation::failLoad()
{
    trace(QStringLiteral("nav: fail"));
    report({[this]() { m_backend->setLoading(true); },
            [this]() { m_backend->setLoaded(false); },
            [this]() { m_backend->setLoadProgress(0); }});
    showDocument();
}

void WebView2Navigation::onStarting(ICoreWebView2NavigationStartingEventArgs *args)
{
    const UINT64 navigation = valueOf(args, &ICoreWebView2NavigationStartingEventArgs::get_NavigationId);
    const QString address = textOf(args, &ICoreWebView2NavigationStartingEventArgs::get_Uri);
    ComPtr<ICoreWebView2NavigationStartingEventArgs3> more;
    args->QueryInterface(IID_PPV_ARGS(&more));
    if (!m_content->mayGoTo(address, valueOf(more.Get(), &ICoreWebView2NavigationStartingEventArgs3::get_NavigationKind),
                            valueOf(args, &ICoreWebView2NavigationStartingEventArgs::get_IsRedirected))) {
        args->put_Cancel(TRUE);
        if (!m_navigation)
            m_navigation = navigation; // the host hears of the end of its load
        return;
    }

    trace(QStringLiteral("nav: starting %1 %2").arg(navigation).arg(address));
    m_navigation = navigation;
    m_address = address;
    report({[this]() { m_backend->setLoading(true); },
            [this]() { m_backend->setLoaded(false); },
            [this]() { m_backend->setLoadProgress(kStarted); },
            [this]() { m_backend->setFavicon(QString()); }});
}

void WebView2Navigation::readAddress()
{
    // It is empty for a data: page.
    const QString source = textOf(m_web.Get(), &ICoreWebView2::get_Source);
    m_documentUrl = QUrl(source.isEmpty() ? m_address : source);
}

void WebView2Navigation::reportAddress()
{
    report({[this, url = m_documentUrl]() { m_backend->updateUrlState(url); }});
}

void WebView2Navigation::onSourceChanged(ICoreWebView2SourceChangedEventArgs *args)
{
    if (valueOf(args, &ICoreWebView2SourceChangedEventArgs::get_IsNewDocument))
        return; // onContentLoading() comes next, also when the address is the same
    const QUrl before = m_documentUrl;
    readAddress();
    if (m_navigation == m_document)
        reportAddress();
    else if (!m_navigation && before.matches(m_documentUrl, QUrl::RemoveFragment))
        showDocument(); // the host went to another part of the page
}

void WebView2Navigation::onContentLoading(ICoreWebView2ContentLoadingEventArgs *args)
{
    m_rendererGone = false;
    m_document = valueOf(args, &ICoreWebView2ContentLoadingEventArgs::get_NavigationId);
    m_documentLoads = true;
    m_documentLoaded = false;
    trace(QStringLiteral("nav: content %1, error page %2").arg(m_document).arg(valueOf(args, &ICoreWebView2ContentLoadingEventArgs::get_IsErrorPage)));
    readAddress();
    m_bridge->connectDocument();
    if (m_document != m_navigation)
        return; // the host has left it meanwhile
    m_content->loadIsOver();
    reportAddress();
    report({[this]() { m_backend->setLoadProgress(kContentArrives); }});
}

void WebView2Navigation::onCompleted(ICoreWebView2NavigationCompletedEventArgs *args)
{
    const UINT64 navigation = valueOf(args, &ICoreWebView2NavigationCompletedEventArgs::get_NavigationId);
    trace(QStringLiteral("nav: completed %1, success %2, error %3, document %4, expected %5").arg(navigation)
              .arg(valueOf(args, &ICoreWebView2NavigationCompletedEventArgs::get_IsSuccess))
              .arg(int(valueOf(args, &ICoreWebView2NavigationCompletedEventArgs::get_WebErrorStatus))).arg(m_document).arg(m_navigation));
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
    refreshHistory(m_navigation);
}

void WebView2Navigation::findIcon()
{
    m_bridge->evaluate(pageIconScript(), WebView2Bridge::Gesture::None,
                       [this, guard = m_guard, navigation = m_navigation](const QVariant &value, const QString &) {
        if (!guard.alive())
            return;
        report({[this, navigation, icon = value.toString()]() {
            if (navigation != m_navigation)
                return;
            const QUrl page = m_backend->m_url;
            const bool web = page.scheme() == QLatin1String("http") || page.scheme() == QLatin1String("https");
            if (!icon.isEmpty())
                m_backend->setFavicon(icon);
            else if (web)
                m_backend->setFavicon(page.resolved(QUrl(QStringLiteral("/favicon.ico"))).toString());
        }});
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

// The host hears of the end when it knows the title and the history.
void WebView2Navigation::refreshHistory(std::optional<UINT64> ended)
{
    m_devTools->call("Page.getNavigationHistory", {},
                     [this, guard = m_guard, load = m_load, ended](HRESULT code, const QJsonObject &history) {
        if (!guard.alive() || load != m_load)
            return;
        Steps steps;
        if (SUCCEEDED(code))
            steps = historySteps(history);
        if (ended == m_navigation)
            steps += endSteps();
        report(steps);
    });
}

WebView2Navigation::Steps WebView2Navigation::historySteps(const QJsonObject &history)
{
    const QJsonArray entries = history.value(QLatin1String("entries")).toArray();
    const int current = history.value(QLatin1String("currentIndex")).toInt(-1);
    QVariantList items;
    for (const QJsonValue &entry : entries)
        items.append(historyItem(entry.toObject()));

    const QString title = items.value(current).toMap().value(QStringLiteral("title")).toString();
    return {[this, title]() { m_backend->setTitle(title); },
            [this, back = current > 0]() { m_backend->setCanGoBack(back); },
            [this, forward = current + 1 < items.size()]() { m_backend->setCanGoForward(forward); },
            [this, items, current]() { m_backend->setHistoryState(items, current); }};
}

WebView2Navigation::Steps WebView2Navigation::endSteps()
{
    const bool loaded = m_documentLoaded;
    return {[this]() { m_content->loadIsOver(); },
            [this]() { m_backend->setLoading(false); },
            [this, loaded]() { m_backend->setLoaded(loaded); },
            [this, loaded]() { m_backend->setLoadProgress(loaded ? kFinished : 0); },
            [this, loaded]() {
                if (loaded)
                    findIcon();
            }};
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
