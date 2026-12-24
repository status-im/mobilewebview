#include <QMap>
#include <QRegularExpression>

// Cases nobody has promised anything about yet: what happens?

static void tell(const QString &text) { qInfo().noquote() << "TELLS" << text; }

static QString siteOf(const QString &url, const QList<const OriginServer *> &sites)
{
    for (int n = 0; n < sites.size(); ++n)
        if (url.startsWith(sites[n]->origin()))
            return QStringLiteral("site %1 %2").arg(n + 1).arg(url.mid(sites[n]->origin().size()));
    return url;
}

// Where the view ends up, and whether the page on show is heard there.
static QString outcome(MobileWebViewBackend &backend, const QList<const OriginServer *> &sites, int after = 1500)
{
    waitFor([]() { return false; }, after);
    QStringList requests;
    for (const OriginServer *site : sites)
        requests += QString::number(site->requests);
    QSignalSpy heard(&backend, &MobileWebViewBackend::webMessageReceived);
    const int before = callsMade(backend);
    waitFor([]() { return false; }, 500);
    const int calls = heard.count();
    const int made = callsMade(backend) - before;
    return QStringLiteral("url %1, on show %2, %3, loading %4, loaded %5, requests %6")
        .arg(siteOf(backend.url().toString(), sites), siteOf(runJs(backend, QStringLiteral("location.href")), sites),
             calls > 5 ? QStringLiteral("heard") : made > 5 ? QStringLiteral("NOT heard")
                 : QStringLiteral("does not call: ") + runJs(backend, QStringLiteral(
                       "[document.readyState, document.scripts.length + ' scripts', 'bridge ' + typeof window.qt,"
                       " document.documentElement.outerHTML.length + ' long'].join(' ')")))
        .arg(backend.loading()).arg(backend.loaded()).arg(requests.join(QLatin1Char('+')));
}

// The same of many rounds, counted.
static void count(const QString &what, const QStringList &ends)
{
    QMap<QString, int> counted;
    for (const QString &end : ends)
        ++counted[end];
    for (auto it = counted.cbegin(); it != counted.cend(); ++it)
        tell(QStringLiteral("%1: %2 of %3: %4").arg(what).arg(it.value()).arg(ends.size()).arg(it.key()));
}

static const QString kSites[] = {QStringLiteral("127.0.0.1"), QStringLiteral("localhost")};

#ifdef Q_OS_ANDROID
#include <android/log.h>
static void mark(const QString &text) { __android_log_print(ANDROID_LOG_INFO, "LIVE", "SAYS CASE %s", qPrintable(text)); }
#else
static void mark(const QString &text) { qInfo().noquote() << "SAYS CASE" << text; }
#endif

// The page goes to another place within itself right after the app has asked for another page.
void CLASS::whatWhenThePageMovesMeanwhile()
{
    for (const QString &host : kSites) {
        for (const char *move : {"location.hash = ++part", "history.pushState(null, '', '/moved' + ++part)"}) {
            for (const int hold : {0, 500}) {
                QStringList ends;
                for (int round = 0; round < 5; ++round) {
                    OriginServer first;
                    OriginServer second(host);
                    QQuickWindow window;
                    MobileWebViewBackend backend;
                    attachToWindow(backend, window);
                    backend.loadUrl(first.url());
                    QVERIFY(waitFor([&]() { return callsMade(backend) > 1; }));
                    waitFor([]() { return false; }, 300);
                    QStringList named;
                    connect(&backend, &MobileWebViewBackend::urlChanged, &backend,
                            [&]() { named += siteOf(backend.url().toString(), {&first, &second}); });
                    runJs(backend, QStringLiteral("var part = 0; setInterval(() => { if (part < 90) %1; }, 10); 1").arg(QLatin1String(move)));
                    mark(QStringLiteral("%1 on %2, hold %3").arg(QLatin1String(move), host).arg(hold));
                    backend.loadUrl(second.url());
                    QThread::msleep(hold);
                    ends += (outcome(backend, {&first, &second}) + QStringLiteral("; url was ") + named.join(QStringLiteral(" then ")))
                                .replace(QRegularExpression(QStringLiteral("(#|moved)\\d+")), QStringLiteral("\\1N"));
                    mark(QStringLiteral("over"));
                }
                count(QStringLiteral("%1, then a page on %2, held for %3 ms").arg(QLatin1String(move), host).arg(hold), ends);
            }
        }
    }
}

// WebKit is told not to go there, as when the user turns back at a warning. say.py answers for the user.
void CLASS::whatWhenTheLoadIsRefused()
{
#ifndef Q_OS_ANDROID
    for (const QString &host : kSites) {
        for (const char *page : {"/", "/unfinished"}) {
            OriginServer first;
            OriginServer second(host);
            QQuickWindow window;
            MobileWebViewBackend backend;
            attachToWindow(backend, window);
            backend.loadUrl(QUrl(first.origin() + QLatin1String(page)));
            QVERIFY(waitFor([&]() { return callsMade(backend) > 1; }));
            waitFor([]() { return false; }, 300);
            mark(QStringLiteral("refused"));
            backend.loadUrl(QUrl(second.origin() + QStringLiteral("/refused")));
            const QString end = outcome(backend, {&first, &second});
            mark(QStringLiteral("over"));
            tell(QStringLiteral("%1 then a refused page on %2: %3").arg(QLatin1String(page), host, end));
        }
    }
#endif
}

void CLASS::whatOfAScript()
{
    for (const char *page : {"/", "/unfinished"}) {
        for (const bool waiting : {false, true}) {
            OriginServer first;
            OriginServer second(QStringLiteral("localhost"));
            QQuickWindow window;
            MobileWebViewBackend backend;
            attachToWindow(backend, window);
            backend.loadUrl(QUrl(first.origin() + QLatin1String(page)));
            QVERIFY(waitFor([&]() { return callsMade(backend) > 1; }));
            waitFor([]() { return false; }, 300);
            const QString what = QStringLiteral("%1 then %2a script").arg(QLatin1String(page), waiting ? QStringLiteral("a page that waits and ") : QString());
            if (waiting) {
                backend.loadUrl(QUrl(second.origin() + QStringLiteral("/never")));
                QVERIFY(waitFor([&]() { return second.requests > 0; }));
            }
            mark(what);
            backend.loadUrl(QUrl(QStringLiteral("javascript:void(document.documentElement.dataset.ran=1)")));
            tell(QStringLiteral("%1: %2, the script %3").arg(what, outcome(backend, {&first, &second}),
                 runJs(backend, QStringLiteral("document.documentElement.dataset.ran ? 'has run' : 'has NOT run'"))));
            backend.stop();
            tell(QStringLiteral("%1, then stop(): %2").arg(what, outcome(backend, {&first, &second})));
            backend.loadUrl(second.url());
            tell(QStringLiteral("%1, then a page: %2").arg(what, outcome(backend, {&first, &second})));
            mark(QStringLiteral("over"));
        }
    }
}

// The page goes to another place within itself before it has loaded: what does the app hear then?
void CLASS::whatIsNamedOnceLoaded()
{
    for (const char *move : {"location.hash = 'part'", "history.pushState(null, '', '/moved')"}) {
        OriginServer site;
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        backend.loadUrl(QUrl(site.origin() + QStringLiteral("/unfinished")));
        QVERIFY(waitFor([&]() { return callsMade(backend) > 1 && site.requests > 1; }));
        runJs(backend, QLatin1String(move) + QStringLiteral("; 1"));
        QString atLoaded = QStringLiteral("not loaded");
        connect(&backend, &MobileWebViewBackend::loadedChanged, &backend, [&]() {
            if (backend.loaded())
                atLoaded = siteOf(backend.url().toString(), {&site});
        });
        site.answerTheRest();
        const QString end = outcome(backend, {&site});
        tell(QStringLiteral("%1 before it has loaded: named %2 then; %3").arg(QLatin1String(move), atLoaded, end));
    }
}
