#pragma once

#include "webview2support.h"

#include <QJsonObject>
#include <QList>

/// The DevTools Protocol of one view, for what WebView2 has no call of its own.
/// Its Runtime domain stays off: a page can notice it.
class WebView2DevTools
{
public:
    using Reply = std::function<void(HRESULT, const QJsonObject &)>;

    explicit WebView2DevTools(ICoreWebView2 *web);

    /// Answers of calls come in the order of the calls. A failure carries the
    /// reason in "message".
    void call(const char *method, const QJsonObject &parameters = {}, Reply reply = {});
    void listen(const char *event, std::function<void(const QJsonObject &)> handler);

    /// Fails the calls that still wait: an ended renderer answers none of them.
    void failPending();

private:
    using PendingReply = Answer<QJsonObject>;

    Microsoft::WRL::ComPtr<ICoreWebView2> m_web;
    QList<std::weak_ptr<PendingReply>> m_pending;
};
