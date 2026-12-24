
// Cases nobody has promised anything about yet: what happens?
void CLASS::stoppedAtOnce()
{
    OriginServer first;
    OriginServer second;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    Host app(backend);
    backend.loadUrl(first.url());
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));
    app.mayMissCalls = true;
    backend.loadUrl(QUrl(second.origin() + QStringLiteral("/never")));
    backend.stop();
    const bool back = waitFor([&]() { return backend.url() == first.url(); }, 3000);
    tell(QStringLiteral("stopped at once: %1, loading %2, loaded %3, requests %4, the page is %5")
             .arg(back ? "back" : "NOT back").arg(backend.loading()).arg(backend.loaded()).arg(second.requests)
             .arg(app.servesPage(1, 3000) ? QStringLiteral("heard") : QStringLiteral("NOT heard: ") + app.state()));
}

void CLASS::thePageAsksAsWell()
{
    QStringList named;
    OriginServer first;
    OriginServer second;
    OriginServer third;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    Host app(backend);
    backend.loadUrl(first.url());
    QVERIFY2(app.servesPage(1), qPrintable(app.state()));
    connect(&backend, &MobileWebViewBackend::urlChanged, this, [&]() {
        const QString url = backend.url().toString();
        named += url.startsWith(first.origin()) ? "first" : url.startsWith(second.origin()) ? "second" : "THIRD";
    });
    app.mayMissCalls = true;
    backend.loadUrl(QUrl(second.origin() + QStringLiteral("/never")));
    QTRY_VERIFY_WITH_TIMEOUT(second.requests > 0, 10000);
    runJs(backend, QStringLiteral("location.href = '%1/never'").arg(third.origin()));
    waitFor([&]() { return third.requests > 0; }, 3000);
    pageKeepsCalling(backend, 25);
    tell(QStringLiteral("the page asks as well: url was %1, loading %2, requests of the page %3, wrong: %4")
             .arg(named.join(QStringLiteral(", "))).arg(backend.loading()).arg(third.requests).arg(app.wrong.join(QStringLiteral("; "))));
    backend.stop();
    const bool back = waitFor([&]() { return backend.url() == first.url(); }, 3000);
    tell(QStringLiteral("... and after stop(): %1, url was %2, the page is %3").arg(back ? "back" : "NOT back", named.join(QStringLiteral(", ")),
             app.servesPage(1, 3000) ? QStringLiteral("heard") : QStringLiteral("NOT heard: ") + app.state()));
}

void CLASS::askedAgain()
{
    OriginServer first;
    OriginServer second;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    backend.setUrl(first.url());
    QTRY_VERIFY_WITH_TIMEOUT(backend.loaded(), 10000);
    for (const int times : {1, 2}) {
        backend.setUrl(QUrl(second.origin() + QStringLiteral("/nothing")));
        const bool asked = waitFor([&]() { return second.requests == times; }, 3000);
        const bool back = waitFor([&]() { return backend.url() == first.url(); }, 3000);
        tell(QStringLiteral("asked %1 times: %2, %3").arg(times).arg(asked ? "asked" : "NOT asked", back ? "back" : "NOT back"));
    }
}

void CLASS::localFile_data()
{
    QTest::addColumn<QString>("next");
    for (const char *next : {"/nothing", "/file", "/never", "gone.html", "archive.zip", "notes.txt"})
        QTest::newRow(next) << QString::fromLatin1(next);
}

void CLASS::localFile()
{
    QFETCH(QString, next);
    QStringList named;
    QTemporaryDir dir;
    for (const char *name : {"page.html", "archive.zip", "notes.txt"}) {
        QFile file(dir.filePath(QString::fromLatin1(name)));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write("a file") > 0);
    }
    OriginServer site;
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    const QUrl shown = QUrl::fromLocalFile(dir.filePath(QStringLiteral("page.html")));
    const QUrl grant = QUrl::fromLocalFile(dir.path());
    backend.loadFileUrl(shown, grant);
    QTRY_COMPARE_WITH_TIMEOUT(runJs(backend, QStringLiteral("document.body.innerText")), QStringLiteral("a file"), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(backend.loaded(), 10000);
    connect(&backend, &MobileWebViewBackend::urlChanged, this, [&]() { named += backend.url().fileName(); });

    if (next.startsWith(QLatin1Char('/')))
        backend.loadUrl(QUrl(site.origin() + next));
    else
        backend.loadFileUrl(QUrl::fromLocalFile(dir.filePath(next)), grant);
    if (next == QLatin1String("/never")) {
        QTRY_VERIFY_WITH_TIMEOUT(site.requests > 0, 10000);
        backend.stop();
    }
    if (next == QLatin1String("notes.txt"))
        backend.stop();
    const bool back = waitFor([&]() { return backend.url() == shown; }, 3000);
    waitFor([]() { return false; }, 500);
    tell(QStringLiteral("a file on show, then %1: %2, url was %3, the page says '%4', loading %5, loaded %6")
             .arg(next, back ? "back" : "NOT back", named.join(QStringLiteral(", ")),
                  runJs(backend, QStringLiteral("location.pathname.split('/').pop() + ': ' + document.body.innerText")))
             .arg(backend.loading()).arg(backend.loaded()));
}
