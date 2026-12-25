
// Cases nobody has promised anything about yet: what happens?

static void tell(const QString &text) { qInfo().noquote() << "TELLS" << text; }

#ifdef Q_OS_ANDROID
#include <QtCore/qcoreapplication_platform.h>
#include <android/log.h>
static void mark(const QString &text) { __android_log_print(ANDROID_LOG_INFO, "LIVE", "SAYS CASE %s", qPrintable(text)); }
// For 40 ms the app does something else on the thread WebView needs as well.
static bool keepBusy()
{
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([]() { QThread::msleep(40); });
    return true;
}
#else
static void mark(const QString &text) { qInfo().noquote() << "SAYS CASE" << text; }
static bool keepBusy() { return false; }
#endif

// Each page calls once when it starts, goes to the other site 10 ms later, 40 times in a row, and the
// last one stays. How many of the 41 are heard?
void CLASS::whatWhenPagesGoToAnotherSite()
{
    for (const bool busy : {false, true}) {
        QStringList heard;
        for (int round = 0; round < (busy ? 10 : 20); ++round) {
            OriginServer first;
            OriginServer second(QStringLiteral("localhost"));
            QQuickWindow window;
            MobileWebViewBackend backend;
            attachToWindow(backend, window);
            int pages = 0;
            connect(&backend, &MobileWebViewBackend::webMessageReceived, &backend, [&](const QString &message) {
                const QJsonObject envelope = QJsonDocument::fromJson(message.toUtf8()).object();
                if (envelope.value(QStringLiteral("data")).toString() == QLatin1String("1"))
                    ++pages;
            });
            QTimer work;
            connect(&work, &QTimer::timeout, &backend, []() { keepBusy(); });
            if (busy)
                work.start(45);
            mark(QStringLiteral("40 hops%1").arg(busy ? QStringLiteral(", the app is busy") : QString()));
            backend.loadUrl(QUrl(first.origin() + QStringLiteral("/hop?40,") + second.origin()));
            const bool arrived = waitFor([&]() { return backend.url().toString().contains(QStringLiteral("/hop?0,")); }, 60000);
            work.stop();
            waitFor([]() { return false; }, 700);
            heard += arrived ? QString::number(pages) : QString::number(pages) + QStringLiteral(" (stuck at %1)").arg(backend.url().toString());
        }
        int all = 0;
        for (const QString &one : std::as_const(heard))
            all += one == QLatin1String("41");
        tell(QStringLiteral("%1 of %2 rounds of 41 pages are heard in full%3: %4").arg(all).arg(heard.count())
                 .arg(busy ? QStringLiteral(" while the app is busy") : QString(), heard.join(QLatin1Char(' '))));
        if (!keepBusy())
            break;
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

// A page changes its address by itself. Does url follow, and where does it go when the next load is stopped at once?
void CLASS::whatOfAPageThatMoves()
{
    for (const char *move : {"history.pushState({}, '', '/moved')", "history.replaceState({}, '', '/moved')", "location.hash = 'part'"}) {
        OriginServer site;
        OriginServer other(QStringLiteral("localhost"));
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        Host app(backend);
        backend.loadUrl(site.url());
        QVERIFY2(app.servesPage(1), qPrintable(app.state()));
        mark(QLatin1String(move));
        runJs(backend, QLatin1String(move) + QStringLiteral("; 1"));
        waitFor([]() { return false; }, 1500);
        const QString at = runJs(backend, QStringLiteral("location.href")), url = backend.url().toString();
        app.mayMissCalls = true;
        backend.loadUrl(QUrl(other.origin() + QStringLiteral("/never")));
        backend.stop();
        waitFor([]() { return false; }, 1000);
        const QString stopped = backend.url().toString();
        const bool heard = app.servesPage(1);
        tell(QStringLiteral("%1: the page is at %2, url %3; after a load that is stopped at once url %4, the page is %5")
                 .arg(QLatin1String(move), at, url, stopped, heard ? QStringLiteral("heard") : QStringLiteral("NOT heard: ") + app.state()));
    }
}

// Addresses no page can be at. Is the page on show heard afterwards?
void CLASS::whatOfAnAddressNoPageIsAt()
{
    for (const char *address : {"nonsense", "http://", "https://exa mple.org/", "foo:bar", "myapp://other/page.html", "mailto:a@example.org",
                                "tel:123", "intent://scan/#Intent;scheme=zxing;end", "content://nowhere/1", "blob:http://127.0.0.1/1", "view-source:http://127.0.0.1/", "about:blank", ""}) {
        OriginServer site;
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        Host app(backend);
        backend.loadUrl(site.url());
        QVERIFY2(app.servesPage(1), qPrintable(app.state()));
        mark(QStringLiteral("load of '%1'").arg(QLatin1String(address)));
        app.mayMissCalls = true;
        backend.loadUrl(QUrl(QLatin1String(address)));
        waitFor([]() { return false; }, 2500);
        const QString shows = runJs(backend, QStringLiteral("location.href + ', calls ' + document.documentElement.dataset.calls"));
        const bool heard = app.servesPage(1, 1000);
        tell(QStringLiteral("load of '%1': the page is at %2, url '%3', loading %4, %5").arg(QLatin1String(address), shows, backend.url().toString())
                 .arg(backend.loading()).arg(heard ? QStringLiteral("heard") : QStringLiteral("not heard: ") + app.state()));
    }
}
