// A program with one WebView2 and nothing else: how long does each step of its start take?
// BARE names the ways of the library that it takes over: http, crash, profile, hidden, twice, settings.
#include <windows.h>
#include <wrl.h>
#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace Microsoft::WRL;

static ULONGLONG start;

static void told(const char *what)
{
    std::printf("%s %llu\n", what, GetTickCount64() - start);
    std::fflush(stdout);
}

static bool with(const char *way)
{
    const char *all = std::getenv("BARE");
    return all && std::strstr(all, way);
}

static HRESULT createController(ICoreWebView2Environment *environment, HWND window,
                                ICoreWebView2CreateCoreWebView2ControllerCompletedHandler *handler)
{
    if (!with("profile"))
        return environment->CreateCoreWebView2Controller(window, handler);
    ComPtr<ICoreWebView2Environment10> newer;
    environment->QueryInterface(IID_PPV_ARGS(&newer));
    ComPtr<ICoreWebView2ControllerOptions> options;
    newer->CreateCoreWebView2ControllerOptions(&options);
    options->put_ProfileName(L"0b1f0a52-55a4-5b0c-8c1e-0c5d7a0f6d11");
    options->put_IsInPrivateModeEnabled(FALSE);
    return newer->CreateCoreWebView2ControllerWithOptions(window, options.Get(), handler);
}

static void shut(ICoreWebView2 *web)
{
    ComPtr<ICoreWebView2Settings> settings;
    web->get_Settings(&settings);
    ComPtr<ICoreWebView2Settings9> all;
    settings.As(&all);
    all->put_AreDevToolsEnabled(FALSE);
    all->put_AreHostObjectsAllowed(FALSE);
    all->put_IsWebMessageEnabled(FALSE);
    all->put_IsReputationCheckingRequired(FALSE);
    all->put_IsGeneralAutofillEnabled(FALSE);
    all->put_IsPasswordAutosaveEnabled(FALSE);
    all->put_AreBrowserAcceleratorKeysEnabled(FALSE);
    all->put_IsZoomControlEnabled(FALSE);
    all->put_IsSwipeNavigationEnabled(FALSE);
    all->put_IsStatusBarEnabled(FALSE);
}

int wmain(int, wchar_t **argv)
{
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    WNDCLASSW type = {};
    type.lpfnWndProc = DefWindowProcW;
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"Bare";
    RegisterClassW(&type);
    const bool hidden = with("hidden");
    const HWND window = CreateWindowExW(0, type.lpszClassName, L"bare", hidden ? WS_POPUP : WS_OVERLAPPEDWINDOW, 0, 0,
                                        hidden ? 100 : 800, hidden ? 100 : 600, nullptr, nullptr, type.hInstance, nullptr);
    if (!hidden)
        ShowWindow(window, SW_SHOW);
    const auto options = Make<CoreWebView2EnvironmentOptions>();
    if (with("crash")) {
        ComPtr<ICoreWebView2EnvironmentOptions3> crash;
        options.As(&crash);
        crash->put_IsCustomCrashReportingEnabled(TRUE);
    }
    ComPtr<ICoreWebView2Controller> controller, other;
    ComPtr<ICoreWebView2> web;
    start = GetTickCount64();
    const HRESULT asked = CreateCoreWebView2EnvironmentWithOptions(nullptr, argv[1], options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [&](HRESULT, ICoreWebView2Environment *environment) -> HRESULT {
                told("environment");
                if (!environment)
                    ExitProcess(2);
                if (with("twice")) {
                    createController(environment, window, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [&](HRESULT, ICoreWebView2Controller *created) -> HRESULT { other = created; return S_OK; }).Get());
                }
                return createController(environment, window,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [&](HRESULT, ICoreWebView2Controller *created) -> HRESULT {
                            told("controller");
                            if (!created)
                                ExitProcess(3);
                            controller = created;
                            if (hidden)
                                controller->put_IsVisible(FALSE);
                            controller->get_CoreWebView2(&web);
                            if (with("settings"))
                                shut(web.Get());
                            EventRegistrationToken token;
                            web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
                                [](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *) -> HRESULT {
                                    told("page");
                                    PostQuitMessage(0);
                                    return S_OK;
                                }).Get(), &token);
                            return with("http") ? web->Navigate(argv[2]) : web->NavigateToString(L"<title>page</title>");
                        }).Get());
            }).Get());
    if (FAILED(asked))
        return 4;
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    controller->Close();
    if (other)
        other->Close();
    return 0;
}
