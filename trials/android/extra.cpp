
// A file on show, which has no bridge: url names it again, unless WebView shows the next file.
class Extra : public QObject
{
    Q_OBJECT

private slots:
    // The system cannot make out the name, so the view is asked for nothing.
    void pageIsStillHeardWhenAFileIsRefused()
    {
        OriginServer first;
        OriginServer second(QStringLiteral("localhost"));
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        Host app(backend);
        backend.loadUrl(first.url());
        QVERIFY2(app.servesPage(1), qPrintable(app.state()));

        for (const bool anotherWaits : {false, true}) {
            app.mayMissCalls = true;
            if (anotherWaits) {
                backend.loadUrl(QUrl(second.origin() + QStringLiteral("/never")));
                QVERIFY(waitFor([&]() { return second.requests > 0; }));
            }
            backend.loadFileUrl(QStringLiteral("file:///nowhere%00"), QString());
            QVERIFY(backend.url() != first.url());
            QVERIFY2(waitFor([&]() { return backend.url() == first.url(); }), qPrintable(backend.url().toString()));
            QVERIFY2(app.servesPage(1), qPrintable(app.state()));
        }

        // The page is followed as before.
        runJs(backend, QStringLiteral("location.hash = 'part'"));
        QVERIFY2(waitFor([&]() { return backend.url().fragment() == QLatin1String("part"); }), qPrintable(backend.url().toString()));
    }

    void pageMadeByAnotherHasItsBridge_data()
    {
        QTest::addColumn<bool>("listed");
        QTest::newRow("made by a listed page") << true;
        QTest::newRow("made by another page") << false;
    }

    // A blob: page in place of the page that made it.
    void pageMadeByAnotherHasItsBridge()
    {
        QFETCH(bool, listed);
        OriginServer site;
        OriginServer elsewhere(QStringLiteral("localhost"));
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        QVERIFY(backend.installMessageBridge(QStringLiteral("qt"), {listed ? site.origin() : elsewhere.origin()}, QStringLiteral("key")));
        QSignalSpy messages(&backend, &MobileWebViewBackend::webMessageReceived);
        backend.loadUrl(QUrl(site.origin() + QStringLiteral("/silent")));
        QTRY_VERIFY_WITH_TIMEOUT(backend.loaded(), 10000);

        runJs(backend, QStringLiteral(
            "location.href = URL.createObjectURL(new Blob([`<!doctype html><body>made<script>"
            "const wait = setInterval(() => { if (!window.qt) return; clearInterval(wait);"
            "const shown = document.documentElement.dataset;"
            "qt.webChannelTransport.onmessage = event => shown.got = event.data;"
            "onclick = () => qt.webChannelTransport.send('hello');"
            "shown.ready = 1; }, 10);</script>`], {type: 'text/html'})); 1"));
        QVERIFY(waitFor([&]() {
            return runJs(backend, QStringLiteral("document.documentElement.dataset.ready || ''")) == QLatin1String("1");
        }));
        QVERIFY2(backend.url().toString().startsWith(QStringLiteral("blob:") + site.origin()), qPrintable(backend.url().toString()));

        // Answered before the page has said anything, and after.
        for (const int calls : {0, 1}) {
            if (calls)
                runJs(backend, QStringLiteral("document.body.click(); 1"));
            QTRY_COMPARE_WITH_TIMEOUT(messages.count(), listed ? calls : 0, 5000);
            const QString answer = QStringLiteral("answer %1").arg(calls);
            backend.postMessageToJavaScript(answer);
            QCOMPARE(runJs(backend, QStringLiteral("document.documentElement.dataset.got || 'nothing'")),
                     listed ? answer : QStringLiteral("nothing"));
        }
        for (const QList<QVariant> &message : messages)
            QCOMPARE(message.at(1).toString(), site.origin());
    }

    // prepare.py answers for the user, run.sh touches the page.
    void pageIsStillHeardWhenTheUserStays()
    {
        OriginServer first;
        OriginServer second(QStringLiteral("localhost"));
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        Host app(backend);
        backend.loadUrl(first.url());
        QVERIFY2(app.servesPage(1), qPrintable(app.state()));
        // WebView asks only about a page that the user has touched, and takes the end of a touch for one.
        runJs(backend, QStringLiteral("onclick = () => document.documentElement.dataset.touched = 1;"
                                      "onbeforeunload = event => { event.preventDefault(); return 'x'; }; 1"));
        QVERIFY(waitFor([&]() {
            return runJs(backend, QStringLiteral("document.documentElement.dataset.touched || ''")) == QLatin1String("1");
        }, 30000));

        for (const bool html : {false, true}) {
            app.mayMissCalls = true;
            if (html)
                backend.loadHtml(QString::fromUtf8(OriginServer::page()), second.url());
            else
                backend.loadUrl(second.url());
            QVERIFY(pageKeepsCalling(backend, 50));
            QVERIFY2(app.servesPage(1), qPrintable(app.state()));
            QCOMPARE(backend.url(), first.url());
        }
        QCOMPARE(second.requests, 0);
        runJs(backend, QStringLiteral("onbeforeunload = null; 1"));
    }

    // WebView has no address for a page of the app's own html.
    void htmlThatStaysIsNamedAgain()
    {
        OriginServer site;
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        Host app(backend);
        backend.loadHtml(QString::fromUtf8(OriginServer::page()), site.url());
        QVERIFY2(app.servesPage(1), qPrintable(app.state()));

        app.mayMissCalls = true;
        const int before = site.requests;
        for (const char *path : {"/never", "/nothing"}) {
            backend.loadUrl(QUrl(site.origin() + QLatin1String(path)));
            QVERIFY(waitFor([&]() { return site.requests > before + (path[2] == 'o'); }));
        }
        QVERIFY(pageKeepsCalling(backend, 50));
        QVERIFY2(app.servesPage(1), qPrintable(app.state()));
        QCOMPARE(backend.url(), site.url());
    }

    void urlFollowsThePage_data()
    {
        QTest::addColumn<QString>("open");
        QTest::addColumn<QString>("script");
        QTest::addColumn<QString>("path");
        const QString push = QStringLiteral("history.pushState(null, '', '%1')");
        // As before this change.
        QTest::newRow("to a part") << QStringLiteral("/") << QStringLiteral("location.hash = 'part'") << QStringLiteral("/#part");
        QTest::newRow("to a place of its own") << QStringLiteral("/") << push.arg(QStringLiteral("/moved")) << QStringLiteral("/moved");
        QTest::newRow("to the address that led to it") << QStringLiteral("/to?/") << push.arg(QStringLiteral("/to?/")) << QStringLiteral("/to?/");
    }

    void urlFollowsThePage()
    {
        QFETCH(QString, open);
        QFETCH(QString, script);
        QFETCH(QString, path);
        OriginServer site;
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        backend.loadUrl(QUrl(site.origin() + open));
        QVERIFY(waitFor([&]() { return backend.loaded(); }));
        QTest::qWait(500);
        QCOMPARE(backend.url(), site.url());

        runJs(backend, script);

        const QUrl moved(site.origin() + path);
        QVERIFY2(waitFor([&]() { return backend.url() == moved; }), qPrintable(backend.url().toString()));
    }

    void htmlThatFinishesMeanwhileIsNamedAgain_data()
    {
        QTest::addColumn<QString>("next");
        for (const char *next : {"/nothing", "/file"})
            QTest::newRow(next) << QString::fromLatin1(next);
    }

    // An old WebView names the load that waits when the page finishes.
    void htmlThatFinishesMeanwhileIsNamedAgain()
    {
        QFETCH(QString, next);
        OriginServer site;
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        Host app(backend);
        backend.loadHtml(QString::fromUtf8(OriginServer::page("/unfinished")), site.url());
        QVERIFY2(app.servesPage(1), qPrintable(app.state()));

        app.mayMissCalls = true;
        backend.loadUrl(QUrl(site.origin() + next));
        site.answerTheRest();

        QVERIFY(pageKeepsCalling(backend, 50));
        QVERIFY2(app.servesPage(1), qPrintable(app.state()));
        QCOMPARE(backend.url(), site.url());
    }

    void urlGoesStraightBack_data()
    {
        QTest::addColumn<QString>("next");
        for (const char *next : {"/to?/nothing", "/to?/file", "/to?/never", "/to?%1/nothing", "/to?%1/file", "/to?%1/never"})
            QTest::newRow(next) << QString::fromLatin1(next);
    }

    // The site sends the load on, and url names no third page.
    void urlGoesStraightBack()
    {
        QFETCH(QString, next);
        QStringList named;
        OriginServer first;
        OriginServer second(QStringLiteral("localhost"));
        OriginServer third;
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        Host app(backend);
        backend.loadUrl(first.url());
        QVERIFY2(app.servesPage(1), qPrintable(app.state()));
        connect(&backend, &MobileWebViewBackend::urlChanged, this, [&]() { named += backend.url().toString(); });

        if (next.contains(QLatin1String("%1")))
            next = next.arg(third.origin());
        QStringList expected{second.origin() + next};
        app.mayMissCalls = true;
        backend.loadUrl(QUrl(expected.first()));
        if (next.endsWith(QLatin1String("/never"))) {
            QVERIFY(waitFor([&]() { return second.requests + third.requests == 2; }));
            QVERIFY(pageKeepsCalling(backend, 50));
            QCOMPARE(named, expected);
            backend.stop();
        }
        expected += first.url().toString();
        QVERIFY2(waitFor([&]() { return backend.url() == first.url(); }), qPrintable(backend.url().toString()));
        QVERIFY(pageKeepsCalling(backend, 25));
        QVERIFY2(app.servesPage(1), qPrintable(app.state()));
        QCOMPARE(named, expected);
    }

    void urlFollowsAPageThatStillLoads()
    {
        OriginServer site;
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        backend.loadUrl(QUrl(site.origin() + QStringLiteral("/unfinished")));
        QVERIFY(waitFor([&]() { return callsMade(backend) > 1; }));
        // No progress is told any more.
        QTest::qWait(1000);

        runJs(backend, QStringLiteral("location.hash = 'part'"));
        QVERIFY2(waitFor([&]() { return backend.url().fragment() == QLatin1String("part"); }), qPrintable(backend.url().toString()));
    }

    void urlFollowsThePageToWhereALoadHasLedNowhere()
    {
        OriginServer site;
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        backend.loadUrl(site.url());
        QVERIFY(waitFor([&]() { return callsMade(backend) > 1; }));
        QTest::qWait(500);
        const QUrl nothing(site.origin() + QStringLiteral("/nothing"));
        backend.loadUrl(nothing);
        QVERIFY2(waitFor([&]() { return backend.url() == site.url(); }), qPrintable(backend.url().toString()));

        runJs(backend, QStringLiteral("history.pushState(null, '', '/nothing')"));
        QVERIFY2(waitFor([&]() { return backend.url() == nothing; }), qPrintable(backend.url().toString()));
    }

    void urlFollowsThePageBackToAPartTheAppHasAskedFor()
    {
        OriginServer site;
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        const QUrl asked(site.origin() + QStringLiteral("/#one"));
        for (const QUrl &url : {site.url(), asked}) {
            backend.loadUrl(url);
            QVERIFY(waitFor([&]() { return callsMade(backend) > 1; }));
            QTest::qWait(500);
        }

        runJs(backend, QStringLiteral("location.hash = 'two'"));
        QVERIFY2(waitFor([&]() { return backend.url().fragment() == QLatin1String("two"); }), qPrintable(backend.url().toString()));
        runJs(backend, QStringLiteral("history.back()"));
        QVERIFY2(waitFor([&]() { return backend.url() == asked; }), qPrintable(backend.url().toString()));
    }

    void fileDoesNotOpenAfterStop()
    {
        QTemporaryDir dir;
        QFile file(dir.filePath(QStringLiteral("page.html")));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write("a file") > 0);
        file.close();
        OriginServer first;
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        Host app(backend);
        backend.loadUrl(first.url());
        QVERIFY2(app.servesPage(1), qPrintable(app.state()));

        app.mayMissCalls = true;
        backend.loadFileUrl(QUrl::fromLocalFile(file.fileName()), QUrl());
        backend.stop();
        QTest::qWait(2000);
        QCOMPARE(backend.url(), first.url());
        QVERIFY2(app.servesPage(1), qPrintable(app.state()));

        // The page is followed as before.
        runJs(backend, QStringLiteral("location.hash = 'part'"));
        QVERIFY2(waitFor([&]() { return backend.url().fragment() == QLatin1String("part"); }), qPrintable(backend.url().toString()));
    }

    void fileThatStaysIsNamedAgain_data()
    {
        QTest::addColumn<QString>("next");
        for (const char *next : {"/nothing", "/file", "/never", "gone.html", "archive.zip"})
            QTest::newRow(next) << QString::fromLatin1(next);
    }

    void fileThatStaysIsNamedAgain()
    {
        QFETCH(QString, next);
        QStringList named;
        QTemporaryDir dir;
        for (const char *name : {"page.html", "archive.zip"}) {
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
        connect(&backend, &MobileWebViewBackend::urlChanged, this, [&]() { named += backend.url().toString(); });

        if (next.startsWith(QLatin1Char('/')))
            backend.loadUrl(QUrl(site.origin() + next));
        else
            backend.loadFileUrl(QUrl::fromLocalFile(dir.filePath(next)), grant);
        if (next == QLatin1String("/never")) {
            QTRY_VERIFY_WITH_TIMEOUT(site.requests > 0, 10000);
            backend.stop();
        }

        QTest::qWait(5000);
        qInfo().noquote() << "RESULT after" << next << "url was" << named.join(QStringLiteral(" then ")) << ", the page says"
                          << runJs(backend, QStringLiteral("document.body.innerText")) << ", loaded" << backend.loaded();
        // WebView has a page of its own about a file that is gone, and shows an archive as text.
        const bool opens = next == QLatin1String("gone.html") || next == QLatin1String("archive.zip");
        QCOMPARE(backend.url(), opens ? QUrl::fromLocalFile(dir.filePath(next)) : shown);
    }
};
