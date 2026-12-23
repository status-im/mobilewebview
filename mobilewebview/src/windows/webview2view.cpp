#include "webview2view.h"

#include "webview2runtime.h"
#include "webview2support.h"

#include <QCoreApplication>
#include <QDir>
#include <QHash>
#include <QTimer>

#include <map>
#include <vector>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

using Ready = std::function<void(HRESULT, std::shared_ptr<WebView2View>)>;
using Created = std::function<void(HRESULT, std::unique_ptr<WebView2View>)>;
using Holder = std::unique_ptr<WebView2View>;

// A view that closes right after it came up can end the engine of Runtime 131, and
// every other view with it.
constexpr int kYoungMs = 1000;
// The engine closes a profile with its last view and writes the newest cookies only
// then: a view that opens it again at once would miss them.
constexpr int kProfileHoldMs = 10000;

QString defaultUserAgent;

// By the name of the profile.
QHash<QString, int> openViews;
QHash<QString, std::weak_ptr<Holder>> holders;

void shutDefaults(const WebView2View &view)
{
    // A page would get a window of the engine.
    EventRegistrationToken token = {};
    view.web->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
        [](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *args) -> HRESULT {
            return args->put_Handled(TRUE);
        }).Get(), &token);

    ICoreWebView2Settings9 *settings = view.settings.Get();
#ifdef QT_DEBUG
    settings->put_AreDevToolsEnabled(TRUE);
#else
    settings->put_AreDevToolsEnabled(FALSE);
#endif
    settings->put_AreHostObjectsAllowed(FALSE);
    settings->put_IsWebMessageEnabled(FALSE);
    // SmartScreen sends the addresses the user visits to Microsoft.
    settings->put_IsReputationCheckingRequired(FALSE);
    settings->put_IsGeneralAutofillEnabled(FALSE);
    settings->put_IsPasswordAutosaveEnabled(FALSE);
    // Keys, gestures and bars of a browser belong to the host.
    settings->put_AreBrowserAcceleratorKeysEnabled(FALSE);
    settings->put_IsZoomControlEnabled(FALSE);
    settings->put_IsSwipeNavigationEnabled(FALSE);
    settings->put_IsStatusBarEnabled(FALSE);
}

HRESULT fill(WebView2View &view, ICoreWebView2Controller *controller)
{
    HRESULT code = controller->QueryInterface(IID_PPV_ARGS(&view.controller));
    ComPtr<ICoreWebView2> web;
    if (SUCCEEDED(code))
        code = controller->get_CoreWebView2(&web);
    if (SUCCEEDED(code))
        code = web.As(&view.web);
    ComPtr<ICoreWebView2Settings> settings;
    if (SUCCEEDED(code))
        code = web->get_Settings(&settings);
    if (SUCCEEDED(code))
        code = settings.As(&view.settings);
    ComPtr<ICoreWebView2Profile> profile;
    if (SUCCEEDED(code))
        code = view.web->get_Profile(&profile);
    if (SUCCEEDED(code))
        code = profile.As(&view.profile);
    return code;
}

// Answers from the event loop: a host may not run in a callback of WebView2.
Ready onEventLoop(Ready ready)
{
    return [ready = std::move(ready)](HRESULT code, const std::shared_ptr<WebView2View> &view) {
        if (QObject *loop = QCoreApplication::instance())
            QMetaObject::invokeMethod(loop, [ready, code, view]() { ready(code, view); }, Qt::QueuedConnection);
    };
}

void createInEnvironment(ICoreWebView2Environment10 *environment, const WebView2Profile &profile, Created ready)
{
    ComPtr<ICoreWebView2ControllerOptions> options;
    HRESULT code = environment->CreateCoreWebView2ControllerOptions(&options);
    if (SUCCEEDED(code) && !profile.name.isEmpty())
        code = options->put_ProfileName(wide(profile.name));
    if (SUCCEEDED(code))
        code = options->put_IsInPrivateModeEnabled(profile.offTheRecord);

    const auto created = [environment = ComPtr<ICoreWebView2Environment10>(environment), profile,
                          ready](HRESULT code, ICoreWebView2Controller *controller) {
        auto view = std::make_unique<WebView2View>();
        view->environment = environment;
        view->asked = profile;
        view->age.start();
        if (controller)
            code = fill(*view, controller);
        else if (SUCCEEDED(code))
            code = E_FAIL;
        if (SUCCEEDED(code)) {
            // An engine that has ended does not tell it any more.
            if (profile.endsWithView)
                view->endingFolder = textOf(view->profile.Get(), &ICoreWebView2Profile::get_ProfilePath);
            view->controller->put_IsVisible(FALSE);
            view->controller->put_ShouldDetectMonitorScaleChanges(FALSE); // the backend sets the scale
            shutDefaults(*view);
            if (defaultUserAgent.isEmpty())
                defaultUserAgent = textOf(view->settings.Get(), &ICoreWebView2Settings2::get_UserAgent);
            view->profile->put_DefaultDownloadFolderPath(wide(QDir::toNativeSeparators(WebView2Runtime::waitingDownloadsFolder())));
        }
        ready(code, std::move(view));
    };
    const auto answer = std::make_shared<Answer<ICoreWebView2Controller *>>(created);
    if (SUCCEEDED(code)) {
        code = environment->CreateCoreWebView2ControllerWithOptions(
            parkingWindow(), options.Get(),
            Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [answer](HRESULT code, ICoreWebView2Controller *controller) -> HRESULT {
                    answer->give(code, controller);
                    return S_OK;
                }).Get());
    }
    if (FAILED(code))
        answer->give(code, nullptr);
}

// Owns the object for a while, but not longer than the application lives.
void keep(std::shared_ptr<void> object, int ms)
{
    static std::map<int, std::shared_ptr<void>> kept;
    static int last = 0;
    static const bool endsWithApplication = [] {
        qAddPostRoutine([] { kept.clear(); });
        return true;
    }();
    Q_UNUSED(endsWithApplication)
    const int id = ++last;
    kept.emplace(id, std::move(object));
    QTimer::singleShot(ms, QCoreApplication::instance(), [id] {
        const auto ended = kept.extract(id); // closing a view may run other timers
    });
}

// Lets an empty view keep the profile open, unless another view of a host does.
void holdProfile(const WebView2View &closing)
{
    const QString name = closing.asked.name;
    std::shared_ptr<Holder> holder = holders.value(name).lock();
    if (!holder) {
        if (openViews.contains(name))
            return;
        holder = std::make_shared<Holder>();
        holders.insert(name, holder);
        createInEnvironment(closing.environment.Get(), closing.asked,
                            [waiting = std::weak_ptr<Holder>(holder)](HRESULT, std::unique_ptr<WebView2View> view) {
            if (const auto holder = waiting.lock())
                *holder = std::move(view);
        });
    }
    keep(holder, kProfileHoldMs);
}

// Closes a view that the last owner let go.
void letGo(WebView2View *released)
{
    std::unique_ptr<WebView2View> view(released);
    if (!--openViews[view->asked.name])
        openViews.remove(view->asked.name);
    if (!QCoreApplication::instance())
        return;
    if (!view->empty && !view->asked.offTheRecord)
        holdProfile(*view);
    if (view->age.elapsed() >= kYoungMs)
        return;
    view->controller->put_IsVisible(FALSE);
    view->controller->put_ParentWindow(parkingWindow());
    if (!view->empty) {
        view->web->put_IsMuted(TRUE);
        view->web->Navigate(L"about:blank");
    }
    keep(std::move(view), kYoungMs);
}

void createOnce(const WebView2Profile &profile, Ready ready)
{
    WebView2Runtime::withEnvironment(
        [profile, ready = onEventLoop(std::move(ready))](HRESULT code, ICoreWebView2Environment10 *environment) {
            if (!environment) {
                ready(FAILED(code) ? code : E_FAIL, nullptr);
                return;
            }
            createInEnvironment(environment, profile, [ready, used = ComPtr<ICoreWebView2Environment10>(environment)](
                                                          HRESULT code, std::unique_ptr<WebView2View> view) {
                if (FAILED(code)) {
                    WebView2Runtime::dropEnvironment(used.Get());
                    ready(code, nullptr);
                    return;
                }
                ++openViews[view->asked.name];
                ready(code, std::shared_ptr<WebView2View>(view.release(), letGo));
            });
        });
}

} // namespace

WebView2View::~WebView2View()
{
    if (!controller)
        return;
    if (!endingFolder.isEmpty()) {
        // Delete() alone leaves the folder of the last view.
        WebView2Runtime::removeAfterEngine(endingFolder);
        profile->Delete();
    }
    controller->Close();
}

void createWebView2(const WebView2Profile &profile, Ready ready)
{
    createOnce(profile, [profile, ready](HRESULT code, std::shared_ptr<WebView2View> view) {
        if (view) {
            ready(code, view);
            return;
        }
        // The browser process of a known environment may have ended.
        createOnce(profile, ready);
    });
}

HWND parkingWindow()
{
    static const HWND window = [] {
        WNDCLASSW type = {};
        type.lpfnWndProc = DefWindowProcW;
        type.hInstance = GetModuleHandleW(nullptr);
        type.lpszClassName = L"MobileWebViewParking";
        RegisterClassW(&type);
        return CreateWindowExW(0, type.lpszClassName, L"", WS_POPUP, 0, 0, 100, 100, nullptr, nullptr,
                               type.hInstance, nullptr);
    }();
    return window;
}

QString knownDefaultUserAgent()
{
    return defaultUserAgent;
}

void withDefaultUserAgent(std::function<void(const QString &)> known)
{
    static std::vector<std::function<void(const QString &)>> waiting;
    if (!defaultUserAgent.isEmpty()) {
        known(defaultUserAgent);
        return;
    }
    waiting.push_back(std::move(known));
    if (waiting.size() > 1)
        return;
    createWebView2({}, [](HRESULT, std::shared_ptr<WebView2View>) {
        for (const auto &known : std::exchange(waiting, {}))
            known(defaultUserAgent);
    });
}
