#pragma once

#include <QtTest/QtTest>

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QPointer>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

#include <functional>

#include "MobileWebView/mobilewebviewbackend.h"
#include "MobileWebView/mobilewebviewcapabilities.h"

/// Base of the tests that drive a live engine. They are the same on every
/// platform, but for those named after one. Without an engine they are skipped,
/// or fail where MOBILEWEBVIEW_ENGINE_REQUIRED=1 says that there is one. What
/// the engine of this platform should do and does not is listed in
/// engine_skips.txt with the reason.
class EngineTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
};

/// A site for one test on a free local port: answers a path with the page set
/// for it and keeps the requests.
class PageServer : public QTcpServer
{
    Q_OBJECT

public:
    explicit PageServer(QObject *parent = nullptr);

    void setPage(const QByteArray &path, const QByteArray &body,
                 const QByteArray &headers = QByteArray(), const QByteArray &status = "200 OK");
    /// Requests for the path wait until setPage() gives it a page.
    void hold(const QByteArray &path) { m_held.insert(path, {}); }
    QUrl url(const QByteArray &path, const QString &host = QStringLiteral("127.0.0.1")) const;

    int requestCount(const QByteArray &path) const { return m_requests.value(path).size(); }
    /// A header of the newest request for the path; empty when it had none.
    QByteArray lastHeader(const QByteArray &path, const QByteArray &name) const;

private:
    void serve();
    void answer(QTcpSocket *socket, const QByteArray &path);

    QHash<QByteArray, QByteArray> m_responses;
    QHash<QByteArray, QList<QPointer<QTcpSocket>>> m_held;
    QHash<QByteArray, QList<QByteArray>> m_requests;
};

namespace EngineTesting {

// The first view on a machine can take 20 s and more.
constexpr int kTimeoutMs = 60000;

/// Shows the view in a window, which is where it gets its native view.
void attachToWindow(MobileWebViewBackend &backend, QQuickWindow &window);

/// Starts a load in a view that is not loading and waits for its end; false when it failed.
bool load(MobileWebViewBackend &backend, const std::function<void()> &start);
bool loadUrl(MobileWebViewBackend &backend, const QUrl &url);
bool loadHtml(MobileWebViewBackend &backend, const QString &body, const QUrl &baseUrl);

/// Waits for a view that is already loading.
bool waitForLoaded(MobileWebViewBackend &backend);

/// The script's result as text; empty when it failed or gave nothing.
QString runJs(MobileWebViewBackend &backend, const QString &script);

} // namespace EngineTesting
