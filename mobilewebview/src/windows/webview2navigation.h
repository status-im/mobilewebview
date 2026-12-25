#pragma once

#include "webview2support.h"

#include <QJsonObject>
#include <QList>
#include <QUrl>

#include <optional>

class MobileWebViewBackendPrivate;
class WebView2Bridge;
class WebView2Content;
class WebView2DevTools;

/// Follows the loads and the history of a view and reports them to the backend.
class WebView2Navigation
{
public:
    WebView2Navigation(MobileWebViewBackendPrivate *backend, ICoreWebView2_27 *web,
                       WebView2DevTools *devTools, WebView2Bridge *bridge,
                       WebView2Content *content, const ViewGuard &guard);

    /// The host starts a load: nothing more is reported about the ones before.
    void beginLoad();
    /// It led nowhere: the page on show stays.
    void failLoad();

    void goBackOrForward(int offset);
    void reload(bool pastCache);
    void clearHistory();
    void rendererGone();

private:
    using Steps = QList<std::function<void()>>;

    void onStarting(ICoreWebView2NavigationStartingEventArgs *args);
    void onSourceChanged(ICoreWebView2SourceChangedEventArgs *args);
    void onContentLoading(ICoreWebView2ContentLoadingEventArgs *args);
    void onCompleted(ICoreWebView2NavigationCompletedEventArgs *args);
    void showDocument();
    void readAddress();
    void reportAddress();
    void report(const Steps &steps);
    void refreshHistoryLater();
    void refreshHistory(std::optional<UINT64> ended = {});
    Steps historySteps(const QJsonObject &history);
    Steps endSteps();
    void findIcon();

    MobileWebViewBackendPrivate *m_backend;
    Microsoft::WRL::ComPtr<ICoreWebView2_27> m_web;
    WebView2DevTools *m_devTools;
    WebView2Bridge *m_bridge;
    WebView2Content *m_content;
    ViewGuard m_guard;
    int m_load = 0;
    UINT64 m_navigation = 0; // the one whose events are reported
    QString m_address; // where the last one leads
    UINT64 m_document = 0; // the one that led to the page on show
    QUrl m_documentUrl;
    bool m_documentLoads = false;
    bool m_documentLoaded = false;
    bool m_refreshQueued = false;
    bool m_rendererGone = false;
};
