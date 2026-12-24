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
             calls > 5 ? QStringLiteral("heard") : made > 5 ? QStringLiteral("NOT heard") : QStringLiteral("does not call"))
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
static constexpr int kRounds = 12;

// The next page is asked for just when the one before it begins.
void CLASS::whatIfItBeginsMeanwhile()
{
    for (const bool stopped : {true}) {
        for (const QString &host : kSites) {
            QStringList ends;
            for (int n = 0; n < kRounds; ++n) {
                OriginServer before;
                OriginServer first;
                OriginServer second(host);
                QQuickWindow window;
                MobileWebViewBackend backend;
                attachToWindow(backend, window);
                backend.loadUrl(before.url());
                QVERIFY(waitFor([&]() { return backend.loaded(); }));
                backend.loadUrl(first.url());
                QVERIFY(waitFor([&]() { return first.requests > 0; }));
                waitFor([]() { return false; }, n * 3);
                backend.loadUrl(QUrl(second.origin() + QStringLiteral("/nothing")));
                if (stopped) {
                    waitFor([]() { return false; }, 5);
                    backend.stop();
                } else {
                    waitFor([&]() { return second.requests > 0; });
                }
                ends += outcome(backend, {&before, &first, &second}, 500);
            }
            count(QStringLiteral("it begins meanwhile, %1%2").arg(host, stopped ? ", then stop()" : ""), ends);
        }
    }
}

// The page on show changes its address without a load.
void CLASS::whatIfThePageMovesByItself()
{
    for (const char *script : {"location.hash = 'part'", "history.pushState(null, '', '/pushed')", "history.replaceState(null, '', '/replaced')"}) {
        QStringList named;
        OriginServer first;
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        backend.loadUrl(first.url());
        QVERIFY(waitFor([&]() { return backend.loaded(); }));
        waitFor([]() { return false; }, 500);
        connect(&backend, &MobileWebViewBackend::urlChanged, this, [&]() { named += backend.url().toString(QUrl::RemoveScheme | QUrl::RemoveAuthority); });
        runJs(backend, QString::fromLatin1(script));
        tell(QStringLiteral("the page moves by itself, %1: %2, url named %3")
                 .arg(QString::fromLatin1(script), outcome(backend, {&first}), named.join(QStringLiteral(", "))));
    }
}
