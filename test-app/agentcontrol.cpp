#include "agentcontrol.h"

#include "MobileWebView/mobilewebviewbackend.h"
#include "MobileWebView/mobilewebviewcapabilities.h"
#include "openedfileintake.h"
#include "testsite.h"
#include "viewjournal.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QDir>
#include <QEventLoop>
#include <QHostAddress>
#include <QImage>
#include <QHttpServer>
#include <QHttpServerRequest>
#include <QHttpServerResponse>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMetaObject>
#include <QMetaProperty>
#include <QPainter>
#include <QPointer>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickWindow>
#include <QTcpServer>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <functional>

namespace {

quint16 portFromEnv()
{
    const QByteArray raw = qgetenv("MWV_AGENT_PORT");
    if (raw.isEmpty())
        return 17321;
    bool ok = false;
    const int value = raw.toInt(&ok);
    if (!ok || value < 0 || value > 65535)
        return 17321;
    return static_cast<quint16>(value);
}

QHttpServerResponse jsonResponse(const QJsonObject &obj, int status = 200)
{
    return QHttpServerResponse(obj, static_cast<QHttpServerResponse::StatusCode>(status));
}

/// Lets the app run until it is so; false when the time is up or the app quits.
bool waitUntil(int timeoutMs, const std::function<bool()> &isSo)
{
    const QDeadlineTimer deadline(timeoutMs);
    while (!isSo()) {
        if (deadline.hasExpired())
            return false;
        QEventLoop loop;
        QTimer::singleShot(10, &loop, &QEventLoop::quit);
        if (loop.exec() < 0)
            return false;
    }
    return true;
}

/// The properties that this type declares itself.
QJsonObject propertiesOf(const QObject &object, const QMetaObject &type)
{
    QJsonObject values;
    for (int i = type.propertyOffset(); i < type.propertyCount(); ++i) {
        const QMetaProperty property = type.property(i);
        values.insert(QLatin1String(property.name()), QJsonValue::fromVariant(property.read(&object)));
    }
    return values;
}

/// Where the item is on the screen, in logical pixels.
QJsonObject placeOf(const QQuickItem *item)
{
    const QPointF corner = item->mapToGlobal(QPointF());
    return {
        {QStringLiteral("x"), corner.x()},
        {QStringLiteral("y"), corner.y()},
        {QStringLiteral("width"), item->width()},
        {QStringLiteral("height"), item->height()},
    };
}

/// The first visible item for which it is so, the inner ones before the outer.
QQuickItem *findItem(QQuickItem *parent, const std::function<bool(QQuickItem *)> &isIt)
{
    if (!parent->isVisible())
        return nullptr;
    const QList<QQuickItem *> children = parent->childItems();
    for (QQuickItem *child : children) {
        if (QQuickItem *found = findItem(child, isIt))
            return found;
    }
    return isIt(parent) ? parent : nullptr;
}

} // namespace

AgentControl::AgentControl(TestSite &site, const ViewJournal &journal, QObject *parent)
    : QObject(parent)
    , m_site(site)
    , m_journal(journal)
    , m_server(new QHttpServer(this))
{
}

AgentControl::~AgentControl() = default;

void AgentControl::setRootWindow(QObject *root)
{
    m_root = root;
}

bool AgentControl::start()
{
    m_port = portFromEnv();
    if (m_port == 0) {
        qInfo("AgentControl: disabled (MWV_AGENT_PORT=0)");
        return false;
    }

    m_server->route(QStringLiteral("/health"), QHttpServerRequest::Method::Get,
                    [this]() {
                        return jsonResponse(QJsonObject{
                            {QStringLiteral("ok"), true},
                            {QStringLiteral("service"), QStringLiteral("mobilewebview-test-app")},
                            {QStringLiteral("port"), static_cast<int>(m_port)},
                            {QStringLiteral("platform"), OpenedFileIntake::platform()},
                            {QStringLiteral("pid"), QCoreApplication::applicationPid()},
                        });
                    });

    m_server->route(QStringLiteral("/state"), QHttpServerRequest::Method::Get,
                    [this]() {
                        return jsonResponse(rpcState());
                    });

    m_server->route(QStringLiteral("/rpc"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) {
                        const QJsonDocument doc = QJsonDocument::fromJson(request.body());
                        if (!doc.isObject())
                            return jsonResponse(jsonErr(QStringLiteral("body must be a JSON object")), 400);

                        const QJsonObject body = doc.object();
                        const QString method = body.value(QStringLiteral("method")).toString();
                        if (method.isEmpty())
                            return jsonResponse(jsonErr(QStringLiteral("missing method")), 400);

                        const QJsonObject params = body.value(QStringLiteral("params")).toObject();
                        return jsonResponse(handleRpc(method, params));
                    });

    auto *tcp = new QTcpServer(m_server);
    if (!tcp->listen(QHostAddress::LocalHost, m_port)) {
        qWarning("AgentControl: failed to bind 127.0.0.1:%u — %s",
                 m_port, qPrintable(tcp->errorString()));
        delete tcp;
        m_port = 0;
        return false;
    }
    if (!m_server->bind(tcp)) {
        qWarning("AgentControl: QHttpServer::bind failed on port %u", m_port);
        m_port = 0;
        return false;
    }

    qInfo("AgentControl: listening on http://127.0.0.1:%u", m_port);
    return true;
}

QJsonObject AgentControl::jsonOk(const QJsonObject &result) const
{
    QJsonObject out{{QStringLiteral("ok"), true}};
    if (!result.isEmpty())
        out.insert(QStringLiteral("result"), result);
    return out;
}

QJsonObject AgentControl::jsonErr(const QString &message) const
{
    return QJsonObject{
        {QStringLiteral("ok"), false},
        {QStringLiteral("error"), message},
    };
}

QVariant AgentControl::callQml(const char *method,
                               const QVariant &a1,
                               const QVariant &a2,
                               const QVariant &a3) const
{
    if (!m_root)
        return {};

    QVariant result;
    bool invoked = false;
    if (!a1.isValid()) {
        invoked = QMetaObject::invokeMethod(m_root, method, Qt::DirectConnection,
                                            Q_RETURN_ARG(QVariant, result));
    } else if (!a2.isValid()) {
        invoked = QMetaObject::invokeMethod(m_root, method, Qt::DirectConnection,
                                            Q_RETURN_ARG(QVariant, result),
                                            Q_ARG(QVariant, a1));
    } else if (!a3.isValid()) {
        invoked = QMetaObject::invokeMethod(m_root, method, Qt::DirectConnection,
                                            Q_RETURN_ARG(QVariant, result),
                                            Q_ARG(QVariant, a1),
                                            Q_ARG(QVariant, a2));
    } else {
        invoked = QMetaObject::invokeMethod(m_root, method, Qt::DirectConnection,
                                            Q_RETURN_ARG(QVariant, result),
                                            Q_ARG(QVariant, a1),
                                            Q_ARG(QVariant, a2),
                                            Q_ARG(QVariant, a3));
    }
    if (!invoked)
        return QVariant();
    return result;
}

QObject *AgentControl::webViewObject() const
{
    const QVariant v = callQml("agentWebView");
    return qvariant_cast<QObject *>(v);
}

QQuickWindow *AgentControl::quickWindow() const
{
    return qobject_cast<QQuickWindow *>(m_root);
}

QJsonObject AgentControl::handleRpc(const QString &method, const QJsonObject &params)
{
    if (!m_root)
        return jsonErr(QStringLiteral("root window not ready"));

    // A command that may start a load says so, as navigate always does.
    if (params.value(QStringLiteral("load")).toBool()) {
        if (auto *wv = qobject_cast<MobileWebViewBackend *>(webViewObject()))
            expectLoad(wv);
    }

    if (method == QLatin1String("list_screens"))
        return rpcListScreens();
    if (method == QLatin1String("open_screen"))
        return rpcOpenScreen(params);
    if (method == QLatin1String("go_home"))
        return rpcGoHome();
    if (method == QLatin1String("press_back"))
        return rpcPressBack();
    if (method == QLatin1String("state"))
        return rpcState();
    if (method == QLatin1String("capabilities"))
        return rpcCapabilities();
    if (method == QLatin1String("events"))
        return rpcEvents(params);
    if (method == QLatin1String("site_requests"))
        return rpcSiteRequests(params);
    if (method == QLatin1String("site_slow"))
        return rpcSiteSlow(params);
    if (method == QLatin1String("find_item"))
        return rpcFindItem(params);
    if (method == QLatin1String("set_window"))
        return rpcSetWindow(params);
    if (method == QLatin1String("quit"))
        return rpcQuit();
    if (method == QLatin1String("navigate"))
        return rpcNavigate(params);
    if (method == QLatin1String("load_html"))
        return rpcLoadHtml(params);
    if (method == QLatin1String("go_back"))
        return rpcGoBack();
    if (method == QLatin1String("go_forward"))
        return rpcGoForward();
    if (method == QLatin1String("reload"))
        return rpcReload(params);
    if (method == QLatin1String("stop"))
        return rpcStop();
    if (method == QLatin1String("eval_js"))
        return rpcEvalJs(params);
    if (method == QLatin1String("find_text"))
        return rpcFindText(params);
    if (method == QLatin1String("stop_find"))
        return rpcStopFind();
    if (method == QLatin1String("set_zoom"))
        return rpcSetZoom(params);
    if (method == QLatin1String("invoke"))
        return rpcInvoke(params);
    if (method == QLatin1String("set_prop"))
        return rpcSetProp(params);
    if (method == QLatin1String("wait_loaded"))
        return rpcWaitLoaded(params);
    if (method == QLatin1String("screenshot"))
        return rpcScreenshot(params);

    return jsonErr(QStringLiteral("unknown method: ") + method);
}

QJsonObject AgentControl::rpcListScreens()
{
    const QVariant v = callQml("agentListScreens");
    const QJsonArray arr = QJsonArray::fromVariantList(v.toList());
    return jsonOk({{QStringLiteral("screens"), arr}});
}

QJsonObject AgentControl::rpcOpenScreen(const QJsonObject &params)
{
    const QString id = params.value(QStringLiteral("id")).toString();
    if (id.isEmpty())
        return jsonErr(QStringLiteral("params.id required"));
    const QVariant v = callQml("agentOpenScreen", id);
    const QVariantMap map = v.toMap();
    if (!map.value(QStringLiteral("ok")).toBool())
        return jsonErr(map.value(QStringLiteral("error")).toString());
    return jsonOk(QJsonObject::fromVariantMap(map));
}

QJsonObject AgentControl::rpcGoHome()
{
    callQml("agentGoHome");
    return jsonOk();
}

QJsonObject AgentControl::rpcPressBack()
{
    const QVariant v = callQml("agentPressBack");
    const QVariantMap map = v.toMap();
    if (!map.value(QStringLiteral("ok"), true).toBool())
        return jsonErr(map.value(QStringLiteral("error")).toString());
    return jsonOk(QJsonObject::fromVariantMap(map));
}

QJsonObject AgentControl::rpcState()
{
    QJsonObject state = QJsonObject::fromVariantMap(callQml("agentState").toMap());
    state.insert(QStringLiteral("site"), QJsonObject{
        {QStringLiteral("url"), m_site.url()},
        {QStringLiteral("otherUrl"), m_site.otherUrl()},
        {QStringLiteral("transfers"), m_site.transfers()},
    });
    if (const QQuickWindow *window = quickWindow()) {
        QJsonObject place = placeOf(window->contentItem());
        place.insert(QStringLiteral("scale"), window->effectiveDevicePixelRatio());
        state.insert(QStringLiteral("window"), place);
    }
    if (const auto *wv = qobject_cast<MobileWebViewBackend *>(webViewObject())) {
        QJsonObject view = propertiesOf(*wv, MobileWebViewBackend::staticMetaObject);
        view.insert(QStringLiteral("place"), placeOf(wv));
        state.insert(QStringLiteral("webView"), view);
    } else {
        state.insert(QStringLiteral("webView"), QJsonValue::Null);
    }
    return jsonOk(state);
}

QJsonObject AgentControl::rpcCapabilities()
{
    return jsonOk(propertiesOf(MobileWebViewCapabilities(), MobileWebViewCapabilities::staticMetaObject));
}

QJsonObject AgentControl::rpcEvents(const QJsonObject &params)
{
    const QStringList lines = m_journal.lines();
    return jsonOk({
        {QStringLiteral("events"), QJsonArray::fromStringList(lines.mid(params.value(QStringLiteral("from")).toInt()))},
        {QStringLiteral("next"), lines.size()},
    });
}

QJsonObject AgentControl::rpcSiteRequests(const QJsonObject &params)
{
    const QString path = params.value(QStringLiteral("path")).toString();
    QJsonArray requests;
    const QJsonArray all = m_site.requests();
    for (const QJsonValue &request : all) {
        if (path.isEmpty() || request[QStringLiteral("path")].toString() == path)
            requests.append(request);
    }
    return jsonOk({{QStringLiteral("requests"), requests}});
}

QJsonObject AgentControl::rpcSiteSlow(const QJsonObject &params)
{
    m_site.setSlow(params.value(QStringLiteral("on")).toBool());
    return jsonOk();
}

QJsonObject AgentControl::rpcFindItem(const QJsonObject &params)
{
    const QString text = params.value(QStringLiteral("text")).toString();
    const QQuickWindow *window = quickWindow();
    if (text.isEmpty() || !window)
        return jsonErr(QStringLiteral("params.text required"));
    const QQuickItem *found = findItem(window->contentItem(), [&text](const QQuickItem *item) {
        for (const char *name : {"label", "title", "text", "placeholderText", "objectName"}) {
            if (item->property(name).toString() == text)
                return true;
        }
        return false;
    });
    if (!found)
        return jsonErr(QStringLiteral("no visible item is called: ") + text);
    return jsonOk(placeOf(found));
}

QJsonObject AgentControl::rpcSetWindow(const QJsonObject &params)
{
    QQuickWindow *window = quickWindow();
    if (!window)
        return jsonErr(QStringLiteral("no QQuickWindow"));
    window->resize(params.value(QStringLiteral("width")).toInt(window->width()),
                   params.value(QStringLiteral("height")).toInt(window->height()));
    return jsonOk();
}

QJsonObject AgentControl::rpcQuit()
{
    // Not before the answer is on its way.
    QTimer::singleShot(100, qApp, &QCoreApplication::quit);
    return jsonOk();
}

QJsonObject AgentControl::rpcNavigate(const QJsonObject &params)
{
    const QString url = params.value(QStringLiteral("url")).toString();
    if (url.isEmpty())
        return jsonErr(QStringLiteral("params.url required"));
    auto *wv = qobject_cast<MobileWebViewBackend *>(webViewObject());
    if (!wv)
        return jsonErr(QStringLiteral("no webView on current screen"));
    const QUrl target(url);
    // A part of the page on show is no load.
    if (!target.hasFragment() || !target.matches(wv->url(), QUrl::RemoveFragment))
        expectLoad(wv);
    wv->loadUrl(target);
    return jsonOk({{QStringLiteral("url"), url}});
}

QJsonObject AgentControl::rpcLoadHtml(const QJsonObject &params)
{
    const QString html = params.value(QStringLiteral("html")).toString();
    if (html.isEmpty())
        return jsonErr(QStringLiteral("params.html required"));
    const QString base = params.value(QStringLiteral("baseUrl")).toString(QStringLiteral("about:blank"));
    auto *wv = qobject_cast<MobileWebViewBackend *>(webViewObject());
    if (!wv)
        return jsonErr(QStringLiteral("no webView on current screen"));
    expectLoad(wv);
    wv->loadHtml(html, QUrl(base));
    return jsonOk();
}

QJsonObject AgentControl::rpcGoBack()
{
    auto *wv = qobject_cast<MobileWebViewBackend *>(webViewObject());
    if (!wv)
        return jsonErr(QStringLiteral("no webView on current screen"));
    if (!wv->canGoBack())
        return jsonErr(QStringLiteral("no page to go back to"));
    expectLoad(wv);
    wv->goBack();
    return jsonOk();
}

QJsonObject AgentControl::rpcGoForward()
{
    auto *wv = qobject_cast<MobileWebViewBackend *>(webViewObject());
    if (!wv)
        return jsonErr(QStringLiteral("no webView on current screen"));
    if (!wv->canGoForward())
        return jsonErr(QStringLiteral("no page to go forward to"));
    expectLoad(wv);
    wv->goForward();
    return jsonOk();
}

QJsonObject AgentControl::rpcReload(const QJsonObject &params)
{
    auto *wv = qobject_cast<MobileWebViewBackend *>(webViewObject());
    if (!wv)
        return jsonErr(QStringLiteral("no webView on current screen"));
    expectLoad(wv);
    if (params.value(QStringLiteral("bypassCache")).toBool())
        wv->reloadAndBypassCache();
    else
        wv->reload();
    return jsonOk();
}

QJsonObject AgentControl::rpcStop()
{
    auto *wv = qobject_cast<MobileWebViewBackend *>(webViewObject());
    if (!wv)
        return jsonErr(QStringLiteral("no webView on current screen"));
    wv->stop();
    return jsonOk();
}

QJsonObject AgentControl::rpcEvalJs(const QJsonObject &params)
{
    const QString script = params.value(QStringLiteral("script")).toString();
    if (script.isEmpty())
        return jsonErr(QStringLiteral("params.script required"));
    const int timeoutMs = params.value(QStringLiteral("timeoutMs")).toInt(10000);

    auto *wv = qobject_cast<MobileWebViewBackend *>(webViewObject());
    if (!wv)
        return jsonErr(QStringLiteral("no webView on current screen"));

    QEventLoop loop;
    QVariant result;
    QString error;
    bool got = false;

    const auto conn = QObject::connect(
        wv, &MobileWebViewBackend::javaScriptResult,
        &loop, [&](const QVariant &r, const QString &e) {
            result = r;
            error = e;
            got = true;
            loop.quit();
        });

    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    timer.start(timeoutMs);

    wv->runJavaScript(script);
    loop.exec();
    QObject::disconnect(conn);

    if (!got)
        return jsonErr(QStringLiteral("eval_js timed out after %1 ms").arg(timeoutMs));
    if (!error.isEmpty())
        return jsonErr(error);

    return jsonOk({{QStringLiteral("value"), QJsonValue::fromVariant(result)}});
}

QJsonObject AgentControl::rpcFindText(const QJsonObject &params)
{
    const QString text = params.value(QStringLiteral("text")).toString();
    if (text.isEmpty())
        return jsonErr(QStringLiteral("params.text required"));
    const int flags = params.value(QStringLiteral("flags")).toInt(0);
    const int timeoutMs = params.value(QStringLiteral("timeoutMs")).toInt(5000);

    auto *wv = qobject_cast<MobileWebViewBackend *>(webViewObject());
    if (!wv)
        return jsonErr(QStringLiteral("no webView on current screen"));

    QEventLoop loop;
    int active = -1;
    int count = 0;
    bool got = false;
    const auto conn = QObject::connect(
        wv, &MobileWebViewBackend::findTextResult,
        &loop, [&](int a, int c) {
            active = a;
            count = c;
            got = true;
            loop.quit();
        });

    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    timer.start(timeoutMs);

    wv->findText(text, flags);
    loop.exec();
    QObject::disconnect(conn);

    if (!got)
        return jsonErr(QStringLiteral("find_text timed out"));

    return jsonOk({
        {QStringLiteral("activeMatchIndex"), active},
        {QStringLiteral("matchCount"), count},
    });
}

QJsonObject AgentControl::rpcStopFind()
{
    auto *wv = qobject_cast<MobileWebViewBackend *>(webViewObject());
    if (!wv)
        return jsonErr(QStringLiteral("no webView on current screen"));
    wv->stopFind();
    return jsonOk();
}

QJsonObject AgentControl::rpcSetZoom(const QJsonObject &params)
{
    if (!params.contains(QStringLiteral("factor")))
        return jsonErr(QStringLiteral("params.factor required"));
    const qreal factor = params.value(QStringLiteral("factor")).toDouble();
    auto *wv = qobject_cast<MobileWebViewBackend *>(webViewObject());
    if (!wv)
        return jsonErr(QStringLiteral("no webView on current screen"));
    wv->setZoomFactor(factor);
    return jsonOk({{QStringLiteral("factor"), wv->zoomFactor()}});
}

QJsonObject AgentControl::rpcInvoke(const QJsonObject &params)
{
    const QString action = params.value(QStringLiteral("action")).toString();
    if (action.isEmpty())
        return jsonErr(QStringLiteral("params.action required"));
    const QVariant v = callQml("agentInvoke", action);
    const QVariantMap map = v.toMap();
    if (!map.value(QStringLiteral("ok")).toBool())
        return jsonErr(map.value(QStringLiteral("error")).toString());
    return jsonOk(QJsonObject::fromVariantMap(map));
}

QJsonObject AgentControl::rpcSetProp(const QJsonObject &params)
{
    const QString name = params.value(QStringLiteral("name")).toString();
    if (name.isEmpty())
        return jsonErr(QStringLiteral("params.name required"));
    if (!params.contains(QStringLiteral("value")))
        return jsonErr(QStringLiteral("params.value required"));
    const QVariant value = params.value(QStringLiteral("value")).toVariant();
    const QVariant v = callQml("agentSetProp", name, value);
    const QVariantMap map = v.toMap();
    if (!map.value(QStringLiteral("ok")).toBool())
        return jsonErr(map.value(QStringLiteral("error")).toString());
    return jsonOk(QJsonObject::fromVariantMap(map));
}

QList<QPointer<MobileWebViewBackend>> AgentControl::pages() const
{
    QList<QPointer<MobileWebViewBackend>> views;
    findItem(quickWindow()->contentItem(), [&views](QQuickItem *item) {
        if (auto *view = qobject_cast<MobileWebViewBackend *>(item))
            views.append(view);
        return false;
    });
    return views;
}

void AgentControl::expectLoad(MobileWebViewBackend *view)
{
    QObject::disconnect(m_loadWatch);
    m_loadingView = view;
    m_loadEnded = false;
    m_loadWatch = connect(view, &MobileWebViewBackend::loadingChanged, this, [this, view]() {
        m_loadEnded = m_loadEnded || !view->loading();
    });
}

QJsonObject AgentControl::rpcWaitLoaded(const QJsonObject &params)
{
    const int timeoutMs = params.value(QStringLiteral("timeoutMs")).toInt(15000);
    const QPointer<MobileWebViewBackend> wv = qobject_cast<MobileWebViewBackend *>(webViewObject());
    if (!wv)
        return jsonErr(QStringLiteral("no webView on current screen"));

    const bool inTime = waitUntil(timeoutMs, [&]() {
        if (!wv)
            return true;
        if (wv->loading() || !(m_loadingView == wv ? m_loadEnded : wv->loaded()))
            return false;
        const auto views = pages();
        return std::all_of(views.cbegin(), views.cend(), [&wv](const MobileWebViewBackend *view) {
            return view == wv || (view->loaded() && !view->loading());
        });
    });
    if (!wv)
        return jsonErr(QStringLiteral("the webView has gone"));
    if (!inTime)
        return jsonErr(QStringLiteral("wait_loaded timed out at ") + wv->url().toString());
    if (!wv->loaded())
        return jsonErr(QStringLiteral("the page did not load: ") + wv->url().toString());
    return jsonOk({
        {QStringLiteral("url"), wv->url().toString()},
        {QStringLiteral("title"), wv->title()},
    });
}

void AgentControl::paintPages(QImage *image) const
{
    QPainter painter(image);
    const auto views = pages();
    for (const QPointer<MobileWebViewBackend> &view : views) {
        if (!view || view->freeze())
            continue;
        bool ready = false;
        QUrl url;
        const auto connection = connect(view, &MobileWebViewBackend::snapshotReady, this, [&](const QUrl &imageUrl) {
            ready = true;
            url = imageUrl;
        });
        view->requestSnapshot();
        waitUntil(3000, [&]() { return ready || !view; });
        QObject::disconnect(connection);
        // The library registers the provider with its first view.
        auto *snapshots = static_cast<QQuickImageProvider *>(
            qmlEngine(m_root)->imageProvider(QStringLiteral("mobilewebview-snapshot")));
        if (!view || url.isEmpty() || !snapshots)
            continue;
        QSize size;
        painter.drawImage(view->mapRectToScene(view->boundingRect()),
                          snapshots->requestImage(url.path().mid(1), &size, QSize()));
    }
}

QJsonObject AgentControl::rpcScreenshot(const QJsonObject &params)
{
    auto *window = quickWindow();
    if (!window)
        return jsonErr(QStringLiteral("no QQuickWindow"));

    QString path = params.value(QStringLiteral("path")).toString();
    if (path.isEmpty()) {
        path = QDir::temp().filePath(
            QStringLiteral("mwv-test-app-%1.png")
                .arg(QDateTime::currentMSecsSinceEpoch()));
    }

    QImage image = window->grabWindow();
    if (image.isNull())
        return jsonErr(QStringLiteral("grabWindow returned null"));
    paintPages(&image);
    if (!image.save(path))
        return jsonErr(QStringLiteral("failed to save screenshot to ") + path);

    return jsonOk({
        {QStringLiteral("path"), path},
        {QStringLiteral("width"), image.width()},
        {QStringLiteral("height"), image.height()},
    });
}
