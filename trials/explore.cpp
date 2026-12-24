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
    waitFor([]() { return false; }, 500);
    const int calls = heard.count();
    return QStringLiteral("url %1, on show %2, %3, loading %4, loaded %5, requests %6")
        .arg(siteOf(backend.url().toString(), sites), siteOf(runJs(backend, QStringLiteral("location.href")), sites),
             calls > 5 ? QStringLiteral("heard") : QStringLiteral("NOT heard"))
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

// The page on show finishes loading just when the next one is asked for.
void CLASS::whatIfItFinishesMeanwhile()
{
    for (const QString &host : kSites) {
        QStringList ends;
        for (int n = 0; n < kRounds; ++n) {
            OriginServer first;
            OriginServer second(host);
            QQuickWindow window;
            MobileWebViewBackend backend;
            attachToWindow(backend, window);
            QSignalSpy heard(&backend, &MobileWebViewBackend::webMessageReceived);
            backend.loadUrl(QUrl(first.origin() + QStringLiteral("/unfinished")));
            QVERIFY(waitFor([&]() { return first.requests > 1 && heard.count() > 3; }));
            backend.loadUrl(QUrl(second.origin() + QStringLiteral("/nothing")));
            first.answerTheRest();
            waitFor([&]() { return second.requests > 0; });
            ends += outcome(backend, {&first, &second}, 500);
        }
        count(QStringLiteral("it finishes meanwhile, ") + host, ends);
    }
}

// The next page is asked for just when the one before it begins.
void CLASS::whatIfItBeginsMeanwhile()
{
    for (const bool stopped : {false, true}) {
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

void CLASS::whatIfItIsAPartOfThePage()
{
    OriginServer first;
    OriginServer second;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    backend.loadUrl(first.url());
    QVERIFY(waitFor([&]() { return backend.loaded(); }));
    backend.loadUrl(QUrl(first.origin() + QStringLiteral("/#part")));
    tell(QStringLiteral("a part of the page: %1").arg(outcome(backend, {&first, &second})));
    backend.stop();
    tell(QStringLiteral("... and after stop(): %1").arg(outcome(backend, {&first, &second})));
    backend.loadUrl(QUrl(second.origin() + QStringLiteral("/nothing")));
    tell(QStringLiteral("... and after a load that opened nothing: %1").arg(outcome(backend, {&first, &second})));
}

// Both loads are of the site of the page on show, which the app may have written itself.
void CLASS::whatIfItIsTheSameOrigin()
{
    for (const bool html : {false, true}) {
        for (const QString &next : {QStringLiteral("/nothing"), QStringLiteral("/file")}) {
            QStringList named;
            OriginServer first;
            QQuickWindow window;
            MobileWebViewBackend backend;
            attachToWindow(backend, window);
            if (html)
                backend.loadHtml(QString::fromUtf8(OriginServer::page()), first.url());
            else
                backend.loadUrl(first.url());
            QVERIFY(waitFor([&]() { return backend.loaded(); }));
            const int before = first.requests;
            connect(&backend, &MobileWebViewBackend::urlChanged, this, [&]() { named += backend.url().path(); });
            backend.loadUrl(QUrl(first.origin() + QStringLiteral("/never")));
            QVERIFY(waitFor([&]() { return first.requests > before; }));
            backend.loadUrl(QUrl(first.origin() + next));
            QVERIFY(waitFor([&]() { return first.requests > before + 1; }));
            tell(QStringLiteral("the same origin, %1, /never and %2: %3, url named %4")
                     .arg(html ? "html" : "a page", next, outcome(backend, {&first}), named.join(QStringLiteral(", "))));
        }
    }
}

// The page asks the user whether to leave it, and the user stays. (trials/android/stay.py answers so.)
void CLASS::whatIfTheUserStays()
{
    for (const QString &host : kSites) {
        OriginServer first;
        OriginServer second(host);
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        backend.loadUrl(first.url());
        QVERIFY(waitFor([&]() { return backend.loaded(); }));
        runJs(backend, QStringLiteral("onpointerdown = () => document.documentElement.dataset.touched = 1;"
                                      "onbeforeunload = event => { event.preventDefault(); return 'x'; }; 1"));
        const bool touched = waitFor([&]() {
            return runJs(backend, QStringLiteral("document.documentElement.dataset.touched || ''")) == QLatin1String("1");
        }, 20000);
        waitFor([]() { return false; }, 500);
        backend.loadUrl(second.url());
        tell(QStringLiteral("the user stays, %1, touched %2: %3").arg(host).arg(touched)
                 .arg(outcome(backend, {&first, &second})));
    }
}
