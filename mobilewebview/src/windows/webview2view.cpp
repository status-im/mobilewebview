#include "webview2view.h"

#include "webview2runtime.h"
#include "webview2support.h"

#include <QDir>

#include <vector>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

using Ready = std::function<void(HRESULT, std::shared_ptr<WebView2View>)>;

QString defaultUserAgent;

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
        std::shared_ptr<WebView2View> view;
        if (controller) {
            view = std::make_shared<WebView2View>();
            view->environment = environment;
            view->profileEndsHere = profile.endsWithView;
            code = fill(*view, controller);
        }
        if (FAILED(code) || !view) {
            ready(FAILED(code) ? code : E_FAIL, nullptr);
            return;
        }
        view->controller->put_IsVisible(FALSE);
        view->controller->put_ShouldDetectMonitorScaleChanges(FALSE); // the backend sets the scale
        shutDefaults(view->settings.Get());
        if (defaultUserAgent.isEmpty())
            defaultUserAgent = textOf(view->settings.Get(), &ICoreWebView2Settings2::get_UserAgent);
        // Downloads wait here until the host says where they go.
        const QString downloads = WebView2Runtime::dataFolder() + QStringLiteral("/Downloads");
        view->profile->put_DefaultDownloadFolderPath(wide(QDir::toNativeSeparators(downloads)));
        ready(S_OK, view);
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

void createOnce(const WebView2Profile &profile, Ready ready)
{
    WebView2Runtime::withEnvironment(
        [profile, ready = std::move(ready)](HRESULT code, ICoreWebView2Environment10 *environment) {
            if (!environment) {
                ready(code, nullptr);
                return;
            }
            createInEnvironment(environment, profile, [ready, used = ComPtr<ICoreWebView2Environment10>(environment)](
                                                          HRESULT code, std::shared_ptr<WebView2View> view) {
                if (!view)
                    WebView2Runtime::dropEnvironment(used.Get());
                ready(code, view);
            });
        });
}

} // namespace

WebView2View::~WebView2View()
{
    if (!controller)
        return;
    if (profileEndsHere && profile) {
        // The view goes a moment later, with its profile: closed right now it
        // would keep the profile.
        const auto last = std::make_shared<std::pair<ComPtr<ICoreWebView2Controller>, ComPtr<ICoreWebView2Profile>>>(controller, profile);
        EventRegistrationToken token = {};
        profile->add_Deleted(Callback<ICoreWebView2ProfileDeletedEventHandler>(
            [last](ICoreWebView2Profile *, IUnknown *) -> HRESULT {
                *last = {};
                return S_OK;
            }).Get(), &token);
        controller->put_IsVisible(FALSE);
        controller->put_ParentWindow(parkingWindow());
        if (SUCCEEDED(profile->Delete()))
            return;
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
