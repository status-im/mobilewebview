#include "webview2downloads.h"

#include "webview2devtools.h"

#include "MobileWebView/mobilewebviewdownload.h"
#include "common/mobilewebviewbackend_p.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>

#include <tuple>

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

    QString path; // of the host, once it is known
    ComPtr<ICoreWebView2DownloadOperation> operation;
    int continued = 0; // times it broke off and went on
    bool paused = false;
    qint64 received = 0; // at the last look
    int stood = 0; // looks without a new byte since it broke off

    // Loads an address that the host named.
    std::shared_ptr<WebView2View> helper;
    std::unique_ptr<WebView2DevTools> devTools;
    bool isFile = false;
};

namespace {

constexpr int kLookMs = 10000;
// Looks until a transfer is given up that waits to go on, or that went on and stands.
constexpr int kLooksUntilNext = 3;
constexpr int kLooksWithoutBytes = 12;

// WebView2 goes on with a transfer that broke off by itself: as a new download,
// which starts with the reason of the break and has to be told the path again.
bool isBroken(ICoreWebView2DownloadOperation *operation)
{
    return valueOf(operation, &ICoreWebView2DownloadOperation::get_InterruptReason)
        != COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NONE;
}

QString addressOf(ICoreWebView2DownloadOperation *operation)
{
    return textOf(operation, &ICoreWebView2DownloadOperation::get_Uri);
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
        trace(QStringLiteral("dl: starting op %1 state %2 reason %3 at %4").arg(quintptr(operation.Get()), 0, 16)
                  .arg(int(valueOf(operation.Get(), &ICoreWebView2DownloadOperation::get_State)))
                  .arg(int(valueOf(operation.Get(), &ICoreWebView2DownloadOperation::get_InterruptReason)))
                  .arg(valueOf(operation.Get(), &ICoreWebView2DownloadOperation::get_BytesReceived)));
        for (auto it = m_transfers.cbegin(); it != m_transfers.cend(); ++it) {
            ICoreWebView2DownloadOperation *each = it.value()->operation.Get();
            trace(QStringLiteral("dl:   has %1 op %2 state %3 reason %4 at %5 waits %6").arg(it.key()).arg(quintptr(each), 0, 16)
                      .arg(int(valueOf(each, &ICoreWebView2DownloadOperation::get_State)))
                      .arg(int(valueOf(each, &ICoreWebView2DownloadOperation::get_InterruptReason)))
                      .arg(valueOf(each, &ICoreWebView2DownloadOperation::get_BytesReceived)).arg(bool(it.value()->deferral)));
        }
        if (isBroken(operation.Get())) {
            if (const auto id = brokenTransfer(operation.Get()))
                start(*id, args);
            else
                args->put_Cancel(TRUE);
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
    QObject::connect(&m_look, &QTimer::timeout, &m_look, [this]() { endForgotten(); });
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
    trace(QStringLiteral("dl: accept %1 state %2 reason %3").arg(id)
              .arg(int(valueOf(transfer->operation.Get(), &ICoreWebView2DownloadOperation::get_State)))
              .arg(int(valueOf(transfer->operation.Get(), &ICoreWebView2DownloadOperation::get_InterruptReason))));
    transfer->path = QDir::toNativeSeparators(path);
    setPath(id, transfer->request.Get());
    const ComPtr<ICoreWebView2Deferral> deferral = std::exchange(transfer->deferral, nullptr);
    deferral->Complete();
    return true;
}

void WebView2Downloads::setPath(quint64 id, ICoreWebView2DownloadStartingEventArgs *args)
{
    const HRESULT code = args->put_ResultFilePath(wide(m_transfers.value(id)->path));
    if (SUCCEEDED(code))
        return;
    args->put_Cancel(TRUE);
    m_guard.post([this, id, code]() { finish(id, QStringLiteral("Cannot save there (%1)").arg(errorText(code))); });
}

void WebView2Downloads::fetch(quint64 id, const QUrl &url, const QString &path,
                              const WebView2Profile &profile, const QString &userAgent)
{
    const auto transfer = std::make_shared<Transfer>();
    transfer->path = QDir::toNativeSeparators(path);
    m_transfers.insert(id, transfer);
    createWebView2(profile, [this, guard = m_guard, id, url, userAgent](HRESULT code, const std::shared_ptr<WebView2View> &helper) {
        if (!guard.alive() || !m_transfers.contains(id))
            return; // canceled meanwhile
        if (!helper) {
            finish(id, errorText(code));
            return;
        }
        m_transfers.value(id)->helper = helper;
        if (!userAgent.isEmpty())
            helper->settings->put_UserAgent(wide(userAgent));
        load(id, url);
    });
}

void WebView2Downloads::load(quint64 id, const QUrl &url)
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
    // The answers of a service worker do not come there.
    transfer->devTools->call("Network.enable");
    transfer->devTools->call("Network.setBypassServiceWorker", {{QStringLiteral("bypass"), true}});

    on(web, &ICoreWebView2_4::add_DownloadStarting, m_guard, [this, id](ICoreWebView2DownloadStartingEventArgs *args) {
        args->put_Handled(TRUE);
        ComPtr<ICoreWebView2DownloadOperation> operation;
        args->get_DownloadOperation(&operation);
        const auto transfer = m_transfers.value(id);
        if (transfer && (!transfer->operation || isBroken(operation.Get())))
            start(id, args);
        else
            args->put_Cancel(TRUE);
    });
    on(web, &ICoreWebView2::add_NavigationCompleted, m_guard, [this, id](ICoreWebView2NavigationCompletedEventArgs *args) {
        // A file ends the load without a page, and starts to download.
        const auto transfer = m_transfers.value(id);
        if (!transfer || (transfer->isFile && !valueOf(args, &ICoreWebView2NavigationCompletedEventArgs::get_IsSuccess)))
            return;
        const int error = valueOf(args, &ICoreWebView2NavigationCompletedEventArgs::get_WebErrorStatus);
        m_guard.post([this, id, error]() { finish(id, QStringLiteral("Cannot load the address (%1)").arg(error)); });
    });
    const HRESULT code = web->Navigate(wide(url.toString(QUrl::FullyEncoded)));
    if (FAILED(code))
        finish(id, errorText(code));
}

// Makes a file of whatever the address gives, also of what a view would show,
// but not of an error.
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
        const QString disposition = QStringLiteral("Content-Disposition");
        QJsonArray headers{QJsonObject{{QStringLiteral("name"), disposition},
                                       {QStringLiteral("value"), QStringLiteral("attachment")}}};
        const QJsonArray given = response.value(QLatin1String("responseHeaders")).toArray();
        for (const QJsonValue &header : given) {
            if (header[QLatin1String("name")].toString().compare(disposition, Qt::CaseInsensitive) != 0)
                headers.append(header);
        }
        answer.insert(QStringLiteral("responseCode"), status);
        answer.insert(QStringLiteral("responseHeaders"), headers);
    }
    transfer->devTools->call("Fetch.continueResponse", answer);
}

// WebView2 does not tell which one of an address goes on: it is the one that
// broke off where the next operation starts.
std::optional<quint64> WebView2Downloads::brokenTransfer(ICoreWebView2DownloadOperation *next) const
{
    const auto received = [](ICoreWebView2DownloadOperation *operation) {
        return valueOf(operation, &ICoreWebView2DownloadOperation::get_BytesReceived);
    };
    const auto rank = [&](quint64 id) {
        const auto transfer = m_transfers.value(id);
        ICoreWebView2DownloadOperation *operation = transfer->operation.Get();
        return std::tuple(received(operation) != received(next), !isBroken(operation), transfer->continued, id);
    };
    std::optional<quint64> found;
    for (auto it = m_transfers.cbegin(); it != m_transfers.cend(); ++it) {
        if (it.value()->helper || addressOf(it.value()->operation.Get()) != addressOf(next))
            continue;
        if (!found || rank(it.key()) < rank(*found))
            found = it.key();
    }
    return found;
}

void WebView2Downloads::start(quint64 id, ICoreWebView2DownloadStartingEventArgs *args)
{
    setPath(id, args);
    ComPtr<ICoreWebView2DownloadOperation> operation;
    args->get_DownloadOperation(&operation);
    follow(id, operation.Get());
}

void WebView2Downloads::follow(quint64 id, ICoreWebView2DownloadOperation *operation)
{
    const auto transfer = m_transfers.value(id);
    trace(QStringLiteral("dl: %1 follows op %2, path %3").arg(id).arg(quintptr(operation), 0, 16).arg(transfer->path));
    if (transfer->operation && transfer->operation.Get() != operation) {
        m_replaced.push_back(transfer->operation);
        ++transfer->continued;
    }
    transfer->operation = operation;
    if (transfer->paused)
        operation->Pause();
    on(operation, &ICoreWebView2DownloadOperation::add_BytesReceivedChanged, m_guard, [this, id](IUnknown *) {
        m_guard.post([this, id]() { reportProgress(id); });
    });
    on(operation, &ICoreWebView2DownloadOperation::add_StateChanged, m_guard, [this, id](IUnknown *) {
        m_guard.post([this, id]() { onStateChanged(id); });
    });
    if (qEnvironmentVariable("MWV_VARIANT") != QLatin1String("deaf"))
        m_guard.post([this, id]() { onStateChanged(id); }); // it may have ended meanwhile
    if (!m_look.isActive())
        m_look.start(kLookMs);
}

void WebView2Downloads::reportProgress(quint64 id)
{
    const auto transfer = m_transfers.value(id);
    if (!transfer)
        return;
    m_backend->onDownloadProgress(
        id, valueOf(transfer->operation.Get(), &ICoreWebView2DownloadOperation::get_BytesReceived),
        valueOf(transfer->operation.Get(), &ICoreWebView2DownloadOperation::get_TotalBytesToReceive));
}

void WebView2Downloads::onStateChanged(quint64 id)
{
    const auto transfer = m_transfers.value(id);
    if (!transfer)
        return;
    ICoreWebView2DownloadOperation *operation = transfer->operation.Get();
    trace(QStringLiteral("dl: %1 op %2 changed, state %3 reason %4 at %5").arg(id).arg(quintptr(operation), 0, 16)
              .arg(int(valueOf(operation, &ICoreWebView2DownloadOperation::get_State)))
              .arg(int(valueOf(operation, &ICoreWebView2DownloadOperation::get_InterruptReason)))
              .arg(valueOf(operation, &ICoreWebView2DownloadOperation::get_BytesReceived)));
    switch (valueOf(operation, &ICoreWebView2DownloadOperation::get_State)) {
    case COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED:
        m_guard.post([this, id]() { finish(id, {}); });
        reportProgress(id); // nothing else tells about the last bytes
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

// When two transfers go on at the same moment, or one does and a new one starts,
// WebView2 can forget one of them: it stays broken, and no event tells.
void WebView2Downloads::endForgotten()
{
    for (auto it = m_transfers.cbegin(); it != m_transfers.cend(); ++it) {
        Transfer &transfer = *it.value();
        ICoreWebView2DownloadOperation *operation = transfer.operation.Get();
        const qint64 received = valueOf(operation, &ICoreWebView2DownloadOperation::get_BytesReceived);
        const bool stands = isBroken(operation) && !transfer.paused && !transfer.deferral && received == transfer.received;
        transfer.received = received;
        transfer.stood = stands ? transfer.stood + 1 : 0;
        trace(QStringLiteral("dl: look at %1, state %2 reason %3 at %4, stood %5, paused %6").arg(it.key())
                  .arg(int(valueOf(operation, &ICoreWebView2DownloadOperation::get_State)))
                  .arg(int(valueOf(operation, &ICoreWebView2DownloadOperation::get_InterruptReason)))
                  .arg(received).arg(transfer.stood).arg(transfer.paused));
        if (transfer.stood == (transfer.continued ? kLooksWithoutBytes : kLooksUntilNext))
            m_guard.post([this, id = it.key()]() { finish(id, QStringLiteral("The transfer broke off and did not go on")); });
    }
}

std::shared_ptr<WebView2Downloads::Transfer> WebView2Downloads::take(quint64 id)
{
    const auto transfer = m_transfers.take(id);
    if (m_transfers.isEmpty()) {
        m_replaced.clear();
        m_look.stop();
    }
    return transfer;
}

void WebView2Downloads::finish(quint64 id, const QString &error)
{
    const auto transfer = take(id);
    trace(QStringLiteral("dl: %1 ends '%2'").arg(id).arg(error));
    if (transfer)
        m_backend->onDownloadFinished(id, error.isEmpty(), error);
}

QList<quint64> WebView2Downloads::accepted() const
{
    QList<quint64> ids;
    for (auto it = m_transfers.cbegin(); it != m_transfers.cend(); ++it) {
        if (!it.value()->path.isEmpty())
            ids.append(it.key());
    }
    return ids;
}

void WebView2Downloads::cancel(quint64 id)
{
    take(id);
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
    for (int after : {0, 100, 300}) {
        QTimer::singleShot(after, &m_look, [transfer, after] {
            trace(QStringLiteral("dl: %1 ms after resume: state %2 reason %3 at %4").arg(after)
                      .arg(int(valueOf(transfer->operation.Get(), &ICoreWebView2DownloadOperation::get_State)))
                      .arg(int(valueOf(transfer->operation.Get(), &ICoreWebView2DownloadOperation::get_InterruptReason)))
                      .arg(valueOf(transfer->operation.Get(), &ICoreWebView2DownloadOperation::get_BytesReceived)));
        });
    }
}
