#pragma once

#include "webview2support.h"
#include "webview2view.h"

#include <QHash>
#include <QJsonObject>
#include <QTimer>
#include <QUrl>

#include <optional>
#include <vector>

class MobileWebViewBackendPrivate;

/// The files a view downloads. A file waits for the host to say where it goes.
class WebView2Downloads
{
public:
    WebView2Downloads(MobileWebViewBackendPrivate *backend, ICoreWebView2_27 *web, const ViewGuard &guard);

    /// Lets a file that the page offered go to the path; false when there is none.
    bool accept(quint64 id, const QString &path);

    /// Downloads an address that the host names, as a page of the profile would.
    void fetch(quint64 id, const QUrl &url, const QString &path,
               const WebView2Profile &profile, const QString &userAgent);

    void cancel(quint64 id);
    void pause(quint64 id);
    void resume(quint64 id);

    /// Those that have a path.
    QList<quint64> accepted() const;

private:
    struct Transfer;

    void offer(const std::shared_ptr<Transfer> &transfer);
    void load(quint64 id, const QUrl &url);
    void answerAsFile(quint64 id, const QJsonObject &response);
    std::optional<quint64> brokenTransfer(ICoreWebView2DownloadOperation *next) const;
    void start(quint64 id, ICoreWebView2DownloadStartingEventArgs *args);
    void setPath(quint64 id, ICoreWebView2DownloadStartingEventArgs *args);
    void follow(quint64 id, ICoreWebView2DownloadOperation *operation);
    void reportProgress(quint64 id);
    void onStateChanged(quint64 id);
    void endForgotten();
    void finish(quint64 id, const QString &error);
    std::shared_ptr<Transfer> take(quint64 id);

    MobileWebViewBackendPrivate *m_backend;
    ViewGuard m_guard;
    QHash<quint64, std::shared_ptr<Transfer>> m_transfers;
    QTimer m_look; // runs while there are any
    // Broken ones. Without them WebView2 is silent about those that go on.
    std::vector<Microsoft::WRL::ComPtr<ICoreWebView2DownloadOperation>> m_replaced;
};
