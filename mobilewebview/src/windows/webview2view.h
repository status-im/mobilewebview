#pragma once

#include "webview2headers.h"

#include <QElapsedTimer>
#include <QString>

#include <functional>
#include <memory>

/// Where a view keeps its data.
struct WebView2Profile
{
    QString name; // empty for the default one
    bool offTheRecord = false;
    bool endsWithView = false; // its folder goes too
};

/// A WebView2 with the interfaces this library uses.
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
    WebView2Profile asked; // for the profile
    QString endingFolder; // of a profile that goes with the view
    QElapsedTimer age;
    bool empty = true; // until the first load
};

/// Creates a hidden view outside of every window of the host, with what the
/// engine opens or sends by itself shut. Gives null and the reason when that
/// fails; the answer comes from the event loop. The last owner may let the view
/// go at any moment: it closes as soon as the engine can bear that.
void createWebView2(const WebView2Profile &profile,
                    std::function<void(HRESULT, std::shared_ptr<WebView2View>)> ready);

/// Never shown; holds the views that have no window of the host.
HWND parkingWindow();

/// The User-Agent of the engine itself; empty until the first view exists.
QString knownDefaultUserAgent();

/// Gives it in any case, with a view made for that when there is no other.
void withDefaultUserAgent(std::function<void(const QString &)> known);
