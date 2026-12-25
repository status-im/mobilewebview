#include "webview2devtools.h"

#include <QJsonDocument>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

QJsonObject parse(LPCWSTR json)
{
    return json ? QJsonDocument::fromJson(QString::fromWCharArray(json).toUtf8()).object() : QJsonObject();
}

} // namespace

WebView2DevTools::WebView2DevTools(ICoreWebView2 *web)
    : m_web(web)
{
}

void WebView2DevTools::call(const char *method, const QJsonObject &parameters, Reply reply)
{
    const auto pending = std::make_shared<PendingReply>([reply = std::move(reply)](HRESULT code, const QJsonObject &result) {
        if (!reply)
            return;
        const QJsonObject error = result.value(QLatin1String("error")).toObject();
        reply(code, error.isEmpty() ? result : error);
    });
    m_pending.removeIf([](const std::weak_ptr<PendingReply> &call) { return call.expired(); });
    m_pending.append(pending);

    const QString json = QString::fromUtf8(QJsonDocument(parameters).toJson(QJsonDocument::Compact));
    const HRESULT code = m_web->CallDevToolsProtocolMethod(
        wide(QString::fromLatin1(method)), wide(json),
        Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
            [pending](HRESULT code, LPCWSTR result) -> HRESULT {
                pending->give(code, parse(result));
                return S_OK;
            }).Get());
    if (FAILED(code))
        pending->give(code, {});
}

void WebView2DevTools::listen(const char *event, std::function<void(const QJsonObject &)> handler)
{
    ComPtr<ICoreWebView2DevToolsProtocolEventReceiver> receiver;
    if (FAILED(m_web->GetDevToolsProtocolEventReceiver(wide(QString::fromLatin1(event)), &receiver)))
        return;
    EventRegistrationToken token = {};
    receiver->add_DevToolsProtocolEventReceived(
        Callback<ICoreWebView2DevToolsProtocolEventReceivedEventHandler>(
            [handler = std::move(handler)](ICoreWebView2 *, ICoreWebView2DevToolsProtocolEventReceivedEventArgs *args) -> HRESULT {
                handler(parse(wide(textOf(args, &ICoreWebView2DevToolsProtocolEventReceivedEventArgs::get_ParameterObjectAsJson))));
                return S_OK;
            }).Get(), &token);
}

void WebView2DevTools::failPending()
{
    const auto pending = std::exchange(m_pending, {});
    for (const std::weak_ptr<PendingReply> &call : pending) {
        if (const auto reply = call.lock())
            reply->give(E_ABORT, {});
    }
}
