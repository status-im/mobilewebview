#include "webview2view.h"

#include "webview2runtime.h"
#include "webview2support.h"

#include <QCoreApplication>
#include <QDir>
#include <QTimer>

#include <deque>
#include <vector>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

using Ready = std::function<void(HRESULT, std::shared_ptr<WebView2View>)>;

constexpr int kUnusedViewLifeMs = 1000;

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
    settings->put_IsReputationCheckingRequired(qEnvironmentVariable("MWV_VARIANT") == QLatin1String("smartscreen"));
    settings->put_IsGeneralAutofillEnabled(FALSE);
    settings->put_IsPasswordAutosaveEnabled(FALSE);
    // Keys, gestures and bars of a browser belong to the host.
    settings->put_AreBrowserAcceleratorKeysEnabled(qEnvironmentVariable("MWV_VARIANT") == QLatin1String("browserkeys"));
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
                if (view.use_count() == 1 && view->controller && qEnvironmentVariable("MWV_VARIANT") != QLatin1String("now"))
                    closeLater(view); // nobody took it
            }, Qt::QueuedConnection);
        }
    };
}

void createInEnvironment(ICoreWebView2Environment10 *environment, const WebView2Profile &profile, Ready ready)
{
    trace(QStringLiteral("view: create '%1' in env %2").arg(profile.name).arg(quintptr(environment), 0, 16));
    ComPtr<ICoreWebView2ControllerOptions> options;
    HRESULT code = environment->CreateCoreWebView2ControllerOptions(&options);
    if (SUCCEEDED(code) && !profile.name.isEmpty())
        code = options->put_ProfileName(wide(profile.name));
    if (SUCCEEDED(code))
        code = options->put_IsInPrivateModeEnabled(profile.offTheRecord);

    const auto created = [environment = ComPtr<ICoreWebView2Environment10>(environment), profile,
                          ready](HRESULT code, ICoreWebView2Controller *controller) {
        trace(QStringLiteral("view: created '%1' %2 %3").arg(profile.name, errorText(code)).arg(quintptr(controller), 0, 16));
        const auto view = std::make_shared<WebView2View>();
        view->environment = environment;
        if (controller)
            code = fill(*view, controller);
        else if (SUCCEEDED(code))
            code = E_FAIL;
        trace(QStringLiteral("view: filled '%1' %2, engine %3").arg(profile.name, errorText(code))
                  .arg(valueOf(view->web.Get(), &ICoreWebView2::get_BrowserProcessId)));
        if (SUCCEEDED(code)) {
            // An engine that has ended does not tell it any more.
            if (profile.endsWithView)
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

void createOnce(const WebView2Profile &profile, Ready ready)
{
    WebView2Runtime::withEnvironment(
        [profile, ready = onEventLoop(std::move(ready))](HRESULT code, ICoreWebView2Environment10 *environment) {
            if (!environment) {
                ready(FAILED(code) ? code : E_FAIL, nullptr);
                return;
            }
            createInEnvironment(environment, profile, [ready, used = ComPtr<ICoreWebView2Environment10>(environment)](
                                                          HRESULT code, const std::shared_ptr<WebView2View> &view) {
                if (FAILED(code))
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
    trace(QStringLiteral("view: close %1, engine %2").arg(quintptr(static_cast<ICoreWebView2Controller *>(controller.Get())), 0, 16)
              .arg(valueOf(web.Get(), &ICoreWebView2::get_BrowserProcessId)));
    if (!endingFolder.isEmpty()) {
        // Delete() alone leaves the folder of the last view.
        WebView2Runtime::removeAfterEngine(endingFolder);
        profile->Delete();
    }
    controller->Close();
}

void closeLater(const std::shared_ptr<WebView2View> &view)
{
    static std::deque<std::shared_ptr<WebView2View>> views;
    static const bool closedAtExit = [] {
        qAddPostRoutine([] { views.clear(); });
        return true;
    }();
    Q_UNUSED(closedAtExit)
    view->controller->put_IsVisible(FALSE);
    view->controller->put_ParentWindow(parkingWindow());
    views.push_back(view);
    QTimer::singleShot(kUnusedViewLifeMs, QCoreApplication::instance(), [] { views.pop_front(); });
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
