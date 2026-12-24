// A program with WebView2 and nothing else: how long does each step of its start take?
// ORDER has the steps, one after the other: open a view in a profile (d default, n and m named,
// p private), a dot = the last view goes to about:blank, a digit = wait so many 100 ms.
// The last view shows the page. HOLD keeps the program for so many ms.
#include <windows.h>
#include <wrl.h>
#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace Microsoft::WRL;

static ULONGLONG start;
static HWND window;
static std::string order;
static const wchar_t *address;
static ComPtr<ICoreWebView2Environment10> environment;
static std::vector<ComPtr<ICoreWebView2Controller>> controllers;
static ComPtr<ICoreWebView2> web;

static void told(const char *what)
{
    std::printf("%s %llu\n", what, GetTickCount64() - start);
    std::fflush(stdout);
}

static HRESULT show(ICoreWebView2Controller *controller)
{
    controller->get_CoreWebView2(&web);
    EventRegistrationToken token;
    web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
        [](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *) -> HRESULT {
            told("page");
            PostQuitMessage(0);
            return S_OK;
        }).Get(), &token);
    return web->Navigate(address);
}

static HRESULT step(size_t at);

static HRESULT create(size_t at)
{
    const char kind = order[at];
    ComPtr<ICoreWebView2ControllerOptions> options;
    environment->CreateCoreWebView2ControllerOptions(&options);
    if (kind != 'd')
        options->put_ProfileName(kind == 'n' ? L"0b1f0a52-55a4-5b0c-8c1e-0c5d7a0f6d11"
                                 : kind == 'm' ? L"5d0c9a3e-1f77-5c41-9a55-7b1b4f0f2c22"
                                               : L"otr-7e3b1f6c-26a1-4f0b-8d5e-3c9a1b2d4e33");
    options->put_IsInPrivateModeEnabled(kind == 'p');
    return environment->CreateCoreWebView2ControllerWithOptions(window, options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
            [at, kind](HRESULT, ICoreWebView2Controller *created) -> HRESULT {
                if (!created)
                    ExitProcess(3);
                const char name[] = {kind, 0};
                told(name);
                controllers.push_back(created);
                return step(at + 1);
            }).Get());
}

static size_t waiting;

static HRESULT step(size_t at)
{
    if (at == order.size())
        return show(controllers.back().Get());
    if (order[at] == '.') {
        ComPtr<ICoreWebView2> last;
        controllers.back()->get_CoreWebView2(&last);
        EventRegistrationToken token;
        last->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
            [at](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *) -> HRESULT {
                told("blank");
                return step(at + 1);
            }).Get(), &token);
        return last->Navigate(L"about:blank");
    }
    if (order[at] >= '0' && order[at] <= '9') {
        waiting = at;
        SetTimer(nullptr, 0, 100 * (order[at] - '0'), [](HWND, UINT, UINT_PTR id, DWORD) {
            KillTimer(nullptr, id);
            step(waiting + 1);
        });
        return S_OK;
    }
    return create(at);
}

int wmain(int, wchar_t **argv)
{
    order = std::getenv("ORDER");
    address = argv[2];
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    WNDCLASSW type = {};
    type.lpfnWndProc = DefWindowProcW;
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"Bare";
    RegisterClassW(&type);
    window = CreateWindowExW(0, type.lpszClassName, L"bare", WS_OVERLAPPEDWINDOW, 0, 0, 800, 600, nullptr, nullptr,
                             type.hInstance, nullptr);
    ShowWindow(window, SW_SHOW);
    const auto options = Make<CoreWebView2EnvironmentOptions>();
    start = GetTickCount64();
    const HRESULT asked = CreateCoreWebView2EnvironmentWithOptions(nullptr, argv[1], options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [](HRESULT, ICoreWebView2Environment *created) -> HRESULT {
                if (!created)
                    ExitProcess(2);
                told("environment");
                created->QueryInterface(IID_PPV_ARGS(&environment));
                return step(0);
            }).Get());
    if (FAILED(asked))
        return 4;
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (const char *hold = std::getenv("HOLD")) {
        SetTimer(nullptr, 0, std::atoi(hold), [](HWND, UINT, UINT_PTR, DWORD) { PostQuitMessage(0); });
        while (GetMessageW(&message, nullptr, 0, 0) > 0)
            DispatchMessageW(&message);
    }
    for (const auto &controller : controllers)
        controller->Close();
    return 0;
}
