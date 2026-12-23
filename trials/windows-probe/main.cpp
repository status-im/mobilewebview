// Probe for issue 38: what WebView2 does where its documentation is silent. Not library code.

// Before Qt: Qt defines __has_attribute, and then this header uses __attribute__.
#include <windows.h>
#include <shlwapi.h>
#include <wrl.h>
#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>

#include "../common.h"
#include "site.h"

#include <QDirIterator>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPdfWriter>

#include <memory>
#include <vector>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;

namespace {

constexpr auto World = "MobileWebViewBridge";

ComPtr<ICoreWebView2Environment> environment;
QElapsedTimer watch;
Site *site = nullptr;
QHash<int, QJsonObject> bindings; // binding calls by context
int bindingCalls = 0;

struct View
{
    QString name;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> web;
    std::vector<ComPtr<ICoreWebView2DevToolsProtocolEventReceiver>> receivers;
    bool completed = false;
    bool ok = false;
    bool loud = true;
};

const wchar_t *wide(const QString &text) { return reinterpret_cast<const wchar_t *>(text.utf16()); }
QString hex(HRESULT code) { return QStringLiteral("0x") + QString::number(quint32(code), 16); }
QString take(LPWSTR text)
{
    const QString result = text ? QString::fromWCharArray(text) : QString();
    CoTaskMemFree(text);
    return result;
}
void say(const QString &text)
{
    std::printf("  [%6lld] %s\n", static_cast<long long>(watch.elapsed()), text.toUtf8().constData());
    std::fflush(stdout);
}
void scene(const char *name)
{
    std::printf("== %s\n", name);
    std::fflush(stdout);
}
QString compact(const QJsonObject &object) { return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)); }
QString compact(const QJsonValue &value)
{
    QString text = QString::fromUtf8(QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact));
    return text.mid(1, text.size() - 2);
}

struct Reply
{
    bool done = false;
    HRESULT code = E_PENDING;
    QString json;
};

QJsonObject cdp(View &v, const wchar_t *method, const QJsonObject &params = {}, int ms = 10000)
{
    const auto reply = std::make_shared<Reply>();
    const HRESULT called = v.web->CallDevToolsProtocolMethod(method, wide(compact(params)),
        Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
            [reply](HRESULT code, LPCWSTR json) -> HRESULT {
                reply->code = code;
                reply->json = json ? QString::fromWCharArray(json) : QString();
                reply->done = true;
                return S_OK;
            }).Get());
    if (FAILED(called))
        return {{QStringLiteral("failed"), hex(called)}};
    if (!waitFor([&] { return reply->done; }, ms))
        return {{QStringLiteral("failed"), QStringLiteral("no answer")}};
    QJsonObject result = QJsonDocument::fromJson(reply->json.toUtf8()).object();
    if (FAILED(reply->code))
        result.insert(QStringLiteral("failed"), hex(reply->code));
    return result;
}

QJsonValue page(View &v, const QString &script)
{
    const auto reply = std::make_shared<Reply>();
    v.web->ExecuteScript(wide(script), Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
        [reply](HRESULT code, LPCWSTR json) -> HRESULT {
            reply->code = code;
            reply->json = json ? QString::fromWCharArray(json) : QStringLiteral("null");
            reply->done = true;
            return S_OK;
        }).Get());
    if (!waitFor([&] { return reply->done; }, 5000))
        return QStringLiteral("(no answer)");
    return QJsonDocument::fromJson("[" + reply->json.toUtf8() + "]").array().at(0);
}

QString mainFrame(View &v)
{
    return cdp(v, L"Page.getFrameTree").value(QStringLiteral("frameTree")).toObject()
        .value(QStringLiteral("frame")).toObject().value(QStringLiteral("id")).toString();
}

// Runs a script in the bridge world without Runtime.enable.
QJsonObject isolated(View &v, const QString &script)
{
    const QJsonObject world = cdp(v, L"Page.createIsolatedWorld",
        {{QStringLiteral("frameId"), mainFrame(v)}, {QStringLiteral("worldName"), QLatin1String(World)}});
    QJsonObject reply = cdp(v, L"Runtime.evaluate",
        {{QStringLiteral("expression"), script}, {QStringLiteral("contextId"), world.value(QStringLiteral("executionContextId"))}, {QStringLiteral("returnByValue"), true}});
    reply.insert(QStringLiteral("context"), world.value(QStringLiteral("executionContextId")));
    return reply;
}

void listen(View &v, const wchar_t *event, std::function<void(const QJsonObject &)> handler)
{
    ComPtr<ICoreWebView2DevToolsProtocolEventReceiver> receiver;
    v.web->GetDevToolsProtocolEventReceiver(event, &receiver);
    EventRegistrationToken token = {};
    receiver->add_DevToolsProtocolEventReceived(
        Callback<ICoreWebView2DevToolsProtocolEventReceivedEventHandler>(
            [handler](ICoreWebView2 *, ICoreWebView2DevToolsProtocolEventReceivedEventArgs *args) -> HRESULT {
                LPWSTR json = nullptr;
                args->get_ParameterObjectAsJson(&json);
                handler(QJsonDocument::fromJson(take(json).toUtf8()).object());
                return S_OK;
            }).Get(), &token);
    v.receivers.push_back(receiver);
}

QString source(View &v)
{
    LPWSTR text = nullptr;
    v.web->get_Source(&text);
    return take(text);
}
QString documentTitle(View &v)
{
    LPWSTR text = nullptr;
    v.web->get_DocumentTitle(&text);
    return take(text);
}
QString history(View &v)
{
    const QJsonObject reply = cdp(v, L"Page.getNavigationHistory");
    QStringList entries;
    for (const QJsonValue &entry : reply.value(QStringLiteral("entries")).toArray())
        entries << entry[QStringLiteral("url")].toString().section(QLatin1Char('/'), 3) + QStringLiteral(" '") + entry[QStringLiteral("title")].toString() + QLatin1Char('\'');
    BOOL back = FALSE, forward = FALSE;
    v.web->get_CanGoBack(&back);
    v.web->get_CanGoForward(&forward);
    return QStringLiteral("history [%1] at %2, back %3 forward %4, source %5, title '%6'").arg(entries.join(QStringLiteral(", ")))
        .arg(reply.value(QStringLiteral("currentIndex")).toInt(-1)).arg(back).arg(forward).arg(source(v), documentTitle(v));
}

void watchEvents(View *v)
{
    EventRegistrationToken token = {};
    const auto starting = [v](const char *kind) {
        return Callback<ICoreWebView2NavigationStartingEventHandler>([v, kind](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *args) -> HRESULT {
            LPWSTR uri = nullptr;
            BOOL user = FALSE, redirected = FALSE;
            UINT64 id = 0;
            COREWEBVIEW2_NAVIGATION_KIND navigation = {};
            args->get_Uri(&uri);
            args->get_IsUserInitiated(&user);
            args->get_IsRedirected(&redirected);
            args->get_NavigationId(&id);
            ComPtr<ICoreWebView2NavigationStartingEventArgs3> args3;
            if (SUCCEEDED(args->QueryInterface(IID_PPV_ARGS(&args3))))
                args3->get_NavigationKind(&navigation);
            const QString address = take(uri);
            if (v->loud)
                say(QStringLiteral("%1 #%2 %3 user %4 redirected %5 kind %6").arg(QLatin1String(kind)).arg(id).arg(address.left(120)).arg(user).arg(redirected).arg(int(navigation)));
            return S_OK;
        });
    };
    v->web->add_NavigationStarting(starting("start").Get(), &token);
    v->web->add_FrameNavigationStarting(starting("frame-start").Get(), &token);
    v->web->add_SourceChanged(Callback<ICoreWebView2SourceChangedEventHandler>([v](ICoreWebView2 *, ICoreWebView2SourceChangedEventArgs *args) -> HRESULT {
        BOOL fresh = FALSE;
        args->get_IsNewDocument(&fresh);
        if (v->loud)
            say(QStringLiteral("source %1 new document %2").arg(source(*v).left(120)).arg(fresh));
        return S_OK;
    }).Get(), &token);
    v->web->add_ContentLoading(Callback<ICoreWebView2ContentLoadingEventHandler>([v](ICoreWebView2 *, ICoreWebView2ContentLoadingEventArgs *args) -> HRESULT {
        BOOL error = FALSE;
        UINT64 id = 0;
        args->get_IsErrorPage(&error);
        args->get_NavigationId(&id);
        if (v->loud)
            say(QStringLiteral("content #%1 error page %2").arg(id).arg(error));
        return S_OK;
    }).Get(), &token);
    v->web->add_HistoryChanged(Callback<ICoreWebView2HistoryChangedEventHandler>([v](ICoreWebView2 *, IUnknown *) -> HRESULT {
        BOOL back = FALSE, forward = FALSE;
        v->web->get_CanGoBack(&back);
        v->web->get_CanGoForward(&forward);
        if (v->loud)
            say(QStringLiteral("history back %1 forward %2").arg(back).arg(forward));
        return S_OK;
    }).Get(), &token);
    v->web->add_DocumentTitleChanged(Callback<ICoreWebView2DocumentTitleChangedEventHandler>([v](ICoreWebView2 *, IUnknown *) -> HRESULT {
        if (v->loud)
            say(QStringLiteral("title '%1'").arg(documentTitle(*v)));
        return S_OK;
    }).Get(), &token);
    v->web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>([v](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *args) -> HRESULT {
        BOOL ok = FALSE;
        UINT64 id = 0;
        int http = 0;
        COREWEBVIEW2_WEB_ERROR_STATUS status = {};
        args->get_IsSuccess(&ok);
        args->get_NavigationId(&id);
        args->get_WebErrorStatus(&status);
        ComPtr<ICoreWebView2NavigationCompletedEventArgs2> args2;
        if (SUCCEEDED(args->QueryInterface(IID_PPV_ARGS(&args2))))
            args2->get_HttpStatusCode(&http);
        v->completed = true;
        v->ok = ok;
        if (v->loud)
            say(QStringLiteral("completed #%1 success %2 error %3 http %4").arg(id).arg(ok).arg(int(status)).arg(http));
        return S_OK;
    }).Get(), &token);
    ComPtr<ICoreWebView2_2> web2;
    v->web.As(&web2);
    web2->add_DOMContentLoaded(Callback<ICoreWebView2DOMContentLoadedEventHandler>([v](ICoreWebView2 *, ICoreWebView2DOMContentLoadedEventArgs *) -> HRESULT {
        if (v->loud)
            say(QStringLiteral("dom"));
        return S_OK;
    }).Get(), &token);
    ComPtr<ICoreWebView2_15> web15;
    v->web.As(&web15);
    web15->add_FaviconChanged(Callback<ICoreWebView2FaviconChangedEventHandler>([v, web15 = web15.Get()](ICoreWebView2 *, IUnknown *) -> HRESULT {
        LPWSTR uri = nullptr;
        web15->get_FaviconUri(&uri);
        const QString address = take(uri);
        if (v->loud)
            say(QStringLiteral("favicon '%1'").arg(address));
        return S_OK;
    }).Get(), &token);
    v->web->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>([](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *args) -> HRESULT {
        LPWSTR uri = nullptr;
        BOOL user = FALSE;
        args->get_Uri(&uri);
        args->get_IsUserInitiated(&user);
        args->put_Handled(TRUE);
        say(QStringLiteral("new window %1 user %2").arg(take(uri)).arg(user));
        return S_OK;
    }).Get(), &token);
    v->web->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>([](ICoreWebView2 *, ICoreWebView2ProcessFailedEventArgs *args) -> HRESULT {
        COREWEBVIEW2_PROCESS_FAILED_KIND kind = {};
        COREWEBVIEW2_PROCESS_FAILED_REASON reason = {};
        int code = 0;
        args->get_ProcessFailedKind(&kind);
        ComPtr<ICoreWebView2ProcessFailedEventArgs2> args2;
        if (SUCCEEDED(args->QueryInterface(IID_PPV_ARGS(&args2)))) {
            args2->get_Reason(&reason);
            args2->get_ExitCode(&code);
        }
        say(QStringLiteral("process failed kind %1 reason %2 code %3").arg(int(kind)).arg(int(reason)).arg(hex(code)));
        return S_OK;
    }).Get(), &token);
}

HWND parking = nullptr;

bool createEnvironment(const QString &folder)
{
    bool done = false;
    HRESULT code = E_PENDING;
    const auto options = Make<CoreWebView2EnvironmentOptions>();
    ComPtr<ICoreWebView2EnvironmentOptions3> options3;
    options.As(&options3);
    options3->put_IsCustomCrashReportingEnabled(TRUE);
    environment.Reset();
    const HRESULT called = CreateCoreWebView2EnvironmentWithOptions(nullptr, wide(folder), options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([&](HRESULT result, ICoreWebView2Environment *created) -> HRESULT {
            code = result;
            environment = created;
            done = true;
            return S_OK;
        }).Get());
    waitFor([&] { return done || FAILED(called); }, 60000);
    say(QStringLiteral("environment %1 %2").arg(hex(called), hex(code)));
    return environment != nullptr;
}

std::unique_ptr<View> createView(const QString &name, const QString &profile, bool inPrivate, HWND parent)
{
    auto v = std::make_unique<View>();
    v->name = name;
    ComPtr<ICoreWebView2Environment10> environment10;
    ComPtr<ICoreWebView2ControllerOptions> options;
    environment.As(&environment10);
    environment10->CreateCoreWebView2ControllerOptions(&options);
    const HRESULT named = options->put_ProfileName(wide(profile));
    options->put_IsInPrivateModeEnabled(inPrivate);
    bool done = false;
    HRESULT code = E_PENDING;
    const qint64 started = watch.elapsed();
    const HRESULT called = environment10->CreateCoreWebView2ControllerWithOptions(parent, options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>([&](HRESULT result, ICoreWebView2Controller *created) -> HRESULT {
            code = result;
            v->controller = created;
            done = true;
            return S_OK;
        }).Get());
    waitFor([&] { return done || FAILED(called); }, 60000);
    say(QStringLiteral("view %1: profile name %2, call %3, result %4, %5 ms").arg(name, hex(named), hex(called), hex(code)).arg(watch.elapsed() - started));
    if (!v->controller)
        return nullptr;
    v->controller->get_CoreWebView2(&v->web);
    ComPtr<ICoreWebView2Controller3> controller3;
    v->controller.As(&controller3);
    controller3->put_ShouldDetectMonitorScaleChanges(FALSE);
    controller3->put_RasterizationScale(1);
    ComPtr<ICoreWebView2Settings> settings;
    v->web->get_Settings(&settings);
    settings->put_IsWebMessageEnabled(FALSE);
    settings->put_AreDevToolsEnabled(FALSE);
    settings->put_AreHostObjectsAllowed(FALSE);
    watchEvents(v.get());
    return v;
}

bool go(View &v, const QString &url, int ms = 8000)
{
    v.completed = false;
    const HRESULT code = v.web->Navigate(wide(url));
    if (FAILED(code)) {
        say(QStringLiteral("Navigate(%1) %2").arg(url, hex(code)));
        return false;
    }
    const bool ended = waitFor([&] { return v.completed; }, ms);
    if (!ended)
        say(QStringLiteral("no completion of %1").arg(url));
    return ended && v.ok;
}
bool quietly(View &v, const QString &url)
{
    v.loud = false;
    const bool ok = go(v, url);
    settle(150);
    v.loud = true;
    return ok;
}

void navigations(View &v)
{
    scene("first load");
    say(history(v));
    go(v, site->url(QStringLiteral("/1")));
    settle(500);
    say(history(v));

    scene("page without a title");
    go(v, site->url(QStringLiteral("/untitled")));
    settle(500);
    say(history(v));

    scene("fragment by script");
    page(v, QStringLiteral("location.hash = 'a'; 1"));
    settle(500);
    say(history(v));
    scene("pushState by script");
    page(v, QStringLiteral("history.pushState({}, '', '/pushed'); 1"));
    settle(500);
    say(history(v));
    scene("replaceState by script");
    page(v, QStringLiteral("history.replaceState({}, '', '/replaced'); 1"));
    settle(500);
    say(history(v));
    scene("GoBack inside the document");
    v.web->GoBack();
    settle(700);
    say(history(v));

    scene("next document, then GoBack, GoForward");
    go(v, site->url(QStringLiteral("/2")));
    settle(300);
    say(history(v));
    v.completed = false;
    v.web->GoBack();
    waitFor([&] { return v.completed; }, 3000);
    settle(300);
    say(history(v));
    v.completed = false;
    v.web->GoForward();
    waitFor([&] { return v.completed; }, 3000);
    settle(300);
    say(history(v));

    scene("reload, then past the cache");
    v.web->Reload();
    settle(1000);
    say(compact(cdp(v, L"Page.reload", {{QStringLiteral("ignoreCache"), true}})));
    settle(1000);

    for (const char *path : {"/404", "/404-empty", "/500", "/500-empty", "/204", "/redirect", "/icon", "/attachment", "/odd", "/plain.txt", "/picture.png"}) {
        scene(path);
        go(v, site->url(QLatin1String(path)), 4000);
        settle(700);
        say(QStringLiteral("source %1, title '%2'").arg(source(v), documentTitle(v)));
    }

    scene("refused");
    go(v, QStringLiteral("http://127.0.0.1:1/"));
    settle(300);
    say(history(v));
    scene("no such host");
    go(v, QStringLiteral("http://no-such-host.invalid/"));
    scene("Stop a silent load");
    quietly(v, site->url(QStringLiteral("/1")));
    v.web->Navigate(wide(site->url(QStringLiteral("/silent"))));
    settle(500);
    say(QStringLiteral("stopping, source %1").arg(source(v)));
    v.web->Stop();
    settle(500);
    say(QStringLiteral("source %1").arg(source(v)));
    scene("a load replaces a silent one");
    v.web->Navigate(wide(site->url(QStringLiteral("/silent"))));
    settle(300);
    go(v, site->url(QStringLiteral("/2")));
    settle(300);
    scene("two loads in a row");
    v.web->Navigate(wide(site->url(QStringLiteral("/1"))));
    v.web->Navigate(wide(site->url(QStringLiteral("/3"))));
    settle(1000);
    scene("window.stop() in a page");
    page(v, QStringLiteral("window.stop(); 1"));
    settle(300);

    scene("odd addresses");
    for (const char *address : {"about:blank", "data:text/html,<title>data</title>here", "", "no scheme", "mailto:somebody@example.com", "edge://version", "view-source:about:blank", "blob:nothing"}) {
        say(QStringLiteral("-- %1").arg(QLatin1String(address)));
        go(v, QLatin1String(address), 2500);
        settle(200);
        say(QStringLiteral("source %1").arg(source(v)));
    }
}

void newWindows(View &v)
{
    scene("new windows by script");
    quietly(v, site->url(QStringLiteral("/1")));
    say(compact(page(v, QStringLiteral("(() => { const a = document.createElement('a'); a.href = '/2'; a.target = '_blank'; document.body.append(a); a.click(); const w = open('/3'); return String(w); })()"))));
    settle(700);
    say(history(v));

    scene("a link to another program");
    ComPtr<ICoreWebView2_18> web18;
    v.web.As(&web18);
    EventRegistrationToken token = {};
    web18->add_LaunchingExternalUriScheme(Callback<ICoreWebView2LaunchingExternalUriSchemeEventHandler>(
        [](ICoreWebView2 *, ICoreWebView2LaunchingExternalUriSchemeEventArgs *args) -> HRESULT {
            LPWSTR uri = nullptr;
            BOOL user = FALSE;
            args->get_Uri(&uri);
            args->get_IsUserInitiated(&user);
            args->put_Cancel(TRUE);
            say(QStringLiteral("wants a program for %1 user %2").arg(take(uri)).arg(user));
            return S_OK;
        }).Get(), &token);
    page(v, QStringLiteral("location.href = 'mailto:somebody@example.com'; 1"));
    settle(700);
    web18->remove_LaunchingExternalUriScheme(token);
}

void bridgeWithoutRuntime(View &v)
{
    scene("bridge without Runtime.enable");
    listen(v, L"Runtime.bindingCalled", [](const QJsonObject &event) {
        ++bindingCalls;
        say(QStringLiteral("binding %1").arg(compact(event)));
    });
    say(QStringLiteral("Page.enable ") + compact(cdp(v, L"Page.enable")));
    for (const char *name : {"qtbridge", "mark"})
        say(QStringLiteral("addBinding ") + compact(cdp(v, L"Runtime.addBinding", {{QStringLiteral("name"), QLatin1String(name)}, {QStringLiteral("executionContextName"), QLatin1String(World)}})));
    say(QStringLiteral("before any script: ") + compact(isolated(v, QStringLiteral("[typeof qtbridge, typeof mark, location.href].join()"))));
    say(QStringLiteral("script ") + compact(cdp(v, L"Page.addScriptToEvaluateOnNewDocument",
        {{QStringLiteral("source"), bridgeScript("qtbridge")}, {QStringLiteral("worldName"), QLatin1String(World)}})));
    v.web->AddScriptToExecuteOnDocumentCreated(L"window.__user = (window.__user || 0) + 1;",
        Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>([](HRESULT code, LPCWSTR id) -> HRESULT {
            say(QStringLiteral("page script %1 id %2").arg(hex(code), QString::fromWCharArray(id)));
            return S_OK;
        }).Get());
    settle(200);

    v.loud = false;
    for (const char *path : {"/start", "/csp", "/sandboxed", "/outer"}) {
        say(QStringLiteral("-- %1").arg(QLatin1String(path)));
        go(v, site->url(QLatin1String(path)));
        settle(400);
        say(QStringLiteral("page: ") + compact(page(v, QStringLiteral("[window.early, String(window.trapped), typeof window.qtbridge, typeof window.mark, window.__user].join(' ')"))));
        say(QStringLiteral("isolated: ") + compact(isolated(v, QStringLiteral("[window.__isolated, typeof qtbridge, typeof mark, typeof window.__user, self.origin].join(' ')"))));
    }
    say(QStringLiteral("other site: %1").arg(go(v, site->url(QStringLiteral("/start"), QStringLiteral("localhost")))));
    settle(300);
    say(QStringLiteral("isolated: ") + compact(isolated(v, QStringLiteral("[window.__isolated, typeof mark, self.origin].join(' ')"))));
    say(QStringLiteral("context 1: ") + compact(cdp(v, L"Runtime.evaluate", {{QStringLiteral("expression"), QStringLiteral("typeof mark")}, {QStringLiteral("contextId"), 1}})));
    say(QStringLiteral("context 999: ") + compact(cdp(v, L"Runtime.evaluate", {{QStringLiteral("expression"), QStringLiteral("1")}, {QStringLiteral("contextId"), 999}})));
    const auto value = [&](const char *script) { say(QLatin1String(script) + QStringLiteral(" -> ") + compact(isolated(v, QLatin1String(script)))); };
    for (const char *script : {"undefined", "null", "1.5", "NaN", "1/0", "-0", "10n", "'text'", "true", "({a: [1, {b: null}]})", "[1,2]", "new Date(0)", "document.body", "(function f() {})",
                               "Promise.resolve(1)", "Symbol('x')", "nothing.here", "throw new Error('boom')", "throw 'text'", "var a = 1; a + 1", "}{", "(() => { const o = {}; o.o = o; return o; })()", "window"})
        value(script);

    scene("two evaluations sent at once keep their order");
    const QString frame = mainFrame(v);
    const QJsonObject world = cdp(v, L"Page.createIsolatedWorld", {{QStringLiteral("frameId"), frame}, {QStringLiteral("worldName"), QLatin1String(World)}});
    const auto seen = std::make_shared<QStringList>();
    for (int i = 0; i < 50; ++i) {
        const QJsonObject params{{QStringLiteral("expression"), QStringLiteral("(window.order = window.order || []).push(%1)").arg(i)}, {QStringLiteral("contextId"), world.value(QStringLiteral("executionContextId"))}, {QStringLiteral("returnByValue"), true}};
        v.web->CallDevToolsProtocolMethod(L"Runtime.evaluate", wide(compact(params)), Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
            [seen, i](HRESULT, LPCWSTR) -> HRESULT { seen->append(QString::number(i)); return S_OK; }).Get());
    }
    waitFor([&] { return seen->size() == 50; }, 5000);
    say(QStringLiteral("answers ") + seen->join(QLatin1Char(' ')));
    say(QStringLiteral("order ") + compact(isolated(v, QStringLiteral("window.order.join(' ')")).value(QStringLiteral("result")).toObject().value(QStringLiteral("value"))));

    scene("evaluation during a load of another site");
    v.web->Navigate(wide(site->url(QStringLiteral("/start"))));
    for (int i = 0; i < 12; ++i) {
        const QJsonObject reply = isolated(v, QStringLiteral("[typeof mark, window.__isolated, location.href].join(' ')"));
        say(compact(reply).left(300));
    }
    settle(500);
    v.loud = true;
}

QList<QString> asked;
QString granted;

// Answers the address itself the way loadHtml with a base URL would, and guards local files.
void htmlAndFiles(View &v)
{
    static int answered = 0;
    static QString armed;
    static QByteArray html;
    EventRegistrationToken token = {};
    ComPtr<ICoreWebView2_22> web22;
    v.web.As(&web22);
    const auto handler = Callback<ICoreWebView2WebResourceRequestedEventHandler>([](ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *args) -> HRESULT {
        ComPtr<ICoreWebView2WebResourceRequest> request;
        COREWEBVIEW2_WEB_RESOURCE_CONTEXT context = {};
        LPWSTR address = nullptr;
        args->get_Request(&request);
        args->get_ResourceContext(&context);
        request->get_Uri(&address);
        const QString uri = take(address);
        ComPtr<ICoreWebView2WebResourceResponse> response;
        if (uri.startsWith(QLatin1String("file:"))) {
            const bool open = uri.contains(granted, Qt::CaseInsensitive);
            say(QStringLiteral("asks context %1 %2 %3").arg(int(context)).arg(open ? QStringLiteral("open") : QStringLiteral("refused"), uri.section(QLatin1Char('/'), -3)));
            if (open)
                return S_OK;
            environment->CreateWebResourceResponse(nullptr, 403, L"Forbidden", L"", &response);
            args->put_Response(response.Get());
            return S_OK;
        }
        say(QStringLiteral("asks context %1 %2").arg(int(context)).arg(uri));
        if (uri == armed) {
            ++answered;
            ComPtr<IStream> body;
            body.Attach(SHCreateMemStream(reinterpret_cast<const BYTE *>(html.constData()), UINT(html.size())));
            environment->CreateWebResourceResponse(body.Get(), 200, L"OK", L"Content-Type: text/html; charset=utf-8\r\nCache-Control: no-store", &response);
            args->put_Response(response.Get());
        }
        return S_OK;
    });
    v.web->add_WebResourceRequested(handler.Get(), &token);

    scene("html with a base address");
    armed = QStringLiteral("https://probe.example/dir/page.html");
    html = "<!doctype html><title>mine</title><p>hello<iframe src='page.html'></iframe><img src='a.png'>";
    say(QStringLiteral("filter ") + hex(web22->AddWebResourceRequestedFilterWithRequestSourceKinds(L"https://probe.example/*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL, COREWEBVIEW2_WEB_RESOURCE_REQUEST_SOURCE_KINDS_ALL)));
    go(v, armed);
    settle(300);
    say(history(v));
    say(compact(page(v, QStringLiteral("[location.href, self.origin, isSecureContext, frames.length].join(' ')"))));
    scene("its reload");
    v.web->Reload();
    settle(1000);
    say(compact(page(v, QStringLiteral("document.title"))));
    scene("away and back");
    quietly(v, site->url(QStringLiteral("/1")));
    v.web->GoBack();
    settle(1000);
    say(history(v));
    scene("a fragment in the base address");
    armed = QStringLiteral("https://probe.example/dir/other.html");
    go(v, armed + QStringLiteral("#part"));
    settle(300);
    say(history(v));

    scene("NavigateToString");
    v.completed = false;
    say(hex(v.web->NavigateToString(L"<title>string</title>hello")));
    waitFor([&] { return v.completed; }, 3000);
    say(history(v));
    say(compact(page(v, QStringLiteral("[location.href, self.origin].join(' ')"))));
    v.web->Reload();
    settle(700);
    say(QStringLiteral("after a reload: ") + compact(page(v, QStringLiteral("document.title + ' ' + document.body.innerText"))));
    say(QStringLiteral("3 MB: ") + hex(v.web->NavigateToString(wide(QString(3 * 1024 * 1024, QLatin1Char('x'))))));
    settle(500);

    scene("local files");
    QTemporaryDir dir;
    const QString root = QDir(dir.path()).canonicalPath();
    QDir().mkpath(root + QStringLiteral("/granted/sub"));
    const auto put = [&](const QString &name, const QByteArray &data) {
        QFile file(root + name);
        if (file.open(QIODevice::WriteOnly))
            file.write(data);
    };
    for (const char *where : {"/granted/", "/"}) {
        put(QLatin1String(where) + QStringLiteral("p.png"), site->picture);
        put(QLatin1String(where) + QStringLiteral("s.js"), "window.scripts = (window.scripts || 0) + 1;");
        put(QLatin1String(where) + QStringLiteral("c.css"), "body { color: red }");
        put(QLatin1String(where) + QStringLiteral("f.html"), "<!doctype html><title>f</title>frame");
        put(QLatin1String(where) + QStringLiteral("t.txt"), QStringLiteral("Привет, Status").toUtf8());
    }
    QByteArray body = "<!doctype html><title>files</title>";
    for (const char *where : {"", "../"}) {
        const QByteArray at(where);
        body += "<img src='" + at + "p.png'><script src='" + at + "s.js'></script><link rel=stylesheet href='" + at + "c.css'><iframe src='" + at + "f.html'></iframe>"
                "<object data='" + at + "f.html'></object><embed src='" + at + "p.png'><video src='" + at + "v.mp4'></video><link rel=preload as=image href='" + at + "p.png?preload'>"
                "<style>@import url('" + at + "c.css?import'); @font-face { font-family: x" + (at.isEmpty() ? "" : "o") + "; src: url('" + at + "font.woff') } p" + (at.isEmpty() ? "" : "o")
                + " { font-family: x" + (at.isEmpty() ? "" : "o") + " }</style>";
    }
    body += "<p>x</p><po>x</po><script>const got = {}; for (const where of ['', '../']) {"
            "fetch(where + 't.txt').then(r => r.text()).then(t => got['fetch ' + where] = t, e => got['fetch ' + where] = String(e));"
            "try { const x = new XMLHttpRequest; x.open('GET', where + 't.txt?xhr', false); x.send(); got['xhr ' + where] = x.responseText; } catch (e) { got['xhr ' + where] = String(e); }"
            "try { new Worker(where + 's.js').onerror = e => got['worker ' + where] = 'error'; } catch (e) { got['worker ' + where] = String(e); } }</script>";
    put(QStringLiteral("/granted/page.html"), body);
    granted = root.section(QLatin1Char('/'), -1) + QStringLiteral("/granted/");
    say(QStringLiteral("filter ") + hex(web22->AddWebResourceRequestedFilterWithRequestSourceKinds(L"file://*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL, COREWEBVIEW2_WEB_RESOURCE_REQUEST_SOURCE_KINDS_ALL)));
    const QString local = QUrl::fromLocalFile(root).toString() + QLatin1Char('/');
    go(v, local + QStringLiteral("granted/page.html"));
    settle(1000);
    say(compact(page(v, QStringLiteral("JSON.stringify([[...document.images].map(i => i.naturalWidth), window.scripts, got, [...document.querySelectorAll('iframe,object')].map(f => { try { return f.contentDocument ? 'open' : 'closed' } catch (e) { return String(e) } })])"))));
    scene("a link out of the grant");
    page(v, QStringLiteral("location.href = '../f.html'; 1"));
    settle(700);
    say(QStringLiteral("shows '%1' at %2").arg(page(v, QStringLiteral("document.body.innerText")).toString().left(60), source(v)));
    scene("text file");
    go(v, local + QStringLiteral("granted/t.txt"));
    say(compact(page(v, QStringLiteral("document.characterSet + ' ' + document.body.innerText"))));
    scene("spellings of a file address");
    for (const char *spelling : {"granted/%66.html", "granted/sub/../f.html", "granted/sub/%2e%2e/f.html", "granted//f.html", "granted/F.HTML", "granted\\f.html", "granted/f.html?q=1#x", "granted/sub/..%2f..%2ff.html", "granted/f.html::$DATA", "granted/f.html."}) {
        say(QStringLiteral("-- ") + QLatin1String(spelling));
        v.loud = false;
        go(v, local + QLatin1String(spelling), 3000);
        v.loud = true;
        say(QStringLiteral("source %1, shows '%2'").arg(source(v).section(QLatin1Char('/'), -3), page(v, QStringLiteral("document.body.innerText")).toString().left(40)));
    }
    scene("http page asks for local files");
    quietly(v, site->url(QStringLiteral("/1")));
    say(compact(page(v, QStringLiteral("(() => { const i = new Image; i.src = '%1granted/p.png'; document.body.append(i); try { location.href = '%1granted/f.html'; } catch (e) { return String(e); } return 'asked'; })()").arg(local))));
    settle(700);
    say(source(v));
    v.web->remove_WebResourceRequested(token);
}

QString listing(const QString &folder)
{
    QStringList names;
    QDirIterator files(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        files.next();
        names << files.fileName() + QLatin1Char(':') + QString::number(files.fileInfo().size());
    }
    return names.join(QStringLiteral(", "));
}

struct Transfer
{
    ComPtr<ICoreWebView2DownloadOperation> operation;
    ComPtr<ICoreWebView2DownloadStartingEventArgs> args;
    ComPtr<ICoreWebView2Deferral> deferral;
};

void downloads(View &v, const QString &folder)
{
    static std::vector<std::shared_ptr<Transfer>> transfers;
    ComPtr<ICoreWebView2_4> web4;
    ComPtr<ICoreWebView2_13> web13;
    ComPtr<ICoreWebView2Profile> profile;
    v.web.As(&web4);
    v.web.As(&web13);
    web13->get_Profile(&profile);
    const QString own = QDir::toNativeSeparators(folder + QStringLiteral("/own"));
    LPWSTR was = nullptr;
    profile->get_DefaultDownloadFolderPath(&was);
    say(QStringLiteral("default folder %1, new one %2").arg(take(was), hex(profile->put_DefaultDownloadFolderPath(wide(own)))));

    const auto state = [](ICoreWebView2DownloadOperation *operation) {
        COREWEBVIEW2_DOWNLOAD_STATE now = {};
        COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON reason = {};
        INT64 received = 0, total = 0;
        BOOL can = FALSE;
        LPWSTR path = nullptr;
        operation->get_State(&now);
        operation->get_InterruptReason(&reason);
        operation->get_BytesReceived(&received);
        operation->get_TotalBytesToReceive(&total);
        operation->get_CanResume(&can);
        operation->get_ResultFilePath(&path);
        return QStringLiteral("state %1 reason %2 can resume %3, %4 of %5, %6").arg(int(now)).arg(int(reason)).arg(can).arg(received).arg(total).arg(take(path).section(QLatin1Char('\\'), -2));
    };
    static std::function<QString(ICoreWebView2DownloadOperation *)> tell;
    tell = state;
    EventRegistrationToken token = {};
    web4->add_DownloadStarting(Callback<ICoreWebView2DownloadStartingEventHandler>([](ICoreWebView2 *, ICoreWebView2DownloadStartingEventArgs *args) -> HRESULT {
        auto transfer = std::make_shared<Transfer>();
        transfer->args = args;
        args->get_DownloadOperation(&transfer->operation);
        args->put_Handled(TRUE);
        args->GetDeferral(&transfer->deferral);
        LPWSTR uri = nullptr, type = nullptr, disposition = nullptr;
        transfer->operation->get_Uri(&uri);
        transfer->operation->get_MimeType(&type);
        transfer->operation->get_ContentDisposition(&disposition);
        say(QStringLiteral("download %1 type '%2' disposition '%3' ").arg(take(uri), take(type), take(disposition)) + tell(transfer->operation.Get()));
        EventRegistrationToken changes = {};
        ICoreWebView2DownloadOperation *operation = transfer->operation.Get();
        operation->add_StateChanged(Callback<ICoreWebView2StateChangedEventHandler>([](ICoreWebView2DownloadOperation *sender, IUnknown *) -> HRESULT {
            say(QStringLiteral("now ") + tell(sender));
            return S_OK;
        }).Get(), &changes);
        transfers.push_back(transfer);
        return S_OK;
    }).Get(), &token);
    const auto start = [&](const char *path) {
        const size_t had = transfers.size();
        v.web->Navigate(wide(site->url(QLatin1String(path))));
        waitFor([&] { return transfers.size() > had; }, 5000);
        return transfers.size() > had ? transfers.back() : nullptr;
    };

    scene("small download, accepted after a second");
    quietly(v, site->url(QStringLiteral("/1")));
    if (auto transfer = start("/attachment")) {
        settle(1000);
        say(QStringLiteral("waiting: ") + tell(transfer->operation.Get()) + QStringLiteral("; own folder: ") + listing(own));
        const QString target = QDir::toNativeSeparators(folder + QStringLiteral("/chosen/new folder/saved.txt"));
        say(QStringLiteral("path %1").arg(hex(transfer->args->put_ResultFilePath(wide(target)))));
        transfer->deferral->Complete();
        settle(1000);
        say(QStringLiteral("after: ") + tell(transfer->operation.Get()) + QStringLiteral("; chosen: ") + listing(folder + QStringLiteral("/chosen")) + QStringLiteral("; own: ") + listing(own));
    }
    scene("slow download: waiting, pause, resume, cancel");
    if (auto transfer = start("/slow.bin")) {
        settle(700);
        say(QStringLiteral("waiting: ") + tell(transfer->operation.Get()) + QStringLiteral("; own: ") + listing(own));
        transfer->args->put_ResultFilePath(wide(QDir::toNativeSeparators(folder + QStringLiteral("/chosen/slow.bin"))));
        transfer->deferral->Complete();
        settle(500);
        say(QStringLiteral("running: ") + tell(transfer->operation.Get()) + QStringLiteral("; chosen: ") + listing(folder + QStringLiteral("/chosen")));
        say(QStringLiteral("Pause ") + hex(transfer->operation->Pause()));
        settle(600);
        say(QStringLiteral("paused: ") + tell(transfer->operation.Get()));
        say(QStringLiteral("Resume ") + hex(transfer->operation->Resume()));
        settle(500);
        say(QStringLiteral("resumed: ") + tell(transfer->operation.Get()) + QStringLiteral("; range ") + QString::fromUtf8(site->header("/slow.bin", "range")));
        say(QStringLiteral("Cancel ") + hex(transfer->operation->Cancel()));
        settle(500);
        say(QStringLiteral("cancelled: ") + tell(transfer->operation.Get()) + QStringLiteral("; chosen: ") + listing(folder + QStringLiteral("/chosen")));
    }
    scene("refused while waiting");
    if (auto transfer = start("/slow.bin")) {
        settle(300);
        transfer->args->put_Cancel(TRUE);
        transfer->deferral->Complete();
        settle(500);
        say(QStringLiteral("refused: ") + tell(transfer->operation.Get()) + QStringLiteral("; own: ") + listing(own));
    }
    scene("onto a file that exists");
    if (auto transfer = start("/attachment")) {
        transfer->args->put_ResultFilePath(wide(QDir::toNativeSeparators(folder + QStringLiteral("/chosen/new folder/saved.txt"))));
        transfer->deferral->Complete();
        settle(700);
        say(tell(transfer->operation.Get()) + QStringLiteral("; chosen: ") + listing(folder + QStringLiteral("/chosen")));
    }
    scene("blob and data links by script");
    quietly(v, site->url(QStringLiteral("/1")));
    page(v, QStringLiteral("(() => { const a = document.createElement('a'); a.href = 'data:text/plain,hi'; a.download = 'd.txt'; document.body.append(a); a.click(); })()"));
    settle(700);
    page(v, QStringLiteral("(() => { const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob(['hi'])); a.download = 'b.txt'; document.body.append(a); a.click(); })()"));
    settle(700);
    page(v, QStringLiteral("(() => { const a = document.createElement('a'); a.href = '/1'; a.download = 'page.html'; document.body.append(a); a.click(); })()"));
    settle(700);
    for (const auto &transfer : transfers) {
        transfer->args->put_Cancel(TRUE);
        transfer->deferral->Complete();
    }

    scene("an address on request, through a second view of the profile");
    if (auto helper = createView(QStringLiteral("helper"), QStringLiteral("probe"), false, parking)) {
        ComPtr<ICoreWebView2_4> helper4;
        helper->web.As(&helper4);
        static std::shared_ptr<Transfer> explicitOne;
        explicitOne.reset();
        helper4->add_DownloadStarting(Callback<ICoreWebView2DownloadStartingEventHandler>([](ICoreWebView2 *, ICoreWebView2DownloadStartingEventArgs *args) -> HRESULT {
            explicitOne = std::make_shared<Transfer>();
            explicitOne->args = args;
            args->get_DownloadOperation(&explicitOne->operation);
            args->put_Handled(TRUE);
            args->GetDeferral(&explicitOne->deferral);
            say(QStringLiteral("helper downloads ") + tell(explicitOne->operation.Get()));
            return S_OK;
        }).Get(), &token);
        View *raw = helper.get();
        listen(*helper, L"Fetch.requestPaused", [raw](const QJsonObject &event) {
            say(QStringLiteral("paused %1 status %2").arg(event.value(QStringLiteral("request")).toObject().value(QStringLiteral("url")).toString()).arg(event.value(QStringLiteral("responseStatusCode")).toInt()));
            QJsonArray headers = event.value(QStringLiteral("responseHeaders")).toArray();
            headers.append(QJsonObject{{QStringLiteral("name"), QStringLiteral("Content-Disposition")}, {QStringLiteral("value"), QStringLiteral("attachment")}});
            QJsonObject params{{QStringLiteral("requestId"), event.value(QStringLiteral("requestId"))}, {QStringLiteral("responseHeaders"), headers}, {QStringLiteral("responseCode"), event.value(QStringLiteral("responseStatusCode"))}};
            raw->web->CallDevToolsProtocolMethod(L"Fetch.continueResponse", wide(compact(params)), Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
                [](HRESULT code, LPCWSTR json) -> HRESULT { say(QStringLiteral("continueResponse %1 %2").arg(hex(code), QString::fromWCharArray(json))); return S_OK; }).Get());
        });
        QJsonObject pattern{{QStringLiteral("requestStage"), QStringLiteral("Response")}};
        say(QStringLiteral("Fetch.enable ") + compact(cdp(*helper, L"Fetch.enable", {{QStringLiteral("patterns"), QJsonArray{pattern}}})));
        for (const char *path : {"/1", "/plain.txt", "/slow.bin", "/404"}) {
            say(QStringLiteral("-- ") + QLatin1String(path));
            explicitOne.reset();
            helper->web->Navigate(wide(site->url(QLatin1String(path))));
            if (!waitFor([&] { return explicitOne != nullptr; }, 4000)) {
                say(QStringLiteral("no download"));
                continue;
            }
            explicitOne->args->put_ResultFilePath(wide(QDir::toNativeSeparators(folder + QStringLiteral("/explicit") + QString::fromLatin1(path).replace(QLatin1Char('/'), QLatin1Char('-')))));
            explicitOne->deferral->Complete();
            settle(600);
            say(tell(explicitOne->operation.Get()));
        }
        say(QStringLiteral("cookie sent %1, files %2").arg(QString::fromUtf8(site->header("/1", "cookie")), listing(folder)));
        // Does a running download outlive its view?
        explicitOne.reset();
        helper->web->Navigate(wide(site->url(QStringLiteral("/slow.bin"))));
        waitFor([&] { return explicitOne != nullptr; }, 4000);
        if (explicitOne) {
            explicitOne->args->put_ResultFilePath(wide(QDir::toNativeSeparators(folder + QStringLiteral("/outlive.bin"))));
            explicitOne->deferral->Complete();
            settle(400);
            helper->controller->Close();
            settle(3000);
            say(QStringLiteral("after Close: files %1").arg(listing(folder)));
        }
        explicitOne.reset();
    }
    transfers.clear();
    web4->remove_DownloadStarting(token);
}

// A transfer that the server breaks off: what is told, and when.
void broken(const QString &folder)
{
    const auto watchOne = [&folder](const QString &label, const QString &path, bool asked, bool keepEarlier, bool setPathAgain) {
        scene(qPrintable(label));
        auto helper = createView(QStringLiteral("helper"), QStringLiteral("probe"), false, parking);
        if (!helper)
            return;
        helper->loud = false;
        ComPtr<ICoreWebView2_4> helper4;
        helper->web.As(&helper4);
        const auto operation = std::make_shared<ComPtr<ICoreWebView2DownloadOperation>>();
        const auto tell = [](ICoreWebView2DownloadOperation *one) {
            COREWEBVIEW2_DOWNLOAD_STATE state = {};
            COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON reason = {};
            INT64 received = 0;
            BOOL can = FALSE;
            LPWSTR path = nullptr;
            one->get_State(&state);
            one->get_InterruptReason(&reason);
            one->get_BytesReceived(&received);
            one->get_CanResume(&can);
            one->get_ResultFilePath(&path);
            return QStringLiteral("state %1 reason %2 received %3 can resume %4 path %5").arg(int(state)).arg(int(reason)).arg(received).arg(can).arg(take(path));
        };
        EventRegistrationToken token = {};
        const auto earlier = std::make_shared<std::vector<ComPtr<ICoreWebView2DownloadOperation>>>();
        helper4->add_DownloadStarting(Callback<ICoreWebView2DownloadStartingEventHandler>([=, first = true](ICoreWebView2 *, ICoreWebView2DownloadStartingEventArgs *args) mutable -> HRESULT {
            args->put_Handled(TRUE);
            if (keepEarlier && *operation)
                earlier->push_back(*operation);
            args->get_DownloadOperation(operation->ReleaseAndGetAddressOf());
            say(QStringLiteral("starts: ") + tell(operation->Get()));
            if (first || setPathAgain)
                args->put_ResultFilePath(wide(QDir::toNativeSeparators(folder + QStringLiteral("/broken/") + label + QStringLiteral(".bin"))));
            first = false;
            EventRegistrationToken changes = {};
            (*operation)->add_StateChanged(Callback<ICoreWebView2StateChangedEventHandler>([tell](ICoreWebView2DownloadOperation *sender, IUnknown *) -> HRESULT {
                say(QStringLiteral("now ") + tell(sender));
                return S_OK;
            }).Get(), &changes);
            return S_OK;
        }).Get(), &token);
        if (asked) {
            View *raw = helper.get();
            listen(*helper, L"Fetch.requestPaused", [raw](const QJsonObject &event) {
                const int status = event.value(QStringLiteral("responseStatusCode")).toInt();
                say(QStringLiteral("paused, status %1 error '%2'").arg(status).arg(event.value(QStringLiteral("responseErrorReason")).toString()));
                QJsonObject params{{QStringLiteral("requestId"), event.value(QStringLiteral("requestId"))}};
                if (status) {
                    QJsonArray headers = event.value(QStringLiteral("responseHeaders")).toArray();
                    headers.append(QJsonObject{{QStringLiteral("name"), QStringLiteral("Content-Disposition")}, {QStringLiteral("value"), QStringLiteral("attachment")}});
                    params.insert(QStringLiteral("responseHeaders"), headers);
                    params.insert(QStringLiteral("responseCode"), status);
                }
                raw->web->CallDevToolsProtocolMethod(L"Fetch.continueResponse", wide(compact(params)), Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
                    [](HRESULT code, LPCWSTR json) -> HRESULT { say(QStringLiteral("continueResponse %1 %2").arg(hex(code), QString::fromWCharArray(json))); return S_OK; }).Get());
            });
            const QJsonObject pattern{{QStringLiteral("requestStage"), QStringLiteral("Response")}};
            cdp(*helper, L"Fetch.enable", {{QStringLiteral("patterns"), QJsonArray{pattern}}});
        }
        site->requests.clear();
        helper->web->Navigate(wide(site->url(path)));
        qsizetype told = 0;
        for (int i = 0; i < 16; ++i) {
            settle(500);
            for (; told < site->requests.size(); ++told) {
                const QByteArray text = site->requests.at(told).text.toLower();
                const qsizetype range = text.indexOf("range: ");
                say(QStringLiteral("request %1 %2").arg(told + 1).arg(range < 0 ? QStringLiteral("whole") : QString::fromUtf8(text.mid(range, 40).split('\r').value(0))));
            }
        }
        if (*operation)
            say(QStringLiteral("in the end: ") + tell(operation->Get()));
        helper->receivers.clear();
        helper->controller->Close();
    };
    watchOne(QStringLiteral("kept, path once, breaks always"), QStringLiteral("/breaks.bin"), true, true, false);
    watchOne(QStringLiteral("dropped, path once, breaks always"), QStringLiteral("/breaks.bin"), true, false, false);
    watchOne(QStringLiteral("dropped, path again, breaks always"), QStringLiteral("/breaks.bin"), true, false, true);
    watchOne(QStringLiteral("kept, path once, breaks first"), QStringLiteral("/breaks-first.bin"), true, true, false);
    watchOne(QStringLiteral("dropped, path once, breaks first"), QStringLiteral("/breaks-first.bin"), true, false, false);

    // As a page's download: the host answers later, through the deferral.
    struct Held
    {
        ComPtr<ICoreWebView2DownloadStartingEventArgs> args;
        ComPtr<ICoreWebView2Deferral> deferral;
        ComPtr<ICoreWebView2DownloadOperation> first, newest;
    };
    const auto held = [&folder](const QString &label, const QString &path, int answerAfterMs) {
        scene(qPrintable(label));
        auto helper = createView(QStringLiteral("helper"), QStringLiteral("probe"), false, parking);
        if (!helper)
            return;
        helper->loud = false;
        ComPtr<ICoreWebView2_4> helper4;
        helper->web.As(&helper4);
        const auto state = std::make_shared<Held>();
        const auto tell = [](ICoreWebView2DownloadOperation *one) {
            COREWEBVIEW2_DOWNLOAD_STATE state = {};
            COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON reason = {};
            INT64 received = 0;
            LPWSTR path = nullptr;
            one->get_State(&state);
            one->get_InterruptReason(&reason);
            one->get_BytesReceived(&received);
            one->get_ResultFilePath(&path);
            return QStringLiteral("state %1 reason %2 received %3 path %4").arg(int(state)).arg(int(reason)).arg(received).arg(take(path));
        };
        EventRegistrationToken token = {};
        helper4->add_DownloadStarting(Callback<ICoreWebView2DownloadStartingEventHandler>([state, tell](ICoreWebView2 *, ICoreWebView2DownloadStartingEventArgs *args) -> HRESULT {
            ComPtr<ICoreWebView2DownloadOperation> operation;
            args->get_DownloadOperation(&operation);
            say(QStringLiteral("starts: ") + tell(operation.Get()));
            args->put_Handled(TRUE);
            state->newest = operation;
            if (!state->args) {
                state->args = args;
                state->first = operation;
                args->GetDeferral(&state->deferral);
            }
            EventRegistrationToken changes = {};
            operation->add_StateChanged(Callback<ICoreWebView2StateChangedEventHandler>([tell](ICoreWebView2DownloadOperation *sender, IUnknown *) -> HRESULT {
                say(QStringLiteral("now ") + tell(sender));
                return S_OK;
            }).Get(), &changes);
            return S_OK;
        }).Get(), &token);
        site->requests.clear();
        helper->web->Navigate(wide(site->url(path)));
        waitFor([&] { return bool(state->args); }, 10000);
        settle(answerAfterMs);
        if (!state->args)
            return;
        const QString file = folder + QStringLiteral("/held/") + label + QStringLiteral(".bin");
        say(QStringLiteral("before the answer, first ") + tell(state->first.Get()));
        say(QStringLiteral("before the answer, newest ") + tell(state->newest.Get()));
        say(QStringLiteral("path %1").arg(hex(state->args->put_ResultFilePath(wide(QDir::toNativeSeparators(file))))));
        say(QStringLiteral("complete %1").arg(hex(state->deferral->Complete())));
        say(QStringLiteral("after the answer, newest ") + tell(state->newest.Get()));
        settle(8000);
        for (const auto &request : site->requests) {
            const QByteArray text = request.text.toLower();
            const qsizetype range = text.indexOf("range: ");
            say(QStringLiteral("request ") + (range < 0 ? QStringLiteral("whole") : QString::fromUtf8(text.mid(range, 40).split('\r').value(0))));
        }
        say(QStringLiteral("in the end, first ") + tell(state->first.Get()));
        say(QStringLiteral("in the end, newest ") + tell(state->newest.Get()));
        const QFileInfo result(file);
        say(QStringLiteral("file %1 %2 bytes").arg(result.exists() ? QStringLiteral("there") : QStringLiteral("not there")).arg(result.size()));
        helper->receivers.clear();
        helper->controller->Close();
    };
    held(QStringLiteral("held a moment, breaks first"), QStringLiteral("/breaks-first.bin"), 100);
    held(QStringLiteral("held 4 s, breaks first"), QStringLiteral("/breaks-first.bin"), 4000);
    held(QStringLiteral("held 4 s, breaks always"), QStringLiteral("/breaks.bin"), 4000);
    held(QStringLiteral("held 1.2 s, breaks always"), QStringLiteral("/breaks.bin"), 1200);
    held(QStringLiteral("held 4 s, breaks and is gone"), QStringLiteral("/breaks-once.bin"), 4000);
}

// Two transfers of one address, each broken once: what tells which one goes on?
void twins(const QString &folder)
{
    auto helper = createView(QStringLiteral("helper"), QStringLiteral("probe"), false, parking);
    if (!helper)
        return;
    helper->loud = false;
    ComPtr<ICoreWebView2_4> helper4;
    helper->web.As(&helper4);
    const auto all = std::make_shared<std::vector<ComPtr<ICoreWebView2DownloadOperation>>>();
    const auto tell = [all] {
        QStringList texts;
        for (size_t i = 0; i < all->size(); ++i) {
            COREWEBVIEW2_DOWNLOAD_STATE state = {};
            COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON reason = {};
            INT64 received = 0;
            all->at(i)->get_State(&state);
            all->at(i)->get_InterruptReason(&reason);
            all->at(i)->get_BytesReceived(&received);
            texts << QStringLiteral("%1: state %2 reason %3 at %4").arg(i).arg(int(state)).arg(int(reason)).arg(received);
        }
        return texts.join(QStringLiteral(" | "));
    };
    const auto round = std::make_shared<int>(0);
    EventRegistrationToken token = {};
    helper4->add_DownloadStarting(Callback<ICoreWebView2DownloadStartingEventHandler>([=](ICoreWebView2 *, ICoreWebView2DownloadStartingEventArgs *args) -> HRESULT {
        args->put_Handled(TRUE);
        ComPtr<ICoreWebView2DownloadOperation> operation;
        args->get_DownloadOperation(&operation);
        const int index = int(all->size());
        const int now = *round;
        all->push_back(operation);
        args->put_ResultFilePath(wide(QDir::toNativeSeparators(folder + QStringLiteral("/twins/%1-%2.bin").arg(now).arg(index))));
        say(QStringLiteral("%1 starts; ").arg(index) + tell());
        EventRegistrationToken changes = {};
        operation->add_StateChanged(Callback<ICoreWebView2StateChangedEventHandler>([=](ICoreWebView2DownloadOperation *, IUnknown *) -> HRESULT {
            if (now == *round)
                say(QStringLiteral("%1 changes; ").arg(index) + tell());
            return S_OK;
        }).Get(), &changes);
        COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON reason = {};
        operation->get_InterruptReason(&reason);
        if (!reason)
            return S_OK;
        ComPtr<ICoreWebView2Deferral> deferral;
        args->GetDeferral(&deferral);
        for (int ms : {0, 20, 50, 100, 200}) {
            QTimer::singleShot(ms, qApp, [=] {
                if (now == *round)
                    say(QStringLiteral("%1 after %2 ms; ").arg(index).arg(ms) + tell());
                if (ms == 200)
                    deferral->Complete();
            });
        }
        return S_OK;
    }).Get(), &token);

    for (int apart : {0, 60, 200, 500, 0, 60, 200, 500, 0, 60, 200, 500}) {
        ++*round;
        scene(qPrintable(QStringLiteral("twins, round %1, %2 ms apart").arg(*round).arg(apart)));
        all->clear();
        site->requests.clear();
        helper->web->Navigate(wide(site->url(QStringLiteral("/twin.bin"))));
        waitFor([&] { return all->size() == 1; }, 5000);
        settle(apart);
        helper->web->Navigate(wide(site->url(QStringLiteral("/twin.bin"))));
        qsizetype told = 0;
        for (int i = 0; i < 100; ++i) {
            settle(50);
            for (; told < site->requests.size(); ++told) {
                const QByteArray text = site->requests.at(told).text;
                const auto header = [&text](const char *name) {
                    const qsizetype at = text.toLower().indexOf("\n" + QByteArray(name) + ": ") + 1;
                    return at == 0 ? QStringLiteral("no ") + QLatin1String(name) : QString::fromUtf8(text.mid(at, 60).split('\r').value(0));
                };
                say(QStringLiteral("request %1: %2, %3").arg(told + 1).arg(header("range"), header("if-range")));
            }
        }
        say(QStringLiteral("in the end; ") + tell());
        say(listing(folder + QStringLiteral("/twins")));
    }
    ++*round;
    helper->receivers.clear();
    helper->controller->Close();
}

// A transfer breaks off while another file waits for its path.
void waiting(const QString &folder)
{
    auto helper = createView(QStringLiteral("waiting"), QStringLiteral("probe"), false, parking);
    if (!helper)
        return;
    helper->loud = false;
    ComPtr<ICoreWebView2_4> helper4;
    helper->web.As(&helper4);
    struct Known
    {
        ComPtr<ICoreWebView2DownloadOperation> operation;
        QString address;
        bool answered = true;
    };
    const auto all = std::make_shared<std::vector<Known>>();
    const auto round = std::make_shared<int>(0);
    const auto hold = std::make_shared<int>(0);
    const auto stateOf = [](const Known &known) {
        COREWEBVIEW2_DOWNLOAD_STATE state = {};
        known.operation->get_State(&state);
        return int(state);
    };
    const auto tell = [=] {
        QStringList texts;
        for (size_t i = 0; i < all->size(); ++i) {
            COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON reason = {};
            INT64 received = 0;
            all->at(i).operation->get_InterruptReason(&reason);
            all->at(i).operation->get_BytesReceived(&received);
            texts << QStringLiteral("%1 %2: state %3 reason %4 at %5%6").arg(i).arg(all->at(i).address).arg(stateOf(all->at(i))).arg(int(reason))
                         .arg(received).arg(all->at(i).answered ? QString() : QStringLiteral(" waits"));
        }
        return texts.join(QStringLiteral(" | "));
    };
    EventRegistrationToken token = {};
    helper->web->add_PermissionRequested(Callback<ICoreWebView2PermissionRequestedEventHandler>([](ICoreWebView2 *, ICoreWebView2PermissionRequestedEventArgs *args) -> HRESULT {
        args->put_State(COREWEBVIEW2_PERMISSION_STATE_ALLOW);
        return S_OK;
    }).Get(), &token);
    helper4->add_DownloadStarting(Callback<ICoreWebView2DownloadStartingEventHandler>([=](ICoreWebView2 *, ICoreWebView2DownloadStartingEventArgs *args) -> HRESULT {
        args->put_Handled(TRUE);
        ComPtr<ICoreWebView2DownloadOperation> operation;
        args->get_DownloadOperation(&operation);
        LPWSTR uri = nullptr;
        operation->get_Uri(&uri);
        COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON reason = {};
        operation->get_InterruptReason(&reason);
        const int index = int(all->size());
        const int now = *round;
        all->push_back({operation, take(uri).section(QLatin1Char('/'), 3), true});
        args->put_ResultFilePath(wide(QDir::toNativeSeparators(folder + QStringLiteral("/waiting/%1-%2.bin").arg(now).arg(index))));
        EventRegistrationToken changes = {};
        operation->add_StateChanged(Callback<ICoreWebView2StateChangedEventHandler>([=](ICoreWebView2DownloadOperation *, IUnknown *) -> HRESULT {
            if (now == *round)
                say(QStringLiteral("%1 changes; ").arg(index) + tell());
            return S_OK;
        }).Get(), &changes);
        if (reason || index == 0 || !*hold) {
            say(QStringLiteral("%1 starts; ").arg(index) + tell());
            return S_OK;
        }
        all->back().answered = false;
        say(QStringLiteral("%1 starts and waits; ").arg(index) + tell());
        ComPtr<ICoreWebView2Deferral> deferral;
        args->GetDeferral(&deferral);
        QTimer::singleShot(*hold, qApp, [=] {
            if (now == *round) {
                all->at(size_t(index)).answered = true;
                say(QStringLiteral("%1 gets its path; ").arg(index) + tell());
            }
            deferral->Complete();
        });
        return S_OK;
    }).Get(), &token);

    struct Case
    {
        const char *first;
        const char *second;
        bool byPage;
        int hold;
        int before; // ms before the first one breaks
    };
    std::vector<Case> cases;
    for (int again = 0; again < 2; ++again) {
        for (int before = 80; before >= -40; before -= 5) {
            cases.push_back({"/quick-breaks.bin", "/quick-breaks.bin", true, 30, before});
            cases.push_back({"/quick-breaks.bin", "/quick.bin", true, 0, before});
            cases.push_back({"/quick-breaks.bin", "/quick-breaks.bin", false, 0, before});
        }
    }
    const auto start = [&](const char *path, bool byPage) {
        const QString address = site->url(QLatin1String(path));
        if (byPage)
            helper->web->ExecuteScript(wide(QStringLiteral("location.href = '%1'; 1").arg(address)), nullptr);
        else
            helper->web->Navigate(wide(address));
    };
    int bad = 0;
    for (const Case &c : cases) {
        ++*round;
        scene(qPrintable(QStringLiteral("waiting, round %1: %2 then %3 started %4 ms before the break, held %5 ms, by the %6").arg(*round)
                             .arg(QLatin1String(c.first), QLatin1String(c.second)).arg(c.before)
                             .arg(c.hold).arg(c.byPage ? QStringLiteral("page") : QStringLiteral("host"))));
        quietly(*helper, site->url(QStringLiteral("/1")));
        all->clear();
        site->requests.clear();
        site->broken = 0;
        *hold = c.hold;
        bool started = false;
        site->breaksAfter = 400;
        site->beforeBreak = c.before;
        site->breaksSoon = [&] {
            site->breaksSoon = nullptr;
            started = true;
            start(c.second, c.byPage);
        };
        start(c.first, c.byPage);
        waitFor([&] { return started; }, 5000);
        const auto over = [&] {
            int ended = 0;
            for (const Known &known : *all)
                ended += known.answered && stateOf(known) != COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS;
            return ended >= 2;
        };
        const bool ended = waitFor(over, 4000);
        const bool whole = ended && !tell().contains(QStringLiteral("state 1"));
        bad += !whole;
        say(QStringLiteral("%1, %2 requests; ").arg(whole ? QStringLiteral("both ended") : QStringLiteral("NOT BOTH ENDED WELL")).arg(site->requests.size()) + tell());
        for (const Known &known : *all)
            known.operation->Cancel();
        settle(60);
    }
    say(QStringLiteral("bad rounds: %1 of %2").arg(bad).arg(cases.size()));
    ++*round;
    say(listing(folder + QStringLiteral("/waiting")));
    helper->receivers.clear();
    helper->controller->Close();
}

void profilesAndClearing(View &v, const QString &data)
{
    scene("private views");
    QElapsedTimer timer;
    timer.start();
    auto one = createView(QStringLiteral("private one"), QStringLiteral("private-1"), true, parking);
    auto two = createView(QStringLiteral("private two"), QStringLiteral("private-2"), true, parking);
    auto same = createView(QStringLiteral("private one again"), QStringLiteral("private-1"), true, parking);
    auto open = createView(QStringLiteral("same name, not private"), QStringLiteral("private-1"), false, parking);
    if (!one || !two || !same || !open)
        return;
    for (View *view : {one.get(), two.get(), same.get(), open.get()}) {
        view->loud = false;
        go(*view, site->url(QStringLiteral("/login")));
        go(*view, site->url(QStringLiteral("/echo")));
        say(view->name + QStringLiteral(": cookie ") + QString::fromUtf8(site->header("/echo", "cookie")) + QStringLiteral(", stored ") + page(*view, QStringLiteral("String(localStorage.k)")).toString());
        page(*view, QStringLiteral("localStorage.k = '") + view->name + QStringLiteral("'; 1"));
    }
    for (View *view : {one.get(), two.get(), same.get(), open.get()})
        say(view->name + QStringLiteral(" reads ") + page(*view, QStringLiteral("String(localStorage.k)")).toString());
    const auto folders = [&] { return QDir(data + QStringLiteral("/EBWebView")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).join(QLatin1Char(' ')); };
    say(QStringLiteral("folders: ") + folders());
    for (View *view : {one.get(), two.get(), same.get()}) {
        ComPtr<ICoreWebView2_13> web13;
        ComPtr<ICoreWebView2Profile> profile;
        LPWSTR path = nullptr;
        view->web.As(&web13);
        web13->get_Profile(&profile);
        profile->get_ProfilePath(&path);
        const QString where = take(path);
        QDirIterator files(where, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        qint64 size = 0;
        int count = 0;
        while (files.hasNext()) {
            files.next();
            size += files.fileInfo().size();
            ++count;
        }
        say(QStringLiteral("%1 at %2: %3 files, %4 bytes").arg(view->name, where.section(QLatin1Char('\\'), -2)).arg(count).arg(size));
    }
    ComPtr<ICoreWebView2_13> two13;
    ComPtr<ICoreWebView2Profile> profileTwo;
    ComPtr<ICoreWebView2Profile8> eight;
    two->web.As(&two13);
    two13->get_Profile(&profileTwo);
    profileTwo.As(&eight);
    say(QStringLiteral("Delete %1").arg(eight ? hex(eight->Delete()) : QStringLiteral("missing")));
    settle(1000);
    say(QStringLiteral("folders: ") + folders());
    for (View *view : {one.get(), same.get(), open.get()})
        view->controller->Close();
    settle(500);
    auto after = createView(QStringLiteral("private-1 after all closed"), QStringLiteral("private-1"), true, parking);
    if (after) {
        after->loud = false;
        go(*after, site->url(QStringLiteral("/echo")));
        say(QStringLiteral("cookie ") + QString::fromUtf8(site->header("/echo", "cookie")));
        after->controller->Close();
    }

    scene("clearing");
    v.loud = false;
    ComPtr<ICoreWebView2_13> web13;
    ComPtr<ICoreWebView2Profile> profile;
    ComPtr<ICoreWebView2Profile2> profile2;
    v.web.As(&web13);
    web13->get_Profile(&profile);
    profile.As(&profile2);
    const auto fill = [&] { go(v, site->url(QStringLiteral("/login"))); go(v, site->url(QStringLiteral("/echo"))); };
    const auto report = [&](const char *what) {
        const int before = site->count("/cached.js");
        go(v, site->url(QStringLiteral("/echo")));
        say(QStringLiteral("%1: cookie %2, stored %3, script fetched again %4").arg(QLatin1String(what), QString::fromUtf8(site->header("/echo", "cookie")),
            page(v, QStringLiteral("String(localStorage.k)")).toString()).arg(site->count("/cached.js") - before));
    };
    const auto clear = [&](COREWEBVIEW2_BROWSING_DATA_KINDS kinds) {
        bool done = false;
        HRESULT code = E_PENDING;
        const qint64 started = watch.elapsed();
        profile2->ClearBrowsingData(kinds, Callback<ICoreWebView2ClearBrowsingDataCompletedHandler>([&](HRESULT result) -> HRESULT {
            code = result;
            done = true;
            return S_OK;
        }).Get());
        waitFor([&] { return done; }, 10000);
        say(QStringLiteral("cleared %1 in %2 ms").arg(hex(code)).arg(watch.elapsed() - started));
    };
    fill();
    report("full");
    clear(COREWEBVIEW2_BROWSING_DATA_KINDS_DISK_CACHE);
    report("after the cache");
    clear(COREWEBVIEW2_BROWSING_DATA_KINDS_COOKIES);
    report("after the cookies");
    clear(COREWEBVIEW2_BROWSING_DATA_KINDS_ALL_DOM_STORAGE);
    say(QStringLiteral("without a load: stored ") + page(v, QStringLiteral("String(localStorage.k)")).toString());
    report("after the storage");
    fill();
    say(compact(cdp(v, L"Storage.clearDataForOrigin", {{QStringLiteral("origin"), site->url(QString())}, {QStringLiteral("storageTypes"), QStringLiteral("all")}})));
    say(QStringLiteral("without a load: stored ") + page(v, QStringLiteral("String(localStorage.k)")).toString());
    report("after the site");
    v.loud = true;
}

QString windowsUnder(HWND parent)
{
    QStringList found;
    EnumChildWindows(parent, [](HWND child, LPARAM list) -> BOOL {
        wchar_t name[128] = L"";
        RECT area = {};
        GetClassNameW(child, name, 128);
        GetWindowRect(child, &area);
        reinterpret_cast<QStringList *>(list)->append(QStringLiteral("%1 visible %2 %3x%4").arg(QString::fromWCharArray(name)).arg(IsWindowVisible(child))
            .arg(area.right - area.left).arg(area.bottom - area.top));
        return TRUE;
    }, reinterpret_cast<LPARAM>(&found));
    return found.join(QStringLiteral("; "));
}

void snapshotsAndWindows(View &v)
{
    const HWND host = HWND(view->winId());
    const auto snapshot = [&](const char *what) {
        ComPtr<IStream> stream;
        stream.Attach(SHCreateMemStream(nullptr, 0));
        bool done = false;
        HRESULT code = E_PENDING;
        const qint64 started = watch.elapsed();
        const HRESULT called = v.web->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, stream.Get(),
            Callback<ICoreWebView2CapturePreviewCompletedHandler>([&](HRESULT result) -> HRESULT {
                code = result;
                done = true;
                return S_OK;
            }).Get());
        const bool answered = waitFor([&] { return done || FAILED(called); }, 5000);
        STATSTG stat = {};
        stream->Stat(&stat, STATFLAG_NONAME);
        QByteArray bytes(int(stat.cbSize.QuadPart), Qt::Uninitialized);
        LARGE_INTEGER zero = {};
        ULONG read = 0;
        stream->Seek(zero, STREAM_SEEK_SET, nullptr);
        stream->Read(bytes.data(), ULONG(bytes.size()), &read);
        const QImage image = QImage::fromData(bytes);
        say(QStringLiteral("%1: call %2, answered %3 %4, %5x%6 in %7 ms, middle %8").arg(QLatin1String(what), hex(called)).arg(answered).arg(hex(code)).arg(image.width()).arg(image.height())
            .arg(watch.elapsed() - started).arg(image.isNull() ? QString() : image.pixelColor(image.width() / 2, image.height() / 2).name()));
    };
    scene("snapshots and windows");
    quietly(v, site->url(QStringLiteral("/1")));
    page(v, QStringLiteral("document.body.style.background = '#00c800'; 1"));
    settle(300);
    say(QStringLiteral("shown: ") + windowsUnder(host));
    snapshot("shown");
    v.controller->put_IsVisible(FALSE);
    settle(300);
    say(QStringLiteral("hidden: ") + windowsUnder(host) + QStringLiteral("; page ") + page(v, QStringLiteral("document.visibilityState")).toString());
    snapshot("hidden");
    v.controller->put_IsVisible(TRUE);
    settle(200);
    say(QStringLiteral("to the parking window: ") + hex(v.controller->put_ParentWindow(parking)));
    settle(300);
    say(QStringLiteral("host: ") + windowsUnder(host) + QStringLiteral(" | parking: ") + windowsUnder(parking) + QStringLiteral("; page ") + page(v, QStringLiteral("document.visibilityState")).toString());
    snapshot("parked");
    say(QStringLiteral("load while parked: %1").arg(quietly(v, site->url(QStringLiteral("/2")))));
    say(QStringLiteral("back: ") + hex(v.controller->put_ParentWindow(host)));
    settle(500);
    page(v, QStringLiteral("document.body.style.background = '#c800c8'; 1"));
    settle(500);
    say(QStringLiteral("host: ") + windowsUnder(host));
    screenshot("back-in-the-window");
    const QColor seen = grab().pixelColor(screenPixel({300, 250}));
    say(QStringLiteral("colour on the screen ") + seen.name());

    scene("dialogs");
    page(v, QStringLiteral("setTimeout(() => { window.answer = String(confirm('Is this a dialog?')); }, 50); 1"));
    settle(1500);
    QStringList tops;
    EnumWindows([](HWND top, LPARAM list) -> BOOL {
        wchar_t name[128] = L"", text[128] = L"";
        if (!IsWindowVisible(top))
            return TRUE;
        GetClassNameW(top, name, 128);
        GetWindowTextW(top, text, 128);
        reinterpret_cast<QStringList *>(list)->append(QString::fromWCharArray(name) + QStringLiteral(" '") + QString::fromWCharArray(text) + QLatin1Char('\''));
        return TRUE;
    }, reinterpret_cast<LPARAM>(&tops));
    say(QStringLiteral("windows: ") + tops.join(QStringLiteral("; ")));
    screenshot("dialog");
    say(QStringLiteral("answer through the protocol: ") + compact(cdp(v, L"Page.handleJavaScriptDialog", {{QStringLiteral("accept"), true}}, 3000)));
    settle(500);
    say(QStringLiteral("the page got ") + page(v, QStringLiteral("String(window.answer)")).toString());
}

void userAgent(View &v)
{
    scene("user agent");
    ComPtr<ICoreWebView2Settings> settings;
    ComPtr<ICoreWebView2Settings2> settings2;
    v.web->get_Settings(&settings);
    settings.As(&settings2);
    LPWSTR text = nullptr;
    settings2->get_UserAgent(&text);
    const QString own = take(text);
    const auto show = [&](const char *what) {
        quietly(v, site->url(QStringLiteral("/echo")));
        settings2->get_UserAgent(&text);
        say(QStringLiteral("%1: setting '%2'; sent '%3'; hints %4; page %5").arg(QLatin1String(what), take(text), QString::fromUtf8(site->header("/echo", "user-agent")),
            QString::fromUtf8(site->header("/echo", "sec-ch-ua")), compact(page(v, QStringLiteral("JSON.stringify([navigator.userAgent, navigator.userAgentData && navigator.userAgentData.brands])")))));
    };
    show("own");
    say(hex(settings2->put_UserAgent(wide(own + QStringLiteral(" Probe/1")))));
    show("changed");
    say(hex(settings2->put_UserAgent(L"")));
    show("empty");
    say(hex(settings2->put_UserAgent(wide(own))));
    show("own again");
}

// Does the engine go to https by itself, and what does a program see of it?
void upgrades(View &v)
{
    const auto show = [&](const char *name, const QString &url) {
        scene(name);
        go(v, url);
        settle(400);
        say(QStringLiteral("shown: %1 | %2 | %3").arg(source(v), documentTitle(v),
            compact(page(v, QStringLiteral("(document.body ? document.body.innerText : '').slice(0, 60)")))));
    };
    show("http page of a public site", QStringLiteral("http://www.example.com/"));
    show("http page of a site without https", QStringLiteral("http://http.badssl.com/"));

    ComPtr<ICoreWebView2_22> web22;
    v.web.As(&web22);
    web22->AddWebResourceRequestedFilterWithRequestSourceKinds(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT, COREWEBVIEW2_WEB_RESOURCE_REQUEST_SOURCE_KINDS_DOCUMENT);
    EventRegistrationToken token = {};
    v.web->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>([](ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *args) -> HRESULT {
        ComPtr<ICoreWebView2WebResourceRequest> request;
        args->get_Request(&request);
        LPWSTR uri = nullptr;
        request->get_Uri(&uri);
        say(QStringLiteral("asked for ") + take(uri));
        const QByteArray html = "<title>given</title>by the program";
        ComPtr<IStream> body;
        body.Attach(SHCreateMemStream(reinterpret_cast<const BYTE *>(html.constData()), UINT(html.size())));
        ComPtr<ICoreWebView2WebResourceResponse> response;
        environment->CreateWebResourceResponse(body.Get(), 200, L"OK", L"Content-Type: text/html", &response);
        args->put_Response(response.Get());
        return S_OK;
    }).Get(), &token);
    show("http page that the program answers", QStringLiteral("http://www.example.com/again"));
    show("in another script", QStringLiteral("http://www.xn--bcher-kva.example.com/"));
    show("on a port", QStringLiteral("http://www.example.com:8080/"));
    show("https page that the program answers", QStringLiteral("https://www.example.com/more"));
}

// Which filters see a request before the engine turns it into https?
void filters()
{
    int number = 0;
    const auto attempt = [&number](const QStringList &patterns, bool inPrivate, bool bypass) {
        const QString host = QStringLiteral("www.n%1.example.com").arg(++number);
        scene(qPrintable(QStringLiteral("%1 | private %2 | bypass %3").arg(patterns.join(QStringLiteral(" and "))).arg(inPrivate).arg(bypass)));
        auto v = createView(QStringLiteral("filter"), inPrivate ? QStringLiteral("probe-otr") : QStringLiteral("probe"), inPrivate, parking);
        if (!v)
            return;
        ComPtr<ICoreWebView2_22> web22;
        v->web.As(&web22);
        for (QString pattern : patterns)
            web22->AddWebResourceRequestedFilterWithRequestSourceKinds(wide(pattern.replace(QStringLiteral("HOST"), host)), COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT, COREWEBVIEW2_WEB_RESOURCE_REQUEST_SOURCE_KINDS_DOCUMENT);
        EventRegistrationToken token = {};
        v->web->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>([](ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *args) -> HRESULT {
            ComPtr<ICoreWebView2WebResourceRequest> request;
            args->get_Request(&request);
            LPWSTR uri = nullptr;
            request->get_Uri(&uri);
            say(QStringLiteral("asked for ") + take(uri));
            const QByteArray html = "<title>given</title>by the program";
            ComPtr<IStream> body;
            body.Attach(SHCreateMemStream(reinterpret_cast<const BYTE *>(html.constData()), UINT(html.size())));
            ComPtr<ICoreWebView2WebResourceResponse> response;
            environment->CreateWebResourceResponse(body.Get(), 200, L"OK", L"Content-Type: text/html", &response);
            args->put_Response(response.Get());
            return S_OK;
        }).Get(), &token);
        if (bypass) {
            cdp(*v, L"Network.enable");
            cdp(*v, L"Network.setBypassServiceWorker", {{QStringLiteral("bypass"), true}});
        }
        for (int visit = 0; visit < 2; ++visit) {
            go(*v, QStringLiteral("http://%1/").arg(host));
            settle(100);
            say(QStringLiteral("SHOWN: %1 | %2").arg(source(*v), documentTitle(*v)));
        }
        settle(1200);
        v->receivers.clear();
        v->web.Reset();
        v->controller->Close();
    };
    for (const bool inPrivate : {false, true}) {
        for (const char *pattern : {"http://HOST/*", "http://*", "*://HOST/*", "https://HOST/*", "*"})
            attempt({QString::fromLatin1(pattern)}, inPrivate, false);
        attempt({QStringLiteral("http://HOST/*"), QStringLiteral("https://HOST/*")}, inPrivate, false);
        attempt({QStringLiteral("http://HOST/*")}, inPrivate, true);
        attempt({QStringLiteral("*")}, inPrivate, true);
    }
}

void deaths(View &v)
{
    scene("renderer crash");
    quietly(v, site->url(QStringLiteral("/1")));
    say(compact(cdp(v, L"Page.crash", {}, 2000)));
    settle(1000);
    say(history(v));
    say(QStringLiteral("script: ") + compact(page(v, QStringLiteral("1 + 1"))));
    scene("reload after it");
    v.web->Reload();
    settle(1500);
    say(QStringLiteral("script: ") + compact(page(v, QStringLiteral("1 + 1"))));

    scene("browser process ends");
    UINT32 pid = 0;
    v.web->get_BrowserProcessId(&pid);
    const HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    TerminateProcess(process, 1);
    CloseHandle(process);
    settle(2000);
    say(QStringLiteral("Navigate ") + hex(v.web->Navigate(wide(site->url(QStringLiteral("/2"))))));
    say(QStringLiteral("put_IsVisible ") + hex(v.controller->put_IsVisible(TRUE)));
}

// The binding is added to a world that exists already, so Runtime stays off.
void lateBinding(View &v)
{
    scene("late binding");
    v.loud = false;
    quietly(v, site->url(QStringLiteral("/1")));
    listen(v, L"Runtime.bindingCalled", [](const QJsonObject &event) {
        say(QStringLiteral("late binding called: ") + compact(event));
    });
    cdp(v, L"Page.enable");
    cdp(v, L"Page.addScriptToEvaluateOnNewDocument",
        {{QStringLiteral("source"), QStringLiteral("(() => { let native = null; const queue = [];"
            "Object.defineProperty(self, 'late', {configurable: true, get() { return native; }, set(f) { native = f; for (const m of queue.splice(0)) f('queued ' + m); }});"
            "document.addEventListener('ask', e => native ? native('direct ' + e.detail) : queue.push(e.detail)); self.tag = 'bridge'; })()")},
         {QStringLiteral("worldName"), QLatin1String("LateWorld")}});
    const auto inWorld = [&](const char *script) {
        const QJsonObject world = cdp(v, L"Page.createIsolatedWorld", {{QStringLiteral("frameId"), mainFrame(v)}, {QStringLiteral("worldName"), QLatin1String("LateWorld")}});
        const QJsonObject reply = cdp(v, L"Runtime.evaluate", {{QStringLiteral("expression"), QLatin1String(script)}, {QStringLiteral("contextId"), world.value(QStringLiteral("executionContextId"))}, {QStringLiteral("returnByValue"), true}});
        return compact(reply);
    };
    const auto bind = [&](const char *name) {
        return compact(cdp(v, L"Runtime.addBinding", {{QStringLiteral("name"), QLatin1String(name)}, {QStringLiteral("executionContextName"), QLatin1String("LateWorld")}}));
    };
    for (int round = 0; round < 3; ++round) {
        say(QStringLiteral("-- round %1").arg(round));
        go(v, site->url(round == 1 ? QStringLiteral("/early?2") : QStringLiteral("/early")));
        say(QStringLiteral("before: ") + inWorld("[self.tag, typeof late, typeof plain].join()"));
        say(QStringLiteral("late ") + bind("late"));
        say(QStringLiteral("plain ") + bind("plain"));
        say(QStringLiteral("after: ") + inWorld("[typeof late, typeof plain].join()"));
        page(v, QStringLiteral("document.dispatchEvent(new CustomEvent('ask', {detail: 'later'})); [typeof late, typeof plain].join()"));
        settle(200);
    }
    say(QStringLiteral("other site: %1").arg(go(v, site->url(QStringLiteral("/early"), QStringLiteral("localhost")))));
    say(QStringLiteral("late ") + bind("late"));
    settle(200);
    go(v, site->url(QStringLiteral("/early")));
    const QJsonObject world = cdp(v, L"Page.createIsolatedWorld", {{QStringLiteral("frameId"), mainFrame(v)}, {QStringLiteral("worldName"), QLatin1String("LateWorld")}});
    say(QStringLiteral("by id ") + compact(cdp(v, L"Runtime.addBinding", {{QStringLiteral("name"), QStringLiteral("late")}, {QStringLiteral("executionContextId"), world.value(QStringLiteral("executionContextId"))}})));
    settle(200);

    scene("the binding as soon as the frame navigated");
    static View *current = nullptr;
    current = &v;
    listen(v, L"Page.frameNavigated", [](const QJsonObject &event) {
        const QJsonObject frame = event.value(QStringLiteral("frame")).toObject();
        say(QStringLiteral("frameNavigated parent '%1' %2").arg(frame.value(QStringLiteral("parentId")).toString(), frame.value(QStringLiteral("url")).toString()));
        if (frame.contains(QStringLiteral("parentId")))
            return;
        current->web->CallDevToolsProtocolMethod(L"Runtime.addBinding", L"{\"name\":\"late\",\"executionContextName\":\"LateWorld\"}",
            Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>([](HRESULT code, LPCWSTR) -> HRESULT { say(QStringLiteral("bound ") + hex(code)); return S_OK; }).Get());
    });
    v.loud = true;
    for (const char *path : {"/early", "/early?3", "/outer"}) {
        go(v, site->url(QLatin1String(path)));
        settle(200);
    }
    v.web->Reload();
    settle(500);
    page(v, QStringLiteral("location.hash = 'x'; history.pushState({}, '', '/pushed'); 1"));
    settle(200);
    v.web->NavigateToString(L"<script>document.dispatchEvent(new CustomEvent('ask', {detail: 'string'}))</script>");
    settle(500);
    say(compact(cdp(v, L"Page.getNavigationHistory").value(QStringLiteral("entries")).toArray().last()));
    go(v, QStringLiteral("data:text/html,<title>d</title>x"));
    settle(200);
    say(compact(cdp(v, L"Page.getNavigationHistory").value(QStringLiteral("entries")).toArray().last()));

    scene("chrome.webview in the bridge world");
    ComPtr<ICoreWebView2Settings> settings;
    v.web->get_Settings(&settings);
    settings->put_IsWebMessageEnabled(TRUE);
    EventRegistrationToken token = {};
    v.web->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>([](ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *args) -> HRESULT {
        LPWSTR text = nullptr, from = nullptr;
        args->TryGetWebMessageAsString(&text);
        args->get_Source(&from);
        say(QStringLiteral("web message '%1' from %2").arg(take(text), take(from)));
        return S_OK;
    }).Get(), &token);
    go(v, site->url(QStringLiteral("/1")));
    say(inWorld("[typeof chrome, typeof (self.chrome || {}).webview, typeof ((self.chrome || {}).webview || {}).postMessage].join()"));
    say(inWorld("(() => { try { chrome.webview.postMessage('from the bridge world'); return 'sent'; } catch (e) { return String(e); } })()"));
    settle(300);
    settings->put_IsWebMessageEnabled(FALSE);
    v.web->remove_WebMessageReceived(token);
}

void siteClearing(View &v)
{
    scene("one site with two hosts");
    v.loud = false;
    const QString one = QStringLiteral("one.site.localhost"), two = QStringLiteral("two.site.localhost"), other = QStringLiteral("other.localhost");
    const auto fill = [&] {
        for (const QString &host : {one, two, other})
            say(QStringLiteral("%1 loaded %2, cookie ").arg(host).arg(go(v, site->url(QStringLiteral("/domain"), host))) + page(v, QStringLiteral("document.cookie + ' ' + localStorage.k")).toString());
    };
    const auto show = [&](const char *what) {
        for (const QString &host : {one, two, other}) {
            const int before = site->count("/cached.js");
            go(v, site->url(QStringLiteral("/echo"), host));
            say(QStringLiteral("%1: %2 cookie %3, stored %4, script fetched %5").arg(QLatin1String(what), host, QString::fromUtf8(site->header("/echo", "cookie")), page(v, QStringLiteral("String(localStorage.k)")).toString()).arg(site->count("/cached.js") - before));
        }
    };
    fill();
    show("full");
    go(v, site->url(QStringLiteral("/echo"), one));
    say(QStringLiteral("clearDataForOrigin ") + compact(cdp(v, L"Storage.clearDataForOrigin", {{QStringLiteral("origin"), site->url(QString(), one)}, {QStringLiteral("storageTypes"), QStringLiteral("all")}})));
    show("after one origin");
    const QJsonObject all = cdp(v, L"Storage.getCookies");
    say(QStringLiteral("all cookies ") + compact(all).left(900));
    const QJsonObject urls = cdp(v, L"Network.getCookies", {{QStringLiteral("urls"), QJsonArray{site->url(QStringLiteral("/"), one)}}});
    say(QStringLiteral("cookies of the address ") + compact(urls).left(900));
    for (const QJsonValue &cookie : urls.value(QStringLiteral("cookies")).toArray())
        say(QStringLiteral("deleteCookies ") + compact(cdp(v, L"Network.deleteCookies", {{QStringLiteral("name"), cookie[QStringLiteral("name")]}, {QStringLiteral("domain"), cookie[QStringLiteral("domain")]}, {QStringLiteral("path"), cookie[QStringLiteral("path")]}})));
    show("after its cookies");
    v.loud = true;
}

void pdf(View &v)
{
    scene("pdf");
    QTemporaryDir dir;
    const QString path = QDir(dir.path()).canonicalPath() + QStringLiteral("/page.pdf");
    {
        QPdfWriter writer(path);
        QPainter painter(&writer);
        painter.fillRect(QRect(0, 0, writer.width(), writer.height()), QColor(0, 200, 0));
    }
    ComPtr<ICoreWebView2_22> web22;
    v.web.As(&web22);
    EventRegistrationToken token = {};
    for (const wchar_t *filter : {L"file://*", L"chrome-extension://*", L"edge://*"})
        say(QStringLiteral("filter ") + hex(web22->AddWebResourceRequestedFilterWithRequestSourceKinds(filter, COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL, COREWEBVIEW2_WEB_RESOURCE_REQUEST_SOURCE_KINDS_ALL)));
    v.web->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>([](ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *args) -> HRESULT {
        ComPtr<ICoreWebView2WebResourceRequest> request;
        COREWEBVIEW2_WEB_RESOURCE_CONTEXT context = {};
        LPWSTR address = nullptr, method = nullptr;
        args->get_Request(&request);
        args->get_ResourceContext(&context);
        request->get_Uri(&address);
        request->get_Method(&method);
        ComPtr<ICoreWebView2HttpRequestHeaders> headers;
        ComPtr<ICoreWebView2HttpHeadersCollectionIterator> it;
        request->get_Headers(&headers);
        headers->GetIterator(&it);
        QStringList names;
        for (BOOL has = FALSE; SUCCEEDED(it->get_HasCurrentHeader(&has)) && has; ) {
            LPWSTR name = nullptr, value = nullptr;
            it->GetCurrentHeader(&name, &value);
            names << take(name) + QLatin1Char('=') + take(value).left(30);
            it->MoveNext(&has);
        }
        say(QStringLiteral("asks context %1 %2 %3 [%4]").arg(int(context)).arg(take(method), take(address), names.join(QStringLiteral("; "))));
        return S_OK;
    }).Get(), &token);
    go(v, QUrl::fromLocalFile(path).toString());
    settle(2000);
    say(QStringLiteral("type %1").arg(compact(page(v, QStringLiteral("document.contentType + ' ' + document.body.innerHTML.slice(0, 200)")))));
    screenshot("pdf");
    say(QStringLiteral("colour ") + grab().pixelColor(screenPixel({300, 250})).name());
    v.web->Reload();
    settle(1500);
    go(v, site->url(QStringLiteral("/1")));
    v.web->remove_WebResourceRequested(token);
}

void parked(View &v)
{
    const HWND host = HWND(view->winId());
    scene("hidden, parked, loaded, back");
    const auto seen = [&] { return grab().pixelColor(screenPixel({100, 330})).name(); };
    const auto paint = [&](const char *color) { page(v, QStringLiteral("document.body.style.background = '%1'; 1").arg(QLatin1String(color))); };
    v.controller->put_IsVisible(TRUE);
    quietly(v, site->url(QStringLiteral("/1")));
    paint("#00c800");
    settle(500);
    say(QStringLiteral("shown ") + seen());
    v.controller->put_IsVisible(FALSE);
    v.controller->put_ParentWindow(parking);
    settle(300);
    say(QStringLiteral("parked ") + seen());
    say(QStringLiteral("loaded %1, page ").arg(quietly(v, site->url(QStringLiteral("/2")))) + page(v, QStringLiteral("document.visibilityState + ' ' + innerWidth")).toString());
    paint("#c800c8");
    v.controller->put_ParentWindow(host);
    v.controller->put_IsVisible(TRUE);
    settle(700);
    say(QStringLiteral("back ") + seen() + QStringLiteral(" ") + windowsUnder(host));
    // The window of the host goes away under the view.
    v.controller->put_IsVisible(FALSE);
    HWND temporary = CreateWindowExW(0, L"MobileWebViewParking", L"", WS_POPUP, 0, 0, 100, 100, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    v.controller->put_ParentWindow(temporary);
    DestroyWindow(temporary);
    settle(500);
    say(QStringLiteral("after its window: put_ParentWindow %1, loads %2").arg(hex(v.controller->put_ParentWindow(host))).arg(quietly(v, site->url(QStringLiteral("/1")))));
}

void privateLeftovers()
{
    scene("private profiles after the browser process");
    QTemporaryDir data;
    data.setAutoRemove(false);
    const ComPtr<ICoreWebView2Environment> before = environment;
    if (!createEnvironment(data.path()))
        return;
    const auto folders = [&] {
        return QDir(data.path() + QStringLiteral("/EBWebView")).entryList({QStringLiteral("WV2Profile*")}, QDir::Dirs).join(QLatin1Char(' '));
    };
    static bool exited = false;
    ComPtr<ICoreWebView2Environment5> environment5;
    environment.As(&environment5);
    EventRegistrationToken token = {};
    environment5->add_BrowserProcessExited(Callback<ICoreWebView2BrowserProcessExitedEventHandler>([](ICoreWebView2Environment *, ICoreWebView2BrowserProcessExitedEventArgs *) -> HRESULT {
        exited = true;
        say(QStringLiteral("browser process ended"));
        return S_OK;
    }).Get(), &token);
    {
        auto kept = createView(QStringLiteral("kept"), QStringLiteral("kept"), true, parking);
        auto deleted = createView(QStringLiteral("deleted"), QStringLiteral("deleted"), true, parking);
        auto closed = createView(QStringLiteral("closed"), QStringLiteral("closed then deleted"), true, parking);
        if (!kept || !deleted || !closed)
            return;
        for (View *v : {kept.get(), deleted.get(), closed.get()}) {
            v->loud = false;
            go(*v, site->url(QStringLiteral("/login")));
        }
        say(folders());
        const auto drop = [](View &v, bool closeFirst) {
            ComPtr<ICoreWebView2_13> web13;
            ComPtr<ICoreWebView2Profile> profile;
            ComPtr<ICoreWebView2Profile8> profile8;
            v.web.As(&web13);
            web13->get_Profile(&profile);
            profile.As(&profile8);
            if (closeFirst)
                v.controller->Close();
            say(QStringLiteral("Delete %1").arg(hex(profile8->Delete())));
        };
        drop(*deleted, false);
        drop(*closed, true);
        settle(1000);
        say(folders());
        kept->controller->Close();
    }
    waitFor([] { return exited; }, 20000);
    settle(1500);
    say(QStringLiteral("after the process: ") + folders());
    environment = before;
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    watch.start();
    outDir = app.arguments().value(1);
    QDir().mkpath(outDir);
    QTemporaryDir data, files;
    data.setAutoRemove(false);
    files.setAutoRemove(false);
    Site pages;
    site = &pages;

    QQuickView window;
    view = &window;
    window.setColor(sceneColor);
    window.setPosition(8, 32);
    window.resize(640, 480);
    window.setFlag(Qt::WindowStaysOnTopHint);
    window.show();
    window.requestActivate();
    waitFor([&] { return window.isExposed(); });

    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW kind = {};
    kind.lpfnWndProc = DefWindowProcW;
    kind.hInstance = instance;
    kind.lpszClassName = L"MobileWebViewParking";
    RegisterClassW(&kind);
    parking = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kind.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);

    if (!createEnvironment(data.path()))
        return 1;
    LPWSTR version = nullptr;
    environment->get_BrowserVersionString(&version);
    say(QStringLiteral("Runtime ") + take(version));

    auto v = createView(QStringLiteral("main"), QStringLiteral("probe"), false, parking);
    if (!v)
        return 1;
    say(QStringLiteral("into the window: ") + hex(v->controller->put_ParentWindow(HWND(window.winId()))));
    v->controller->put_Bounds(RECT{50, 60, 550, 360});
    v->controller->put_IsVisible(TRUE);

    const QStringList wanted = app.arguments().mid(2);
    const auto part = [&](const char *name, const std::function<void()> &run) {
        if (wanted.isEmpty() || wanted.contains(QLatin1String(name)))
            run();
    };
    part("navigations", [&] { navigations(*v); });
    part("windows", [&] { newWindows(*v); });
    part("bridge", [&] { bridgeWithoutRuntime(*v); });
    part("files", [&] { htmlAndFiles(*v); });
    part("downloads", [&] { downloads(*v, files.path()); });
    part("broken", [&] { broken(files.path()); });
    part("twins", [&] { twins(files.path()); });
    part("waiting", [&] { waiting(files.path()); });
    part("profiles", [&] { profilesAndClearing(*v, data.path()); });
    part("snapshots", [&] { snapshotsAndWindows(*v); });
    part("agent", [&] { userAgent(*v); });
    part("late", [&] { lateBinding(*v); });
    part("site", [&] { siteClearing(*v); });
    part("pdf", [&] { pdf(*v); });
    part("parked", [&] { parked(*v); });
    part("leftovers", [&] { privateLeftovers(); });
    part("upgrades", [&] { upgrades(*v); });
    part("filters", [&] { filters(); });
    part("deaths", [&] { deaths(*v); });
    scene("end");
    v->receivers.clear();
    v->web.Reset();
    v->controller->Close();
    v->controller.Reset();
    environment.Reset();
    settle(300);
    say(QStringLiteral("closed"));
    return 0;
}
