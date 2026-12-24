#include <QMap>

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
static constexpr int kRounds = 20;

#ifdef Q_OS_ANDROID
#include <android/log.h>
static void mark(const QString &text) { __android_log_print(ANDROID_LOG_INFO, "LIVE", "SAYS CASE %s", qPrintable(text)); }
#else
static void mark(const QString &text) { qInfo().noquote() << "SAYS CASE" << text; }
#endif

// What is said of a load that opens nothing: the page on show has loaded or not, the site sends the load on or not.
void CLASS::whatIsSaidOfALoadThatOpensNothing()
{
    for (const char *page : {"/", "/unfinished", "/framing?/never"}) {
        for (const char *next : {"/nothing", "/file", "/never", "/to?/nothing", "/to?/file", "/to?/never",
                                 "/to?%1/nothing", "/to?%1/file", "/to?%1/never"}) {
            OriginServer first;
            OriginServer second(QStringLiteral("localhost"));
            OriginServer third;
            QQuickWindow window;
            MobileWebViewBackend backend;
            attachToWindow(backend, window);
            backend.loadUrl(QUrl(first.origin() + QLatin1String(page)));
            QVERIFY(waitFor([&]() { return callsMade(backend) > 1; }));
            waitFor([]() { return false; }, 300);
            QStringList named;
            connect(&backend, &MobileWebViewBackend::urlChanged, &backend,
                    [&]() { named += siteOf(backend.url().toString(), {&first, &second, &third}); });
            const QString what = QStringLiteral("%1 then %2").arg(QLatin1String(page), QLatin1String(next));
            QString target = second.origin() + QLatin1String(next);
            if (target.contains(QLatin1String("%1")))
                target = target.arg(third.origin());

            mark(what);
            backend.loadUrl(QUrl(target));
            waitFor([]() { return false; }, 1500);
            if (QByteArray(next).endsWith("never")) {
                mark(QStringLiteral("stop"));
                backend.stop();
            }
            const QString end = outcome(backend, {&first, &second, &third}, 500);
            mark(QStringLiteral("over"));
            tell(QStringLiteral("%1: %2; url was %3").arg(what, end, named.join(QStringLiteral(" then "))));
        }
    }
}

// The app loads anew what is on show, right after it has asked for another page: is anything said of that one?
void CLASS::whatIsSaidOfALoadThatHasNotBegun()
{
    for (const QString &host : kSites) {
        for (const bool gone : {false, true}) {
            OriginServer first;
            OriginServer second(host);
            QQuickWindow window;
            MobileWebViewBackend backend;
            attachToWindow(backend, window);
            backend.loadUrl(first.url());
            QVERIFY(waitFor([&]() { return callsMade(backend) > 1; }));
            waitFor([]() { return false; }, 300);
            if (gone)
                first.close();
            const QString what = QStringLiteral("a load of %1, then reload() at once, the site %2")
                                     .arg(host, gone ? QStringLiteral("is gone") : QStringLiteral("answers"));
            mark(what);
            backend.loadUrl(QUrl(second.origin() + QStringLiteral("/never")));
            backend.reload();
            const QString end = outcome(backend, {&first, &second});
            mark(QStringLiteral("over"));
            tell(what + QStringLiteral(": ") + end);
        }
    }
}
