// Trial for issue 38: WebView2 inside a Qt Quick window. Not library code.

// Before Qt: Qt defines __has_attribute, and then this header uses __attribute__.
#include <windows.h>
#include <shlwapi.h>
#include <wrl.h>
#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>

#include "../common.h"

#include <QAbstractNativeEventFilter>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <qpa/qwindowsysteminterface.h>

#include <memory>
#include <vector>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;

namespace {

constexpr auto World = "MobileWebViewBridge";

ComPtr<ICoreWebView2Environment> environment;
ComPtr<ICoreWebView2Controller> controller;
ComPtr<ICoreWebView2> web;
std::vector<ComPtr<ICoreWebView2DevToolsProtocolEventReceiver>> receivers;
QHash<int, QJsonObject> contexts; // JavaScript contexts by id
QList<QJsonObject> messages;      // from the isolated world, with the origin the engine reports
bool navigated = false;
bool navigationOk = false;

const wchar_t *wide(const QString &text) { return reinterpret_cast<const wchar_t *>(text.utf16()); }

QString hex(HRESULT code) { return QStringLiteral("0x") + QString::number(quint32(code), 16); }

QString take(LPWSTR text)
{
    const QString result = text ? QString::fromWCharArray(text) : QString();
    CoTaskMemFree(text);
    return result;
}

struct Reply
{
    bool done = false;
    HRESULT code = E_PENDING;
    QString json;
};

QJsonObject cdp(const wchar_t *method, const QJsonObject &params = {})
{
    const auto reply = std::make_shared<Reply>();
    const QString text = QString::fromUtf8(QJsonDocument(params).toJson(QJsonDocument::Compact));
    web->CallDevToolsProtocolMethod(method, wide(text),
        Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
            [reply](HRESULT code, LPCWSTR json) -> HRESULT {
                reply->code = code;
                reply->json = json ? QString::fromWCharArray(json) : QString();
                reply->done = true;
                return S_OK;
            }).Get());
    waitFor([&] { return reply->done; });
    QJsonObject result = QJsonDocument::fromJson(reply->json.toUtf8()).object();
    if (FAILED(reply->code))
        result.insert(QStringLiteral("failed"), hex(reply->code));
    return result;
}

// Runs a script in the page's own world.
QJsonValue page(const QString &script)
{
    const auto reply = std::make_shared<Reply>();
    web->ExecuteScript(wide(script), Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
        [reply](HRESULT code, LPCWSTR json) -> HRESULT {
            reply->code = code;
            reply->json = json ? QString::fromWCharArray(json) : QStringLiteral("null");
            reply->done = true;
            return S_OK;
        }).Get());
    waitFor([&] { return reply->done; });
    return QJsonDocument::fromJson("[" + reply->json.toUtf8() + "]").array().at(0);
}

QString mainFrame()
{
    return cdp(L"Page.getFrameTree").value(QStringLiteral("frameTree")).toObject()
        .value(QStringLiteral("frame")).toObject().value(QStringLiteral("id")).toString();
}

// Runs a script in the isolated world of the main frame.
QJsonValue isolated(const QString &script)
{
    const QString frame = mainFrame();
    int id = 0;
    for (const QJsonObject &context : std::as_const(contexts)) {
        const QJsonObject aux = context.value(QStringLiteral("auxData")).toObject();
        if (context.value(QStringLiteral("name")).toString() == QLatin1String(World)
            && aux.value(QStringLiteral("frameId")).toString() == frame)
            id = context.value(QStringLiteral("id")).toInt();
    }
    const QJsonObject reply = cdp(L"Runtime.evaluate",
        {{QStringLiteral("expression"), script}, {QStringLiteral("contextId"), id}, {QStringLiteral("returnByValue"), true}});
    return reply.value(QStringLiteral("result")).toObject().value(QStringLiteral("value"));
}

void listen(const wchar_t *event, std::function<void(const QJsonObject &)> handler)
{
    ComPtr<ICoreWebView2DevToolsProtocolEventReceiver> receiver;
    web->GetDevToolsProtocolEventReceiver(event, &receiver);
    EventRegistrationToken token = {};
    receiver->add_DevToolsProtocolEventReceived(
        Callback<ICoreWebView2DevToolsProtocolEventReceivedEventHandler>(
            [handler](ICoreWebView2 *, ICoreWebView2DevToolsProtocolEventReceivedEventArgs *args) -> HRESULT {
                LPWSTR json = nullptr;
                args->get_ParameterObjectAsJson(&json);
                handler(QJsonDocument::fromJson(take(json).toUtf8()).object());
                return S_OK;
            }).Get(), &token);
    receivers.push_back(receiver);
}

bool createWebView(const QString &dataFolder)
{
    HRESULT code = E_PENDING;
    bool done = false;
    const auto options = Make<CoreWebView2EnvironmentOptions>();
    CreateCoreWebView2EnvironmentWithOptions(nullptr, wide(dataFolder), options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [&](HRESULT result, ICoreWebView2Environment *created) -> HRESULT {
                code = result;
                environment = created;
                done = true;
                return S_OK;
            }).Get());
    if (!waitFor([&] { return done; }, 60000) || !environment) {
        report("create", false, QStringLiteral("no environment, ") + hex(code));
        return false;
    }

    ComPtr<ICoreWebView2Environment10> environment10;
    ComPtr<ICoreWebView2ControllerOptions> profile;
    environment.As(&environment10);
    environment10->CreateCoreWebView2ControllerOptions(&profile);
    profile->put_ProfileName(L"5f0c7a52-2a2f-5d0b-9d0e-3d2f6f1f0c11");
    done = false;
    environment10->CreateCoreWebView2ControllerWithOptions(HWND(view->winId()), profile.Get(),
        Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
            [&](HRESULT result, ICoreWebView2Controller *created) -> HRESULT {
                code = result;
                controller = created;
                done = true;
                return S_OK;
            }).Get());
    if (!waitFor([&] { return done; }, 60000) || !controller) {
        report("create", false, QStringLiteral("no controller, ") + hex(code));
        return false;
    }
    controller->get_CoreWebView2(&web);

    LPWSTR version = nullptr;
    environment->get_BrowserVersionString(&version);
    report("create", true, QStringLiteral("Runtime ") + take(version));
    return true;
}

// Everything the engine leaves open by default is shut, the bridge has to work without it.
void closeDefaults()
{
    ComPtr<ICoreWebView2Settings> settings;
    web->get_Settings(&settings);
    settings->put_AreDevToolsEnabled(FALSE);
    settings->put_AreHostObjectsAllowed(FALSE);
    settings->put_IsWebMessageEnabled(FALSE);
    ComPtr<ICoreWebView2Settings8> settings8;
    if (SUCCEEDED(settings.As(&settings8)))
        settings8->put_IsReputationCheckingRequired(FALSE);
    info("reputation-setting", settings8 ? QStringLiteral("available, off") : QStringLiteral("missing"));
}

void place(const QRectF &item)
{
    const qreal ratio = view->devicePixelRatio();
    const QRect area(QPointF(item.topLeft() * ratio).toPoint(), QSizeF(item.size() * ratio).toSize());
    controller->put_Bounds(RECT{area.left(), area.top(), area.left() + area.width(), area.top() + area.height()});
}

bool go(const QString &url)
{
    navigated = false;
    web->Navigate(wide(url));
    return waitFor([] { return navigated; }, 30000) && navigationOk;
}

void installBridge()
{
    listen(L"Runtime.executionContextCreated", [](const QJsonObject &event) {
        const QJsonObject context = event.value(QStringLiteral("context")).toObject();
        contexts.insert(context.value(QStringLiteral("id")).toInt(), context);
    });
    listen(L"Runtime.executionContextsCleared", [](const QJsonObject &) { contexts.clear(); });
    listen(L"Runtime.bindingCalled", [](const QJsonObject &event) {
        QJsonObject message = QJsonDocument::fromJson(event.value(QStringLiteral("payload")).toString().toUtf8()).object();
        const QJsonObject context = contexts.value(event.value(QStringLiteral("executionContextId")).toInt());
        message.insert(QStringLiteral("engineOrigin"), context.value(QStringLiteral("origin")));
        message.insert(QStringLiteral("frame"), context.value(QStringLiteral("auxData")).toObject().value(QStringLiteral("frameId")));
        messages.append(message);
    });
    QStringList failed;
    const auto call = [&](const wchar_t *method, const QJsonObject &params) {
        const QJsonObject reply = cdp(method, params);
        if (reply.contains(QStringLiteral("failed")))
            failed << QString::fromWCharArray(method) + QLatin1Char(' ') + QString::fromUtf8(QJsonDocument(reply).toJson(QJsonDocument::Compact));
    };
    call(L"Page.enable", {});
    call(L"Runtime.enable", {});
    call(L"Runtime.addBinding", {{QStringLiteral("name"), QStringLiteral("qtbridge")}, {QStringLiteral("executionContextName"), QLatin1String(World)}});
    call(L"Page.addScriptToEvaluateOnNewDocument", {{QStringLiteral("source"), bridgeScript("qtbridge")}, {QStringLiteral("worldName"), QLatin1String(World)}});
    web->AddScriptToExecuteOnDocumentCreated(L"window.__userScript = document.documentElement ? 'html' : 'null';", nullptr);
    report("bridge-calls", failed.isEmpty(), failed.isEmpty() ? QStringLiteral("all accepted with DevTools off") : failed.join(QStringLiteral("; ")));
}

QJsonObject messageOf(const QString &kind)
{
    for (const QJsonObject &message : std::as_const(messages)) {
        if (message.value(QStringLiteral("kind")).toString() == kind)
            return message;
    }
    return {};
}

QString compact(const QJsonObject &object) { return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)); }

void clickPixel(const QPoint &pixel)
{
    SetCursorPos(pixel.x(), pixel.y());
    settle(200);
    INPUT input = {};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    SendInput(1, &input, sizeof(INPUT));
    settle(80);
    input.mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(1, &input, sizeof(INPUT));
    settle(500);
}
void click(const QPointF &at) { clickPixel(screenPixel(at)); }

void type(const char *text)
{
    for (; *text; ++text) {
        INPUT input[2] = {};
        input[0].type = input[1].type = INPUT_KEYBOARD;
        input[0].ki.wVk = input[1].ki.wVk = LOBYTE(VkKeyScanA(*text));
        input[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, input, sizeof(INPUT));
        settle(40);
    }
    settle(400);
}

// The class of the window that gets the keys now.
QString keysGoTo()
{
    GUITHREADINFO thread = {sizeof(thread)};
    GetGUIThreadInfo(0, &thread);
    wchar_t name[128] = L"";
    GetClassNameW(thread.hwndFocus, name, 128);
    return QString::fromWCharArray(name);
}

void viewTrial(const QString &base)
{
    const bool loaded = go(base + QStringLiteral("/plain"));
    info("loaded", QStringLiteral("%1, title %2").arg(loaded).arg(page(QStringLiteral("document.title")).toString()));
    expectColors("view", {{"page", {500, 350}, pageColor}, {"left of it", {25, 250}, sceneColor}, {"below it", {300, 440}, sceneColor}});
    const auto metrics = [] { return page(QStringLiteral("[innerWidth, innerHeight, devicePixelRatio].join()")).toString(); };
    report("size", metrics() == QStringLiteral("500,300,%1").arg(view->devicePixelRatio()), metrics());

    page(QStringLiteral("document.body.style.background = '#c800c8'; 1"));
    expectColors("repaint", {{"page", {500, 350}, QColor(0xc8, 0x00, 0xc8)}});
    page(QStringLiteral("document.body.style.background = '#00c800'; 1"));

    place(movedPlace);
    expectColors("move", {{"page", {480, 330}, pageColor}, {"old corner", {60, 110}, sceneColor}, {"old edge", {530, 380}, sceneColor}});
    waitFor([&] { return metrics().startsWith(QStringLiteral("400,200,")); }, 3000);
    report("resize", metrics().startsWith(QStringLiteral("400,200,")), metrics());

    // Whether a press reaches the page, before and after the view was hidden.
    const auto press = [](const char *name, const QPointF &at) {
        page(QStringLiteral("events.length = 0"));
        const QPoint pixel = screenPixel(at);
        wchar_t under[128] = L"";
        GetClassNameW(WindowFromPoint({pixel.x(), pixel.y()}), under, 128);
        click(at);
        const QString events = page(QStringLiteral("events.join(' ')")).toString();
        report(name, events.contains(QStringLiteral("mousedown")), QStringLiteral("window %1, the page saw '%2'").arg(QString::fromWCharArray(under), events));
    };
    press("press-first", {300, 300});
    press("press-second", {310, 300});

    controller->put_IsVisible(FALSE);
    expectColors("hide", {{"place of the page", {480, 330}, sceneColor}});
    controller->put_IsVisible(TRUE);
    place(itemPlace);
    expectColors("show", {{"page", {500, 350}, pageColor}});
    press("press-after-show", {300, 300});
}

void bridgeTrial(const QString &base)
{
    // engineOrigin is what the engine says about the sender, origin is what the isolated script says.
    const QJsonObject fromPage = messageOf(QStringLiteral("page"));
    report("bridge", fromPage.value(QStringLiteral("text")).toString() == QStringLiteral("from the page")
               && fromPage.value(QStringLiteral("origin")).toString() == base
               && fromPage.value(QStringLiteral("frame")).toString() == mainFrame(), compact(fromPage));
    const QString seen = page(QStringLiteral("seen()")).toString();
    report("bridge-hidden", seen == QStringLiteral("undefined,undefined,undefined undefined,undefined,undefined"), seen);
    info("page-notices-inspector", page(QStringLiteral("String(inspected())")).toString());
    info("chrome-webview", page(QStringLiteral("typeof (window.chrome && chrome.webview)")).toString());
    info("html-at-start", QStringLiteral("isolated world %1, page world %2").arg(messageOf(QStringLiteral("start")).value(QStringLiteral("text")).toString(),
                                                                                page(QStringLiteral("window.__userScript")).toString()));

    const QJsonValue marker = isolated(QStringLiteral("window.__isolated"));
    isolated(QStringLiteral("document.dispatchEvent(new CustomEvent('__push__', { detail: 'hello' })); 1"));
    const QString pushed = page(QStringLiteral("window.pushed")).toString();
    report("run-in-world", marker.toInt() == 1 && pushed == QStringLiteral("hello"), QStringLiteral("marker %1, page got %2").arg(marker.toInt()).arg(pushed));

    messages.clear();
    go(base + QStringLiteral("/csp"));
    waitFor([] { return !messages.isEmpty(); }, 3000);
    const QJsonObject strict = messageOf(QStringLiteral("start"));
    report("bridge-strict-csp", strict.value(QStringLiteral("origin")).toString() == base, compact(strict));

    messages.clear();
    go(base + QStringLiteral("/frames"));
    waitFor([] { return page(QStringLiteral("notes.length")).toInt() == 2; }, 5000);
    settle(500);
    QStringList worlds;
    for (const QJsonObject &message : std::as_const(messages))
        worlds << message.value(QStringLiteral("origin")).toString() + (message.value(QStringLiteral("top")).toBool() ? QStringLiteral(" top") : QStringLiteral(" frame"));
    info("isolated-world-in-frames", worlds.join(QStringLiteral(", ")));
    const QString notes = page(QStringLiteral("notes.sort().join(', ')")).toString();
    report("user-script-in-frames", notes.count(QStringLiteral("=string")) == 2, notes);
}

// The page is a child window of another process. The application has to stay active
// while the page has the focus, so Qt does not learn about that move. After that it
// misses the next ones too, so leaving the program and coming back is told by hand.
class StayActive : public QAbstractNativeEventFilter
{
public:
    bool nativeEventFilter(const QByteArray &, void *message, qintptr *) override
    {
        const MSG *event = static_cast<MSG *>(message);
        if (event->hwnd != HWND(view->winId()))
            return false;
        if (event->message == WM_ACTIVATE && LOWORD(event->wParam) == WA_INACTIVE)
            QWindowSystemInterface::handleFocusWindowChanged(nullptr, Qt::ActiveWindowFocusReason);
        if (event->message == WM_SETFOCUS)
            QWindowSystemInterface::handleFocusWindowChanged(view, Qt::ActiveWindowFocusReason);
        return event->message == WM_KILLFOCUS && IsChild(event->hwnd, HWND(event->wParam));
    }
};

void activeTrial()
{
    static StayActive filter;
    qApp->installNativeEventFilter(&filter);
    const auto state = [] {
        return QStringLiteral("page %1, window %2, application %3").arg(page(QStringLiteral("String(document.hasFocus())")).toString())
            .arg(view->isActive()).arg(int(QGuiApplication::applicationState()));
    };
    click({110, 135});
    const QString inPage = state();
    clickPixel({1000, 600}); // outside of our window
    const QString elsewhere = state();
    click({60, 35});
    const QString back = state();
    qApp->removeNativeEventFilter(&filter);
    report("stays-active", inPage == QStringLiteral("page true, window 1, application 4") && elsewhere == QStringLiteral("page false, window 0, application 2")
               && back == QStringLiteral("page false, window 1, application 4"),
           QStringLiteral("focus in the page: %1; in another program: %2; back in the scene: %3").arg(inPage, elsewhere, back));
}

void focusTrial(const QString &base)
{
    go(base + QStringLiteral("/plain"));
    settle(1000); // WebView2 131 drops a press right after a load
    auto *field = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("field"));
    const auto typed = [] { return page(QStringLiteral("document.getElementById('i').value")).toString(); };
    const auto fieldText = [field] { return field->property("text").toString(); };

    click({110, 135});
    const QString keys = keysGoTo();
    type("hello");
    screenshot("type-page");
    report("type-page", typed() == QStringLiteral("hello"), QStringLiteral("'%1', keys go to %2, the page saw %3")
        .arg(typed(), keys, page(QStringLiteral("events.join(' ')")).toString()));
    const bool pageFocus = page(QStringLiteral("document.hasFocus()")).toBool();
    report("page-focus", pageFocus, QStringLiteral("document.hasFocus() %1, Qt window active %2, application state %3")
        .arg(pageFocus).arg(view->isActive()).arg(int(QGuiApplication::applicationState())));

    click({60, 35});
    type("qt");
    const QString before = typed();
    info("type-scene-untouched", QStringLiteral("scene '%1', page '%2'").arg(fieldText(), before));

    PressFilter filter;
    filter.onPress = [] { SetFocus(HWND(view->winId())); };
    view->installEventFilter(&filter);
    field->setProperty("text", QString());
    click({110, 135});
    click({60, 35});
    type("qt");
    report("type-scene", fieldText() == QStringLiteral("qt") && typed() == before, QStringLiteral("scene '%1', page '%2'").arg(fieldText(), typed()));
    activeTrial();
}

// Answers https://example.com itself, the way loadHtml with a base URL would.
void baseUrlTrial()
{
    static int asked = 0;
    static const QByteArray html = "<!doctype html><title>base</title><p>hello<!--" + QByteArray(3 * 1024 * 1024, 'x') + "-->";
    EventRegistrationToken token = {};
    web->AddWebResourceRequestedFilter(L"https://example.com/*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    web->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>(
        [](ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *args) -> HRESULT {
            ++asked;
            ComPtr<IStream> body;
            body.Attach(SHCreateMemStream(reinterpret_cast<const BYTE *>(html.constData()), UINT(html.size())));
            ComPtr<ICoreWebView2WebResourceResponse> response;
            environment->CreateWebResourceResponse(body.Get(), 200, L"OK", L"Content-Type: text/html; charset=utf-8", &response);
            args->put_Response(response.Get());
            return S_OK;
        }).Get(), &token);
    messages.clear();
    const bool loaded = go(QStringLiteral("https://example.com/dir/page.html"));
    const QString seen = page(QStringLiteral("(() => { try { localStorage.k = 'v'; return [location.origin, document.title, localStorage.k, "
                                             "new URL('a.png', document.baseURI).href].join(' '); } catch (e) { return String(e); } })()")).toString();
    report("base-url", loaded && seen == QStringLiteral("https://example.com base v https://example.com/dir/a.png"),
           QStringLiteral("%1; answered %2 times, 3 MB").arg(seen).arg(asked));
    const QJsonObject start = messageOf(QStringLiteral("start"));
    report("base-url-bridge", start.value(QStringLiteral("origin")).toString() == QStringLiteral("https://example.com"), compact(start));
    web->remove_WebResourceRequested(token);
}

void fileTrials(const QString &base)
{
    go(base + QStringLiteral("/plain"));
    go(base + QStringLiteral("/brown.pdf"));
    expectColors("pdf", {{"the sheet", {300, 280}, QColor(0x66, 0x33, 0x00)}, {"left of the view", {25, 250}, sceneColor}});

    GrantedFolder folder;
    const auto widths = [&] {
        go(folder.page.toString());
        return page(QLatin1String(GrantedFolder::widths)).toString();
    };
    const QString open = widths();
    static QString granted;
    static QStringList asked;
    granted = folder.path;
    EventRegistrationToken token = {};
    web->AddWebResourceRequestedFilter(L"file://*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    web->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>(
        [](ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *args) -> HRESULT {
            ComPtr<ICoreWebView2WebResourceRequest> request;
            args->get_Request(&request);
            LPWSTR address = nullptr;
            request->get_Uri(&address);
            const QUrl url(take(address));
            asked << url.fileName();
            if (url.toLocalFile().startsWith(granted, Qt::CaseInsensitive))
                return S_OK;
            ComPtr<ICoreWebView2WebResourceResponse> response;
            environment->CreateWebResourceResponse(nullptr, 403, L"Forbidden", L"", &response);
            args->put_Response(response.Get());
            return S_OK;
        }).Get(), &token);
    const QString guarded = widths();
    report("read-grant", guarded == QStringLiteral("4,0"), QStringLiteral("widths inside and outside: '%1' without a guard, '%2' with it; it saw %3")
        .arg(open, guarded, asked.join(QLatin1Char(' '))));
    web->remove_WebResourceRequested(token);
}

void clipTrial(const QString &base)
{
    go(base + QStringLiteral("/video"));
    const QString kind = page(QStringLiteral("document.createElement('video').canPlayType('video/mp4; codecs=\"avc1.42E01E, mp4a.40.2\"')")).toString();
    cdp(L"Runtime.evaluate", {{QStringLiteral("expression"), QStringLiteral("document.getElementById('v').play()")}, {QStringLiteral("userGesture"), true}});
    const auto state = [] {
        return page(QStringLiteral("(v => [v.currentTime.toFixed(2), v.ended, v.error && v.error.code, v.videoWidth, v.webkitDecodedFrameCount > 0, "
                                   "v.webkitAudioDecodedByteCount > 0].join(' '))(document.getElementById('v'))")).toString();
    };
    waitFor([&] { return state().contains(QStringLiteral("true")) && state().split(QLatin1Char(' ')).value(1) == QStringLiteral("true"); }, 20000);
    const QString end = state();
    report("clip", end.startsWith(QStringLiteral("6.0")) && end.endsWith(QStringLiteral("true true")),
           QStringLiteral("canPlayType '%1'; time, ended, error, width, video decoded, audio decoded: %2").arg(kind, end));
}

void extras(const QString &base)
{
    const auto entries = [] { return cdp(L"Page.getNavigationHistory").value(QStringLiteral("entries")).toArray().size(); };
    const auto before = entries();
    cdp(L"Page.resetNavigationHistory");
    report("history-reset", before > 1 && entries() == 1, QStringLiteral("%1 entries, then %2").arg(before).arg(entries()));

    const QString other = QString(base).replace(QStringLiteral("127.0.0.1"), QStringLiteral("localhost"));
    const auto kept = [](const QString &site) {
        go(site + QStringLiteral("/echo"));
        return page(QStringLiteral("window.sent + ' ' + localStorage.k")).toString();
    };
    go(base + QStringLiteral("/set"));
    go(other + QStringLiteral("/set"));
    cdp(L"Storage.clearDataForOrigin", {{QStringLiteral("origin"), base}, {QStringLiteral("storageTypes"), QStringLiteral("all")}});
    const QString cleared = kept(base);
    const QString untouched = kept(other);
    report("clear-one-site", cleared == QStringLiteral("none undefined") && untouched == QStringLiteral("hid=1 v"),
           QStringLiteral("cleared '%1', other '%2'").arg(cleared, untouched));

    controller->put_ZoomFactor(1.5);
    go(base + QStringLiteral("/plain"));
    double zoom = 0;
    controller->get_ZoomFactor(&zoom);
    const int width = page(QStringLiteral("innerWidth")).toInt();
    report("zoom-stays", qFuzzyCompare(zoom, 1.5) && width < 340, QStringLiteral("factor %1, innerWidth %2").arg(zoom).arg(width));
}

template <typename Interface>
QString has(const char *name)
{
    ComPtr<Interface> found;
    return QLatin1String(name) + (SUCCEEDED(web.As(&found)) ? QStringLiteral(" yes") : QStringLiteral(" no"));
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    const QString base = app.arguments().value(1);
    outDir = app.arguments().value(2);
    QTemporaryDir data;
    data.setAutoRemove(false);

    QQuickView window;
    view = &window;
    window.setSource(QUrl::fromLocalFile(QStringLiteral(SCENE)));
    window.setPosition(8, 32);
    window.setFlag(Qt::WindowStaysOnTopHint); // the console of the runner must not cover it
    window.show();
    window.requestActivate();
    waitFor([&] { return window.isExposed(); });
    info("screen", QStringLiteral("%1x%2, ratio %3").arg(window.screen()->size().width()).arg(window.screen()->size().height()).arg(window.devicePixelRatio()));

    LPWSTR version = nullptr;
    const HRESULT missing = GetAvailableCoreWebView2BrowserVersionString(L"C:\\no-such-folder", &version);
    info("missing-runtime-answer", hex(missing) + QStringLiteral(" '") + take(version) + QLatin1Char('\''));

    if (!createWebView(data.path()))
        return failures;
    info("interfaces", QStringList{has<ICoreWebView2_13>("13"), has<ICoreWebView2_19>("19"), has<ICoreWebView2_22>("22"),
                                   has<ICoreWebView2_25>("25"), has<ICoreWebView2_27>("27"), has<ICoreWebView2_28>("28")}.join(QStringLiteral(", ")));

    EventRegistrationToken token = {};
    web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
        [](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *args) -> HRESULT {
            BOOL ok = FALSE;
            args->get_IsSuccess(&ok);
            navigationOk = ok;
            navigated = true;
            return S_OK;
        }).Get(), &token);

    ComPtr<ICoreWebView2Controller3> controller3;
    controller.As(&controller3);
    controller3->put_ShouldDetectMonitorScaleChanges(FALSE);
    controller3->put_RasterizationScale(window.devicePixelRatio());
    place(itemPlace);
    controller->put_IsVisible(TRUE);

    closeDefaults();
    installBridge();
    viewTrial(base);
    bridgeTrial(base);
    focusTrial(base);
    baseUrlTrial();
    clipTrial(base);
    fileTrials(base);
    extras(base);

    receivers.clear();
    web.Reset();
    controller->Close();
    controller.Reset();
    environment.Reset();
    settle(300);
    info("closed", QStringLiteral("controller first, then the window"));
    return failures;
}
