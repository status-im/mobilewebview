#pragma once

#include "webview2headers.h"

#include <QString>

#include <functional>
#include <memory>

/// Where a view keeps its data.
struct WebView2Profile
{
    QString name; // empty for the default one
    bool offTheRecord = false;
    std::shared_ptr<void> lease; // of the name of a private one
};

/// A WebView2 with the interfaces this library uses. Closes with the object.
class WebView2View
{
public:
    WebView2View() = default;
    ~WebView2View();
    WebView2View(const WebView2View &) = delete;
    WebView2View &operator=(const WebView2View &) = delete;

    Microsoft::WRL::ComPtr<ICoreWebView2Environment10> environment;
    Microsoft::WRL::ComPtr<ICoreWebView2Controller3> controller;
    Microsoft::WRL::ComPtr<ICoreWebView2_27> web;
    Microsoft::WRL::ComPtr<ICoreWebView2Settings9> settings;
    Microsoft::WRL::ComPtr<ICoreWebView2Profile8> profile;
    QString endingFolder; // of a private profile
    std::shared_ptr<void> keeper; // of the profile, or of the name of a private one; goes a while later
};

/// Creates a hidden view outside of every window of the host, with what the
/// engine opens or sends by itself shut. Gives null and the reason when that
/// fails; the answer comes from the event loop.
void createWebView2(const WebView2Profile &profile,
                    std::function<void(HRESULT, std::shared_ptr<WebView2View>)> ready);

/// Shows an empty page in the default profile. Answers when it is there, or when it does not come.
void showFirstPage(ICoreWebView2Environment10 *environment, std::function<void()> shown);

/// Closes a view that has shown no page after a while. One that closes right
/// after it came up can end the engine of Runtime 131, and every other view with it.
void closeLater(const std::shared_ptr<WebView2View> &view);

/// Never shown; holds the views that have no window of the host.
HWND parkingWindow();

/// The User-Agent of the engine itself; empty until the first view exists.
QString knownDefaultUserAgent();

/// Gives it in any case, with a view made for that when there is no other.
void withDefaultUserAgent(std::function<void(const QString &)> known);
