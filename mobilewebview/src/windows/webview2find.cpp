#include "webview2find.h"

#include "webview2view.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

std::unique_ptr<WebView2Find> WebView2Find::create(const WebView2View &view, const ViewGuard &guard)
{
    std::unique_ptr<WebView2Find> find(new WebView2Find(guard));
    ComPtr<ICoreWebView2_28> web;
    if (FAILED(view.web.As(&web)) || FAILED(view.environment.As(&find->m_environment))
        || FAILED(web->get_Find(&find->m_find)))
        return nullptr;

    WebView2Find *self = find.get();
    on(self->m_find.Get(), &ICoreWebView2Find::add_ActiveMatchIndexChanged, guard, [self](IUnknown *) { self->report(); });
    on(self->m_find.Get(), &ICoreWebView2Find::add_MatchCountChanged, guard, [self](IUnknown *) { self->report(); });
    // A search ends with its page.
    on(web.Get(), &ICoreWebView2::add_ContentLoading, guard, [self](IUnknown *) { self->m_text.clear(); });
    return find;
}

WebView2Find::WebView2Find(const ViewGuard &guard)
    : m_guard(guard)
{
}

void WebView2Find::find(const QString &text, bool backwards, bool caseSensitive)
{
    if (text.isEmpty()) {
        stop();
        return;
    }
    if (text == m_text && caseSensitive == m_caseSensitive) {
        if (backwards)
            m_find->FindPrevious();
        else
            m_find->FindNext();
        report();
        return;
    }

    m_text = text;
    m_caseSensitive = caseSensitive;
    ComPtr<ICoreWebView2FindOptions> options;
    if (FAILED(m_environment->CreateFindOptions(&options)))
        return; // the engine has ended
    options->put_FindTerm(wide(text));
    options->put_IsCaseSensitive(caseSensitive);
    options->put_ShouldHighlightAllMatches(TRUE);
    options->put_SuppressDefaultFindDialog(TRUE);
    m_find->Start(options.Get(), Callback<ICoreWebView2FindStartCompletedHandler>(
        [this, guard = m_guard, backwards](HRESULT) -> HRESULT {
            if (!guard.alive())
                return S_OK;
            if (backwards)
                m_find->FindPrevious(); // from the first match to the last one
            report();
            return S_OK;
        }).Get());
}

void WebView2Find::stop()
{
    m_text.clear();
    m_find->Stop();
    m_guard.post([result = onResult]() { result(-1, 0); });
}

void WebView2Find::report()
{
    m_guard.post([this]() {
        if (m_text.isEmpty())
            return;
        const int active = valueOf(m_find.Get(), &ICoreWebView2Find::get_ActiveMatchIndex); // the first one is 1
        const auto result = onResult; // the host may drop the view in it
        result(active > 0 ? active - 1 : -1, valueOf(m_find.Get(), &ICoreWebView2Find::get_MatchCount));
    });
}
