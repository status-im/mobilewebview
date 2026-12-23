#pragma once

#include "webview2devtools.h"
#include "webview2support.h"

#include "common/pagescripts.h"

#include <QList>
#include <QVariant>

/// The scripts of a view: those that run in every new document, and those the
/// host runs in the isolated world of the bridge.
class WebView2Bridge
{
public:
    using Result = std::function<void(const QVariant &value, const QString &error)>;

    WebView2Bridge(ICoreWebView2 *web, WebView2DevTools *devTools, const ViewGuard &guard);

    /// Puts the scripts in place of the ones before. A document that starts
    /// before \a installed runs without them.
    void install(const QList<PageScript> &scripts, std::function<void()> installed);

    /// After a gesture of the user a page may do more, like open a window.
    enum class Gesture { None, User };

    /// Runs a script in the bridge world of the page and always answers.
    void evaluate(const QString &script, Gesture gesture, Result result);

    /// Connects the bridge world of a document that has just started.
    void connectDocument();

    /// Fails the scripts that wait for the renderer, and new ones until the
    /// next document.
    void rendererGone();

    /// Gets what bootstrap_bridge.js sends.
    std::function<void(const QString &message)> onMessage;

private:
    struct Call
    {
        QString script;
        Gesture gesture;
        Result result;
        bool again = true;
    };

    struct Installed
    {
        bool bridgeWorld;
        QString id;
    };

    void remove(const Installed &script);
    void evaluate(Call call);
    void evaluateInFrame(Call call);

    Microsoft::WRL::ComPtr<ICoreWebView2> m_web;
    WebView2DevTools *m_devTools;
    ViewGuard m_guard;
    QString m_mainFrame;
    bool m_rendererGone = false;
    int m_installation = 0;
    QList<Installed> m_installed;
};
