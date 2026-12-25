#pragma once

#include "webview2support.h"

class WebView2View;

/// Search in the page.
class WebView2Find
{
public:
    /// Null when the Runtime is too old for it.
    static std::unique_ptr<WebView2Find> create(const WebView2View &view, const ViewGuard &guard);

    /// The same text again goes to the next match.
    void find(const QString &text, bool backwards, bool caseSensitive);
    void stop();

    /// \a active counts from 0, and is -1 without a match.
    std::function<void(int active, int count)> onResult;

private:
    explicit WebView2Find(const ViewGuard &guard);
    void report();

    ViewGuard m_guard;
    Microsoft::WRL::ComPtr<ICoreWebView2Environment15> m_environment;
    Microsoft::WRL::ComPtr<ICoreWebView2Find> m_find;
    QString m_text;
    bool m_caseSensitive = false;
};
