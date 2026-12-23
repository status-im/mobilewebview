#include "webview2bridge.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QtNumeric>

using Microsoft::WRL::Callback;

namespace {

const QString kWorld = QStringLiteral("MobileWebViewBridge");

// WebView2 runs a script in every frame.
QString sourceOf(const PageScript &script)
{
    return script.mainFrameOnly
        ? QStringLiteral("if (window === window.top) {\n%1\n}").arg(script.source)
        : script.source;
}

QVariant numberOf(const QString &name)
{
    if (name == QLatin1String("NaN"))
        return qQNaN();
    if (name == QLatin1String("Infinity"))
        return qInf();
    if (name == QLatin1String("-Infinity"))
        return -qInf();
    if (name == QLatin1String("-0"))
        return -0.0;
    return name; // a BigInt
}

// A result as the other engines give it: every number as a double, objects as
// JSON text.
QVariant valueOfResult(const QJsonObject &result)
{
    const QString number = result.value(QLatin1String("unserializableValue")).toString();
    if (!number.isEmpty())
        return numberOf(number);
    const QJsonValue value = result.value(QLatin1String("value"));
    if (value.isDouble())
        return value.toDouble();
    if (value.isObject())
        return QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
    if (value.isArray())
        return QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
    return value.isNull() || value.isUndefined() ? QVariant() : value.toVariant();
}

QString errorOf(HRESULT code, const QJsonObject &reply)
{
    const QJsonObject thrown = reply.value(QLatin1String("exceptionDetails")).toObject();
    if (!thrown.isEmpty()) {
        const QJsonObject exception = thrown.value(QLatin1String("exception")).toObject();
        QString text = exception.value(QLatin1String("description")).toString();
        if (text.isEmpty())
            text = exception.value(QLatin1String("value")).toVariant().toString();
        return text.isEmpty() ? thrown.value(QLatin1String("text")).toString() : text;
    }
    if (reply.value(QLatin1String("result")).toObject().value(QLatin1String("type")) == QLatin1String("function"))
        return QStringLiteral("The script gives a function, which cannot leave the page");
    if (SUCCEEDED(code))
        return {};
    const QString message = reply.value(QLatin1String("message")).toString();
    return message.isEmpty() ? QStringLiteral("The page is gone (%1)").arg(errorText(code)) : message;
}

} // namespace

WebView2Bridge::WebView2Bridge(ICoreWebView2 *web, WebView2DevTools *devTools, const ViewGuard &guard)
    : m_web(web)
    , m_devTools(devTools)
    , m_guard(guard)
{
    m_devTools->call("Page.enable");
    // Calls made while a renderer gets its first binding are lost.
    connectDocument();
    m_devTools->listen("Runtime.bindingCalled", [this, guard](const QJsonObject &event) {
        guard.post([handler = onMessage, message = event.value(QLatin1String("payload")).toString()]() {
            if (handler)
                handler(message);
        });
    });
}

void WebView2Bridge::connectDocument()
{
    m_rendererGone = false;
    // The page cannot see this function: it is only in worlds of that name.
    m_devTools->call("Runtime.addBinding",
                     {{QStringLiteral("name"), QStringLiteral("qtbridge")},
                      {QStringLiteral("executionContextName"), kWorld}});
}

void WebView2Bridge::rendererGone()
{
    m_rendererGone = true;
    m_devTools->failPending();
}

void WebView2Bridge::remove(const Installed &script)
{
    if (script.bridgeWorld)
        m_devTools->call("Page.removeScriptToEvaluateOnNewDocument", {{QStringLiteral("identifier"), script.id}});
    else
        m_web->RemoveScriptToExecuteOnDocumentCreated(wide(script.id));
}

void WebView2Bridge::install(const QList<PageScript> &scripts, std::function<void()> installed)
{
    for (const Installed &script : std::exchange(m_installed, {}))
        remove(script);
    const int installation = ++m_installation;
    const auto end = atEnd([this, guard = m_guard, installation, installed = std::move(installed)]() {
        guard.post([this, installation, installed]() {
            if (installation == m_installation)
                installed();
        });
    });
    const auto keep = [this, guard = m_guard, installation, end](const Installed &script) {
        if (!guard.alive() || script.id.isEmpty())
            return;
        const QString variant = qEnvironmentVariable("MWV_VARIANT");
        if (variant == QLatin1String("sweep") || installation == m_installation)
            m_installed.append(script);
        else if (variant != QLatin1String("leave"))
            remove(script); // others are there meanwhile
        if (variant == QLatin1String("sweep") && installation != m_installation) {
            for (const Installed &each : std::exchange(m_installed, {}))
                remove(each);
        }
    };

    for (const PageScript &script : scripts) {
        const QString source = sourceOf(script);
        if (script.bridgeWorld) {
            m_devTools->call("Page.addScriptToEvaluateOnNewDocument",
                             {{QStringLiteral("source"), source}, {QStringLiteral("worldName"), kWorld}},
                             [keep](HRESULT, const QJsonObject &reply) {
                keep({true, reply.value(QLatin1String("identifier")).toString()});
            });
        } else {
            m_web->AddScriptToExecuteOnDocumentCreated(
                wide(source), Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
                    [keep](HRESULT, LPCWSTR id) -> HRESULT {
                        keep({false, id ? QString::fromWCharArray(id) : QString()});
                        return S_OK;
                    }).Get());
        }
    }
}

void WebView2Bridge::evaluate(const QString &script, Gesture gesture, Result result)
{
    evaluate({script, gesture, std::move(result)});
}

void WebView2Bridge::evaluate(Call call)
{
    if (m_rendererGone) {
        call.result({}, errorOf(E_ABORT, {}));
        return;
    }
    if (!m_mainFrame.isEmpty()) {
        evaluateInFrame(std::move(call));
        return;
    }
    m_devTools->call("Page.getFrameTree", {}, [this, guard = m_guard, call = std::move(call)](HRESULT code, const QJsonObject &reply) {
        const QString frame = reply.value(QLatin1String("frameTree")).toObject()
                                  .value(QLatin1String("frame")).toObject()
                                  .value(QLatin1String("id")).toString();
        if (!guard.alive() || frame.isEmpty()) {
            call.result({}, errorOf(FAILED(code) ? code : E_FAIL, reply));
            return;
        }
        m_mainFrame = frame;
        evaluateInFrame(call);
    });
}

void WebView2Bridge::evaluateInFrame(Call call)
{
    // Gives the world that is there already.
    m_devTools->call("Page.createIsolatedWorld",
                     {{QStringLiteral("frameId"), m_mainFrame}, {QStringLiteral("worldName"), kWorld}},
                     [this, guard = m_guard, call = std::move(call)](HRESULT code, const QJsonObject &world) {
        const auto tryAgain = [this, call](void (WebView2Bridge::*function)(Call)) {
            Call next = call;
            next.again = false;
            (this->*function)(next);
        };
        const QJsonValue context = world.value(QLatin1String("executionContextId"));
        if (!context.isDouble() && call.again && guard.alive()) {
            m_mainFrame.clear();
            tryAgain(&WebView2Bridge::evaluate);
            return;
        }
        if (!guard.alive() || !context.isDouble()) {
            call.result({}, errorOf(FAILED(code) ? code : E_FAIL, world));
            return;
        }
        m_devTools->call("Runtime.evaluate",
                         {{QStringLiteral("expression"), call.script},
                          {QStringLiteral("contextId"), context},
                          {QStringLiteral("returnByValue"), true},
                          {QStringLiteral("userGesture"), call.gesture == Gesture::User}},
                         [guard, call, tryAgain](HRESULT code, const QJsonObject &reply) {
            // The page went on to the next one in between: nothing has run yet.
            const bool pageLeft = reply.value(QLatin1String("message")).toString().startsWith(QLatin1String("Cannot find context"));
            if (pageLeft && call.again && guard.alive()) {
                tryAgain(&WebView2Bridge::evaluateInFrame);
                return;
            }
            const QString error = errorOf(code, reply);
            call.result(error.isEmpty() ? valueOfResult(reply.value(QLatin1String("result")).toObject()) : QVariant(), error);
        });
    });
}
