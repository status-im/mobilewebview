#pragma once

#include <QObject>
#include <QJsonObject>
#include <QList>
#include <QPointer>
#include <QVariant>

class MobileWebViewBackend;
class QHttpServer;
class QImage;
class QQuickWindow;
class TestSite;
class ViewJournal;

/// Localhost HTTP control plane for agent / MCP automation of the test harness.
///
/// Endpoints:
///   GET  /health
///   GET  /state
///   POST /rpc   body: { "method": "...", "params": { ... } }
///
/// Bind: 127.0.0.1, port from MWV_AGENT_PORT (default 17321). Set MWV_AGENT_PORT=0 to disable.
class AgentControl : public QObject
{
    Q_OBJECT

public:
    AgentControl(TestSite &site, const ViewJournal &journal, QObject *parent = nullptr);
    ~AgentControl() override;

    void setRootWindow(QObject *root);
    bool start();
    quint16 port() const { return m_port; }

private:
    QJsonObject handleRpc(const QString &method, const QJsonObject &params);
    QJsonObject jsonOk(const QJsonObject &result = {}) const;
    QJsonObject jsonErr(const QString &message) const;

    QVariant callQml(const char *method,
                     const QVariant &a1 = {},
                     const QVariant &a2 = {},
                     const QVariant &a3 = {}) const;
    QObject *webViewObject() const;
    QQuickWindow *quickWindow() const;

    /// The visible Web Views: a screen may have several.
    QList<QPointer<MobileWebViewBackend>> pages() const;
    /// wait_loaded waits for the end of the load that a command has started.
    void expectLoad(MobileWebViewBackend *view);
    /// Native pages are not a part of the Qt scene: draws their snapshots into its picture.
    void paintPages(QImage *image) const;

    QJsonObject rpcListScreens();
    QJsonObject rpcOpenScreen(const QJsonObject &params);
    QJsonObject rpcGoHome();
    QJsonObject rpcPressBack();
    QJsonObject rpcState();
    QJsonObject rpcCapabilities();
    QJsonObject rpcEvents(const QJsonObject &params);
    QJsonObject rpcSiteRequests(const QJsonObject &params);
    QJsonObject rpcSiteSlow(const QJsonObject &params);
    QJsonObject rpcFindItem(const QJsonObject &params);
    QJsonObject rpcSetWindow(const QJsonObject &params);
    QJsonObject rpcQuit();
    QJsonObject rpcNavigate(const QJsonObject &params);
    QJsonObject rpcLoadHtml(const QJsonObject &params);
    QJsonObject rpcGoBack();
    QJsonObject rpcGoForward();
    QJsonObject rpcReload(const QJsonObject &params);
    QJsonObject rpcStop();
    QJsonObject rpcEvalJs(const QJsonObject &params);
    QJsonObject rpcFindText(const QJsonObject &params);
    QJsonObject rpcStopFind();
    QJsonObject rpcSetZoom(const QJsonObject &params);
    QJsonObject rpcInvoke(const QJsonObject &params);
    QJsonObject rpcSetProp(const QJsonObject &params);
    QJsonObject rpcWaitLoaded(const QJsonObject &params);
    QJsonObject rpcScreenshot(const QJsonObject &params);

    TestSite &m_site;
    const ViewJournal &m_journal;
    QHttpServer *m_server = nullptr;
    QObject *m_root = nullptr;
    quint16 m_port = 0;
    QPointer<MobileWebViewBackend> m_loadingView;
    bool m_loadEnded = false;
    QMetaObject::Connection m_loadWatch;
};
