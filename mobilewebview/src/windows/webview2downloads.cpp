#include "webview2downloads.h"

#include "webview2devtools.h"

#include "MobileWebView/mobilewebviewdownload.h"
#include "common/mobilewebviewbackend_p.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>

#include <vector>

using Microsoft::WRL::ComPtr;

/// Ends the transfer with itself, unless the file is complete.
struct WebView2Downloads::Transfer
{
    ~Transfer()
    {
        if (deferral) {
            request->put_Cancel(TRUE);
            deferral->Complete();
        } else if (valueOf(operation.Get(), &ICoreWebView2DownloadOperation::get_State) != COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED
                   && operation) {
            operation->Cancel();
        }
    }

    // Until the host accepts a file of the page.
    ComPtr<ICoreWebView2DownloadStartingEventArgs> request;
    ComPtr<ICoreWebView2Deferral> deferral;

    ComPtr<ICoreWebView2DownloadOperation> operation;
    std::vector<ComPtr<ICoreWebView2DownloadOperation>> earlier;
    bool paused = false;

    // Loads an address that the host named.
    std::shared_ptr<WebView2View> helper;
    std::unique_ptr<WebView2DevTools> devTools;
    bool isFile = false;
};

namespace {

// After some failures WebView2 goes on by itself: it announces the transfer
// again with a new operation, and the one before tells nothing any more.
bool isContinuation(ICoreWebView2DownloadOperation *operation)
{
    return valueOf(operation, &ICoreWebView2DownloadOperation::get_InterruptReason)
        != COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NONE;
}

QString pathOf(ICoreWebView2DownloadOperation *operation)
{
    return textOf(operation, &ICoreWebView2DownloadOperation::get_ResultFilePath);
}

} // namespace

WebView2Downloads::WebView2Downloads(MobileWebViewBackendPrivate *backend, ICoreWebView2_27 *web,
                                     const ViewGuard &guard)
    : m_backend(backend)
    , m_guard(guard)
{
    on(web, &ICoreWebView2_4::add_DownloadStarting, guard, [this](ICoreWebView2DownloadStartingEventArgs *args) {
        args->put_Handled(TRUE); // no panel of the engine over the page
        ComPtr<ICoreWebView2DownloadOperation> operation;
        args->get_DownloadOperation(&operation);
        if (isContinuation(operation.Get())) {
            args->put_Cancel(!goOn(operation.Get()));
            return;
        }
        const auto transfer = std::make_shared<Transfer>();
        transfer->operation = operation;
        transfer->request = args;
        args->GetDeferral(&transfer->deferral);
        m_guard.post([this, transfer]() { offer(transfer); });
    });
    on(web, &ICoreWebView2::add_PermissionRequested, guard, [](ICoreWebView2PermissionRequestedEventArgs *args) {
        // The host is asked about every file anyway.
        if (valueOf(args, &ICoreWebView2PermissionRequestedEventArgs::get_PermissionKind)
            == COREWEBVIEW2_PERMISSION_KIND_MULTIPLE_AUTOMATIC_DOWNLOADS)
            args->put_State(COREWEBVIEW2_PERMISSION_STATE_ALLOW);
    });
}

void WebView2Downloads::offer(const std::shared_ptr<Transfer> &transfer)
{
    ICoreWebView2DownloadOperation *operation = transfer->operation.Get();
    const QString path = textOf(transfer->request.Get(), &ICoreWebView2DownloadStartingEventArgs::get_ResultFilePath);
    MobileWebViewDownload *download = m_backend->createDownload(
        QUrl(textOf(operation, &ICoreWebView2DownloadOperation::get_Uri)),
        QFileInfo(QDir::fromNativeSeparators(path)).fileName(),
        textOf(operation, &ICoreWebView2DownloadOperation::get_ContentDisposition),
        textOf(operation, &ICoreWebView2DownloadOperation::get_MimeType),
        valueOf(operation, &ICoreWebView2DownloadOperation::get_TotalBytesToReceive));
    if (!download)
        return;
    m_transfers.insert(download->downloadId(), transfer);
    follow(download->downloadId(), operation);
    m_backend->emitDownloadRequested(download);
}

bool WebView2Downloads::accept(quint64 id, const QString &path)
{
    const auto transfer = m_transfers.value(id);
    if (!transfer || !transfer->deferral)
        return false;
    transfer->request->put_ResultFilePath(wide(QDir::toNativeSeparators(path)));
    const ComPtr<ICoreWebView2Deferral> deferral = std::exchange(transfer->deferral, nullptr);
    deferral->Complete();
    return true;
}

void WebView2Downloads::fetch(quint64 id, const QUrl &url, const QString &path,
                              const WebView2Profile &profile, const QString &userAgent)
{
    m_transfers.insert(id, std::make_shared<Transfer>());
    createWebView2(profile, [this, guard = m_guard, id, url, path, userAgent](HRESULT code, std::shared_ptr<WebView2View> helper) {
        guard.post([this, id, url, path, userAgent, code, helper]() {
            const auto transfer = m_transfers.value(id);
            if (!transfer)
                return; // canceled meanwhile
            if (!helper) {
                finish(id, errorText(code));
                return;
            }
            transfer->helper = helper;
            if (!userAgent.isEmpty())
                helper->settings->put_UserAgent(wide(userAgent));
            load(id, url, path);
        });
    });
}

void WebView2Downloads::load(quint64 id, const QUrl &url, const QString &path)
{
    const auto transfer = m_transfers.value(id);
    ICoreWebView2_27 *web = transfer->helper->web.Get();
    transfer->devTools = std::make_unique<WebView2DevTools>(web);
    transfer->devTools->listen("Fetch.requestPaused", [this, guard = m_guard, id](const QJsonObject &response) {
        if (guard.alive())
            answerAsFile(id, response);
    });
    const QJsonObject responses{{QStringLiteral("requestStage"), QStringLiteral("Response")}};
    transfer->devTools->call("Fetch.enable", {{QStringLiteral("patterns"), QJsonArray{responses}}});

    on(web, &ICoreWebView2_4::add_DownloadStarting, m_guard, [this, id, path](ICoreWebView2DownloadStartingEventArgs *args) {
        args->put_Handled(TRUE);
        ComPtr<ICoreWebView2DownloadOperation> operation;
        args->get_DownloadOperation(&operation);
        const bool continues = isContinuation(operation.Get());
        const auto transfer = m_transfers.value(id);
        if (!transfer || (transfer->operation && !continues)) {
            args->put_Cancel(TRUE);
            return;
        }
        if (!continues)
            args->put_ResultFilePath(wide(QDir::toNativeSeparators(path)));
        follow(id, operation.Get());
    });
    on(web, &ICoreWebView2::add_NavigationCompleted, m_guard, [this, id](ICoreWebView2NavigationCompletedEventArgs *args) {
        // The end of the load of a file, which then starts to download.
        const auto transfer = m_transfers.value(id);
        if (!transfer || transfer->isFile)
            return;
        const int error = valueOf(args, &ICoreWebView2NavigationCompletedEventArgs::get_WebErrorStatus);
        m_guard.post([this, id, error]() { finish(id, QStringLiteral("Cannot load the address (%1)").arg(error)); });
    });
    const HRESULT code = web->Navigate(wide(url.toString(QUrl::FullyEncoded)));
    if (FAILED(code))
        finish(id, errorText(code));
}

// Makes a file of whatever the address gives, also of what a view would show.
void WebView2Downloads::answerAsFile(quint64 id, const QJsonObject &response)
{
    const auto transfer = m_transfers.value(id);
    if (!transfer)
        return;
    QJsonObject answer{{QStringLiteral("requestId"), response.value(QLatin1String("requestId"))}};
    const int status = response.value(QLatin1String("responseStatusCode")).toInt();
    if (status >= 400 || status == 204 || status == 205) {
        m_guard.post([this, id, status]() { finish(id, QStringLiteral("The server answered with HTTP %1").arg(status)); });
        return;
    }
    if (status >= 200 && status < 300) {
        transfer->isFile = true;
        QJsonArray headers = response.value(QLatin1String("responseHeaders")).toArray();
        headers.append(QJsonObject{{QStringLiteral("name"), QStringLiteral("Content-Disposition")},
                                   {QStringLiteral("value"), QStringLiteral("attachment")}});
        answer.insert(QStringLiteral("responseCode"), status);
        answer.insert(QStringLiteral("responseHeaders"), headers);
    }
    transfer->devTools->call("Fetch.continueResponse", answer);
}

bool WebView2Downloads::goOn(ICoreWebView2DownloadOperation *operation)
{
    const QString path = pathOf(operation);
    for (auto it = m_transfers.cbegin(); it != m_transfers.cend(); ++it) {
        if (pathOf(it.value()->operation.Get()) == path) {
            follow(it.key(), operation);
            return true;
        }
    }
    return false;
}

void WebView2Downloads::follow(quint64 id, ICoreWebView2DownloadOperation *operation)
{
    const auto transfer = m_transfers.value(id);
    if (transfer->operation && transfer->operation.Get() != operation)
        transfer->earlier.push_back(transfer->operation);
    transfer->operation = operation;
    if (transfer->paused)
        operation->Pause();
    on(operation, &ICoreWebView2DownloadOperation::add_BytesReceivedChanged, m_guard, [this, id](IUnknown *) {
        m_guard.post([this, id]() {
            const auto transfer = m_transfers.value(id);
            if (!transfer)
                return;
            m_backend->onDownloadProgress(
                id, valueOf(transfer->operation.Get(), &ICoreWebView2DownloadOperation::get_BytesReceived),
                valueOf(transfer->operation.Get(), &ICoreWebView2DownloadOperation::get_TotalBytesToReceive));
        });
    });
    on(operation, &ICoreWebView2DownloadOperation::add_StateChanged, m_guard, [this, id](IUnknown *) {
        m_guard.post([this, id]() { onStateChanged(id); });
    });
}

void WebView2Downloads::onStateChanged(quint64 id)
{
    const auto transfer = m_transfers.value(id);
    if (!transfer)
        return;
    ICoreWebView2DownloadOperation *operation = transfer->operation.Get();
    switch (valueOf(operation, &ICoreWebView2DownloadOperation::get_State)) {
    case COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED:
        finish(id, {});
        break;
    case COREWEBVIEW2_DOWNLOAD_STATE_INTERRUPTED: {
        const auto reason = valueOf(operation, &ICoreWebView2DownloadOperation::get_InterruptReason);
        if (reason != COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_USER_PAUSED)
            finish(id, QStringLiteral("The transfer broke off (%1)").arg(int(reason)));
        break;
    }
    default:
        break;
    }
}

void WebView2Downloads::finish(quint64 id, const QString &error)
{
    const auto transfer = m_transfers.take(id);
    if (transfer)
        m_backend->onDownloadFinished(id, error.isEmpty(), error);
}

void WebView2Downloads::cancel(quint64 id)
{
    m_transfers.remove(id);
}

void WebView2Downloads::pause(quint64 id)
{
    const auto transfer = m_transfers.value(id);
    if (!transfer)
        return;
    transfer->paused = true;
    if (transfer->operation)
        transfer->operation->Pause();
}

void WebView2Downloads::resume(quint64 id)
{
    const auto transfer = m_transfers.value(id);
    if (!transfer)
        return;
    transfer->paused = false;
    if (transfer->operation)
        transfer->operation->Resume();
}
