
// Cases nobody has promised anything about yet: what happens?

static void tell(const QString &text) { qInfo().noquote() << "TELLS" << text; }

#ifdef Q_OS_ANDROID
#include <android/log.h>
static void mark(const QString &text) { __android_log_print(ANDROID_LOG_INFO, "LIVE", "SAYS CASE %s", qPrintable(text)); }
#else
static void mark(const QString &text) { qInfo().noquote() << "SAYS CASE" << text; }
#endif

static QString got(MobileWebViewBackend &backend)
{
    return runJs(backend, QStringLiteral("document.documentElement.dataset.got || 'nothing'"));
}

// The app's own html at an address. Does it hear the app before it has said anything, and is it heard?
void CLASS::whatOfHtmlThatHasSaidNothing()
{
    for (const bool listed : {false, true}) {
        for (const char *origin : {"https://app.example", "http://127.0.0.1:9", "myapp://ui"}) {
            QQuickWindow window;
            MobileWebViewBackend backend;
            attachToWindow(backend, window);
            if (listed)
                QVERIFY(backend.installMessageBridge(QStringLiteral("qt"), {QLatin1String(origin)}, QStringLiteral("key")));
            QSignalSpy heard(&backend, &MobileWebViewBackend::webMessageReceived);
            const QString what = QStringLiteral("html at %1, %2").arg(QLatin1String(origin), listed ? QStringLiteral("listed") : QStringLiteral("no list"));
            mark(what);
            backend.loadHtml(QStringLiteral("<!doctype html><body>own<script>const wait = setInterval(() => { if (!window.qt) return; clearInterval(wait);"
                                            "qt.webChannelTransport.onmessage = event => document.documentElement.dataset.got = event.data;"
                                            "onclick = () => qt.webChannelTransport.send('hello'); }, 10);</script>"),
                             QUrl(QLatin1String(origin) + QStringLiteral("/page.html")));
            waitFor([&]() { return backend.loaded(); });
            waitFor([]() { return false; }, 1000);
            backend.postMessageToJavaScript(QStringLiteral("a first word"));
            const QString before = got(backend);
            runJs(backend, QStringLiteral("document.body.click(); 1"));
            waitFor([]() { return false; }, 300);
            backend.postMessageToJavaScript(QStringLiteral("an answer"));
            tell(QStringLiteral("%1: before it says anything it gets '%2', it is heard %3 times, then it gets '%4', url %5")
                     .arg(what, before).arg(heard.count()).arg(got(backend), backend.url().toString()));
        }
    }
}

// Each page goes to the other site by itself, 40 times in a row. Is every call of every page heard?
void CLASS::whatWhenPagesGoToAnotherSite()
{
    for (int round = 0; round < 5; ++round) {
        OriginServer first;
        OriginServer second(QStringLiteral("localhost"));
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        Host app(backend);
        mark(QStringLiteral("40 hops"));
        backend.loadUrl(QUrl(first.origin() + QStringLiteral("/hop?40,") + second.origin()));
        const bool served = app.servesPage(41, 120000);
        tell(QStringLiteral("40 hops between two sites: %1, %2").arg(served ? QStringLiteral("every call is heard and answered") : QStringLiteral("NOT every call is heard"), app.state()));
    }
}

// Does the app get a result of a script it has not asked for?
void CLASS::whatIsToldOfAJavascriptUrl()
{
    OriginServer site;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    backend.loadUrl(site.url());
    QVERIFY(waitFor([&]() { return callsMade(backend) > 1; }));
    QSignalSpy results(&backend, &MobileWebViewBackend::javaScriptResult);
    backend.loadUrl(QUrl(QStringLiteral("javascript:document.documentElement.dataset.ran=7")));
    waitFor([]() { return false; }, 1500);
    QStringList told;
    for (const QList<QVariant> &result : results)
        told += result.at(0).toString();
    tell(QStringLiteral("a javascript: URL: %1 results [%2], the script has run: %3").arg(results.count()).arg(told.join(QLatin1String(", ")),
             runJs(backend, QStringLiteral("document.documentElement.dataset.ran || 'no'"))));
}
