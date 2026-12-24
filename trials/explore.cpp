
// Cases nobody has promised anything about yet: what happens?

static void tell(const QString &text) { qInfo().noquote() << "TELLS" << text; }

// Where the view ends up, and whether the page on show is heard there.
static QString outcome(MobileWebViewBackend &backend, const QList<const OriginServer *> &sites)
{
    waitFor([]() { return false; }, 1500);
    const auto name = [&](const QString &url) {
        for (int n = 0; n < sites.size(); ++n)
            if (url.startsWith(sites[n]->origin()))
                return QStringLiteral("site %1 %2").arg(n + 1).arg(url.mid(sites[n]->origin().size()));
        return url;
    };
    QStringList requests;
    for (const OriginServer *site : sites)
        requests += QString::number(site->requests);
    QSignalSpy heard(&backend, &MobileWebViewBackend::webMessageReceived);
    waitFor([]() { return false; }, 500);
    const int calls = heard.count();
    return QStringLiteral("url %1, on show %2, %3, loading %4, loaded %5, requests %6")
        .arg(name(backend.url().toString()), name(runJs(backend, QStringLiteral("location.href"))),
             calls > 5 ? QStringLiteral("heard") : QStringLiteral("NOT heard"))
        .arg(backend.loading()).arg(backend.loaded()).arg(requests.join(QLatin1Char('+')));
}

static const QString kSites[] = {QStringLiteral("127.0.0.1"), QStringLiteral("localhost")};

void CLASS::whatIfItIsStoppedAtOnce()
{
    for (const QString &host : kSites) {
        OriginServer first;
        OriginServer second(host);
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        backend.loadUrl(first.url());
        QVERIFY(waitFor([&]() { return backend.loaded(); }));
        backend.loadUrl(second.url());
        backend.stop();
        tell(QStringLiteral("stopped at once, %1: %2").arg(host, outcome(backend, {&first, &second})));
        backend.loadUrl(second.url());
        tell(QStringLiteral("... and asked for again: %1").arg(outcome(backend, {&first, &second})));
    }
}

void CLASS::whatIfHtmlIsStoppedAtOnce()
{
    OriginServer first;
    OriginServer second;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    backend.loadUrl(first.url());
    QVERIFY(waitFor([&]() { return backend.loaded(); }));
    backend.loadHtml(QString::fromUtf8(OriginServer::page()), second.url());
    backend.stop();
    tell(QStringLiteral("html stopped at once: %1").arg(outcome(backend, {&first, &second})));
}

void CLASS::whatIfAnUnfinishedPageIsStopped()
{
    OriginServer first;
    OriginServer second;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    backend.loadUrl(first.url());
    QVERIFY(waitFor([&]() { return backend.loaded(); }));
    QSignalSpy heard(&backend, &MobileWebViewBackend::webMessageReceived);
    backend.loadUrl(QUrl(second.origin() + QStringLiteral("/unfinished")));
    QVERIFY(waitFor([&]() { return heard.count() > 0 && heard.last().at(1).toString() == second.origin(); }));
    backend.stop();
    tell(QStringLiteral("an unfinished page stopped: %1").arg(outcome(backend, {&first, &second})));
}

void CLASS::whatIfItCannotBeAsked()
{
    OriginServer first;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    backend.loadUrl(first.url());
    QVERIFY(waitFor([&]() { return backend.loaded(); }));
    backend.loadUrl(QUrl(QStringLiteral("unknown-scheme:thing")));
    tell(QStringLiteral("a scheme nobody knows: %1").arg(outcome(backend, {&first})));
}

void CLASS::whatIfThePageAsksAsWell()
{
    for (const QString &host : kSites) {
        QStringList named;
        OriginServer first;
        OriginServer second(host);
        OriginServer third;
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        backend.loadUrl(first.url());
        QVERIFY(waitFor([&]() { return backend.loaded(); }));
        connect(&backend, &MobileWebViewBackend::urlChanged, this, [&]() {
            const QString url = backend.url().toString();
            named += url.startsWith(first.origin()) ? "1" : url.startsWith(second.origin()) ? "2" : "3";
        });
        backend.loadUrl(QUrl(second.origin() + QStringLiteral("/never")));
        QVERIFY(waitFor([&]() { return second.requests > 0; }));
        runJs(backend, QStringLiteral("location.href = '%1/never'").arg(third.origin()));
        tell(QStringLiteral("the page asks as well, %1: %2, url named %3")
                 .arg(host, outcome(backend, {&first, &second, &third}), named.join(QStringLiteral(", "))));
        backend.stop();
        tell(QStringLiteral("... and after stop(): %1").arg(outcome(backend, {&first, &second, &third})));
    }
}

void CLASS::whatIfTheHostGoesBackMeanwhile()
{
    for (const QString &host : kSites) {
        for (const bool back : {true, false}) {
            OriginServer first;
            OriginServer second(host);
            QQuickWindow window;
            MobileWebViewBackend backend;
            attachToWindow(backend, window);
            for (const char *path : {"/one", "/two"}) {
                backend.loadUrl(QUrl(first.origin() + QLatin1String(path)));
                QVERIFY(waitFor([&]() { return backend.loaded() && runJs(backend, QStringLiteral("location.pathname")) == QLatin1String(path); }));
            }
            backend.loadUrl(QUrl(second.origin() + QStringLiteral("/never")));
            QVERIFY(waitFor([&]() { return second.requests > 0; }));
            if (back)
                backend.goBack();
            else
                backend.reload();
            tell(QStringLiteral("%1 while %2 loads: %3").arg(back ? "goBack()" : "reload()", host, outcome(backend, {&first, &second})));
        }
    }
}

void CLASS::whatIfItIsAskedAgain()
{
    OriginServer first;
    OriginServer second;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    backend.setUrl(first.url());
    QVERIFY(waitFor([&]() { return backend.loaded(); }));
    for (const int times : {1, 2}) {
        backend.setUrl(QUrl(second.origin() + QStringLiteral("/nothing")));
        tell(QStringLiteral("setUrl() number %1 of the same: %2").arg(times).arg(outcome(backend, {&first, &second})));
    }
}

void CLASS::whatIfAFileIsOnShow_data()
{
    QTest::addColumn<QString>("next");
    for (const char *next : {"/nothing", "/file", "/never", "gone.html", "archive.zip", "notes.txt"})
        QTest::newRow(next) << QString::fromLatin1(next);
}

void CLASS::whatIfAFileIsOnShow()
{
    QFETCH(QString, next);
    QStringList named;
    QTemporaryDir dir;
    for (const char *name : {"page.html", "archive.zip", "notes.txt"}) {
        QFile file(dir.filePath(QString::fromLatin1(name)));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(name) > 0);
    }
    OriginServer site;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    const QUrl shown = QUrl::fromLocalFile(dir.filePath(QStringLiteral("page.html")));
    const QUrl grant = QUrl::fromLocalFile(dir.path());
    backend.loadFileUrl(shown, grant);
    QVERIFY(waitFor([&]() { return backend.loaded() && runJs(backend, QStringLiteral("document.body.innerText")) == QLatin1String("page.html"); }));
    connect(&backend, &MobileWebViewBackend::urlChanged, this, [&]() { named += backend.url().fileName(); });

    if (next.startsWith(QLatin1Char('/')))
        backend.loadUrl(QUrl(site.origin() + next));
    else
        backend.loadFileUrl(QUrl::fromLocalFile(dir.filePath(next)), grant);
    if (next == QLatin1String("/never"))
        QVERIFY(waitFor([&]() { return site.requests > 0; }));
    if (next == QLatin1String("/never") || next == QLatin1String("notes.txt"))
        backend.stop();
    waitFor([]() { return false; }, 2000);
    tell(QStringLiteral("a file on show, then %1: url was %2, on show %3, loading %4, loaded %5")
             .arg(next, named.join(QStringLiteral(", ")), runJs(backend, QStringLiteral("document.body.innerText")).left(60))
             .arg(backend.loading()).arg(backend.loaded()));
}
