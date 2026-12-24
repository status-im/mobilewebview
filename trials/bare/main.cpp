// A program with one WebView2 and nothing else: how long does each step of its start take?
#include <windows.h>
#include <wrl.h>
#include <WebView2.h>

#include <cstdio>

using namespace Microsoft::WRL;

static ULONGLONG start;

static void told(const char *what)
{
    std::printf("%s %llu\n", what, GetTickCount64() - start);
    std::fflush(stdout);
}

int wmain(int, wchar_t **argv)
{
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    WNDCLASSW type = {};
    type.lpfnWndProc = DefWindowProcW;
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"Bare";
    RegisterClassW(&type);
    const HWND window = CreateWindowExW(0, type.lpszClassName, L"bare", WS_OVERLAPPEDWINDOW, 0, 0, 800, 600,
                                        nullptr, nullptr, type.hInstance, nullptr);
    ShowWindow(window, SW_SHOW);
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> web;
    start = GetTickCount64();
    const HRESULT asked = CreateCoreWebView2EnvironmentWithOptions(nullptr, argv[1], nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [&](HRESULT, ICoreWebView2Environment *environment) -> HRESULT {
                told("environment");
                if (!environment)
                    ExitProcess(2);
                return environment->CreateCoreWebView2Controller(window,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [&](HRESULT, ICoreWebView2Controller *created) -> HRESULT {
                            told("controller");
                            if (!created)
                                ExitProcess(3);
                            controller = created;
                            controller->get_CoreWebView2(&web);
                            EventRegistrationToken token;
                            web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
                                [](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *) -> HRESULT {
                                    told("page");
                                    PostQuitMessage(0);
                                    return S_OK;
                                }).Get(), &token);
                            return web->NavigateToString(L"<title>page</title>");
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
    return 0;
}
