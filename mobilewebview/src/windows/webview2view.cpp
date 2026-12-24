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

constexpr int kUnusedViewLifeMs = 1000;
constexpr int kFirstPageLifeMs = 5000; // the other views do not wait longer for it
constexpr int kProfileLifeMs = 35000; // new cookies are on the disk after 30 s
constexpr int kPrivateNameRestMs = 5000; // the engine closes the profile within a second

QString defaultUserAgent;

/// Keeps a profile open with an empty view. The engine closes a profile with its last
/// view and writes the newest cookies only then: a view that opens it again at once
/// would miss them.
struct Keeper
{
    ComPtr<ICoreWebView2Environment10> environment;
    std::shared_ptr<WebView2View> view; // comes up a little later
};

// Lets it go after a while, or with the application.
void dropLater(std::shared_ptr<void> object, int ms)
{
    if (!QCoreApplication::instance())
        return;
    static std::map<int, std::shared_ptr<void>> kept;
    static int last = 0;
    static const bool droppedAtExit = [] {
        qAddPostRoutine([] {
            while (!kept.empty())
                const auto dropped = kept.extract(kept.begin()); // a view brings its keeper here
        });
        return true;
    }();
    Q_UNUSED(droppedAtExit)
    const int id = ++last;
    kept.emplace(id, std::move(object));
    QTimer::singleShot(ms, QCoreApplication::instance(), [id] { const auto dropped = kept.extract(id); });
}

void shutDefaults(ICoreWebView2Settings9 *settings)
{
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
        if (QObject *loop = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(loop, [ready, code, view]() {
                ready(code, SUCCEEDED(code) ? view : nullptr);
                if (view.use_count() == 1 && view->controller)
                    closeLater(view); // nobody took it
            }, Qt::QueuedConnection);
        }
    };
}

void createInEnvironment(ICoreWebView2Environment10 *environment, const WebView2Profile &profile, Ready ready)
{
    ComPtr<ICoreWebView2ControllerOptions> options;
    HRESULT code = environment->CreateCoreWebView2ControllerOptions(&options);
    if (SUCCEEDED(code) && !profile.name.isEmpty())
        code = options->put_ProfileName(wide(profile.name));
    if (SUCCEEDED(code))
        code = options->put_IsInPrivateModeEnabled(profile.offTheRecord);

    const auto created = [environment = ComPtr<ICoreWebView2Environment10>(environment), profile,
                          ready](HRESULT code, ICoreWebView2Controller *controller) {
        const auto view = std::make_shared<WebView2View>();
        view->environment = environment;
        if (controller)
            code = fill(*view, controller);
        else if (SUCCEEDED(code))
            code = E_FAIL;
        if (SUCCEEDED(code)) {
            // An engine that has ended does not tell it any more.
            if (profile.offTheRecord)
                view->endingFolder = textOf(view->profile.Get(), &ICoreWebView2Profile::get_ProfilePath);
            view->controller->put_IsVisible(FALSE);
            view->controller->put_ShouldDetectMonitorScaleChanges(FALSE); // the backend sets the scale
            shutDefaults(view->settings.Get());
            if (defaultUserAgent.isEmpty())
                defaultUserAgent = textOf(view->settings.Get(), &ICoreWebView2Settings2::get_UserAgent);
            view->profile->put_DefaultDownloadFolderPath(wide(QDir::toNativeSeparators(WebView2Runtime::waitingDownloadsFolder())));
        }
        ready(code, view);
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

// Gives the one of the profile, and asks for it when there is none. A private profile
// closes with its view, but its name is not free yet: the next view shall find nothing.
std::shared_ptr<void> keeperOf(ICoreWebView2Environment10 *environment, const WebView2Profile &profile)
{
    static QHash<QString, std::weak_ptr<Keeper>> keepers;
    if (profile.offTheRecord)
        return profile.lease;
    std::shared_ptr<Keeper> keeper = keepers.value(profile.name).lock();
    if (!keeper || keeper->environment.Get() != environment) {
        keeper = std::make_shared<Keeper>();
        keeper->environment = environment;
        keepers[profile.name] = keeper;
        createInEnvironment(environment, profile, onEventLoop([asked = std::weak_ptr<Keeper>(keeper)](
                                                                  HRESULT, const std::shared_ptr<WebView2View> &view) {
            if (const auto keeper = asked.lock())
                keeper->view = view;
        }));
    }
    return keeper;
}

void createOnce(const WebView2Profile &profile, Ready ready)
{
    WebView2Runtime::withEnvironment(
        [profile, ready = onEventLoop(std::move(ready))](HRESULT code, ICoreWebView2Environment10 *environment) {
            if (!environment) {
                ready(FAILED(code) ? code : E_FAIL, nullptr);
                return;
            }
            const auto keeper = keeperOf(environment, profile); // is there before the view
            createInEnvironment(environment, profile, [ready, keeper, used = ComPtr<ICoreWebView2Environment10>(environment)](
                                                          HRESULT code, const std::shared_ptr<WebView2View> &view) {
                if (FAILED(code))
                    WebView2Runtime::dropEnvironment(used.Get());
                view->keeper = keeper;
                ready(code, view);
            });
        });
}

} // namespace

WebView2View::~WebView2View()
{
    if (!controller)
        return;
    if (!endingFolder.isEmpty())
        WebView2Runtime::removeAfterEngine(endingFolder);
    controller->Close();
    if (keeper)
        dropLater(std::move(keeper), endingFolder.isEmpty() ? kProfileLifeMs : kPrivateNameRestMs);
}

void closeLater(const std::shared_ptr<WebView2View> &view)
{
    view->controller->put_IsVisible(FALSE);
    view->controller->put_ParentWindow(parkingWindow());
    dropLater(view, kUnusedViewLifeMs);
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

void showFirstPage(ICoreWebView2Environment10 *environment, std::function<void()> shown)
{
    createInEnvironment(environment, {}, onEventLoop([shown](HRESULT, const std::shared_ptr<WebView2View> &view) {
        const auto answer = std::make_shared<Answer<>>([shown](HRESULT) { shown(); });
        if (!view)
            return; // the next view tells what is wrong
        on(view->web.Get(), &ICoreWebView2::add_NavigationCompleted, ViewGuard(QCoreApplication::instance()),
           [answer](IUnknown *) { answer->give(S_OK); });
        view->web->Navigate(L"about:blank");
        dropLater(view, kFirstPageLifeMs);
    }));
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
