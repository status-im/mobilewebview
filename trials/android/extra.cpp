#include <QMap>
#include <android/log.h>

static void say(const QString &text)
{
    __android_log_write(ANDROID_LOG_INFO, "LIVE", qPrintable(QStringLiteral("RESULT ") + text));
}

static QString seen(bool yes)
{
    return yes ? QStringLiteral("seen") : QStringLiteral("NOT seen");
}

// What no test of the library covers on a real WebView.
class Extra : public QObject
{
    Q_OBJECT

private slots:
    void largeInlineDownload()
    {
        OriginServer site;
        QQuickWindow window;
        MobileWebViewBackend view;
        attachToWindow(view, window);
        QStringList names;
        connect(&view, &MobileWebViewBackend::downloadRequested, &view, [&names](MobileWebViewDownload *download) {
            names += download->suggestedFileName();
        });
        view.loadUrl(QUrl(site.origin() + QStringLiteral("/silent")));
        QTRY_VERIFY_WITH_TIMEOUT(view.loaded(), 10000);
        for (int size : {1, 8, 31}) {
            QElapsedTimer timer;
            timer.start();
            const QString name = QStringLiteral("%1.bin").arg(size);
            runJs(view, QStringLiteral("{ const link = document.createElement('a'); link.download = '%1.bin';"
                                       "link.href = URL.createObjectURL(new Blob([new Uint8Array(%1 << 20)]));"
                                       "document.body.append(link); link.click(); }").arg(size));
            const bool came = QTest::qWaitFor([&]() { return names.contains(name); }, 40000);
            say(QStringLiteral("a download of %1 MB made in the page %2 after %3 ms")
                    .arg(size).arg(came ? QStringLiteral("came") : QStringLiteral("did NOT come")).arg(timer.elapsed()));
            QVERIFY(came);
        }
    }

    void audioOfThePageAndOfAFrame()
    {
        Site silent, loud, around;
        loud.page = "<!doctype html><body><script>const audio = document.createElement('audio');"
                    "Object.defineProperty(audio, 'paused', { value: false }); document.body.append(audio);"
                    "audio.dispatchEvent(new Event('playing'));</script>";
        around.page = "<!doctype html><iframe src='" + loud.origin().toUtf8() + "/'></iframe>";
        QQuickWindow window;
        MobileWebViewBackend view;
        attachToWindow(view, window);
        const auto plays = [&view](const Site &site, bool expected) {
            view.loadUrl(QUrl(site.origin() + QLatin1Char('/')));
            return QTest::qWaitFor([&]() { return view.url().port() == site.serverPort() && view.loaded(); }, 10000)
                && QTest::qWaitFor([&]() { return view.playingAudio() == expected; }, 3000);
        };
        say(QStringLiteral("audio of the page: ") + seen(plays(loud, true)));
        say(QStringLiteral("silence after it: ") + seen(plays(silent, false)));
        say(QStringLiteral("audio of a frame: ") + seen(plays(around, true)));
        say(QStringLiteral("silence after it: ") + seen(plays(silent, false)));
    }

    // How often do the scripts run twice in one page, and does the page still get messages then?
    void visits_data()
    {
        QTest::addColumn<bool>("list");
        QTest::addColumn<bool>("freshView");
        QTest::newRow("no list, first page of a view") << false << true;
        QTest::newRow("list, first page of a view") << true << true;
        QTest::newRow("no list, next page") << false << false;
        QTest::newRow("list, next page") << true << false;
    }

    void visits()
    {
        QFETCH(bool, list);
        QFETCH(bool, freshView);
        Site first;
        Site second;
        first.page = second.page = "<!doctype html><body>page<script>qt.webChannelTransport.onmessage ="
                                   "event => document.documentElement.dataset.got = event.data;</script>";
        QMap<QString, int> outcomes;
        QScopedPointer<QQuickWindow> window;
        QScopedPointer<MobileWebViewBackend> view;
        QElapsedTimer timer;
        timer.start();
        for (int round = 0; round < 40; ++round) {
            const Site &site = round % 2 ? second : first;
            if (freshView || !view) {
                view.reset();
                window.reset(new QQuickWindow);
                view.reset(new MobileWebViewBackend);
                view->setUserScripts({QStringLiteral(":/first.js")});
                attachToWindow(*view, *window);
                if (list)
                    view->installMessageBridge(QStringLiteral("qt"), {first.origin(), second.origin()}, QStringLiteral("key"));
                view->loadUrl(QUrl(site.origin() + QLatin1Char('/')));
            } else {
                runJs(*view, QStringLiteral("location.href = '%1/'").arg(site.origin()));
            }
            const QString complete = QString::number(site.serverPort()) + QLatin1String("complete");
            if (!QTest::qWaitFor([&]() {
                    return runJs(*view, QStringLiteral("location.port + document.readyState")) == complete && view->loaded();
                }, 10000)) {
                say(QStringLiteral("round %1 is not over: page %2, %3").arg(round)
                        .arg(runJs(*view, QStringLiteral("location.href + document.readyState")),
                             view->loaded() ? QStringLiteral("loaded") : QStringLiteral("not loaded")));
                QFAIL("the page did not load");
            }
            QTest::qWait(250);
            view->postMessageToJavaScript(QStringLiteral("hello"));
            ++outcomes[runJs(*view, QStringLiteral("'scripts ran ' + window.__runs + ', message '"
                                                   "+ (document.documentElement.dataset.got ? 'arrived' : 'lost')"))];
        }
        QStringList text;
        for (auto outcome = outcomes.cbegin(); outcome != outcomes.cend(); ++outcome)
            text += QStringLiteral("%1 x [%2]").arg(outcome.value()).arg(outcome.key());
        say(QString::fromLatin1(QTest::currentDataTag()) + QStringLiteral(": ") + text.join(QStringLiteral(", "))
            + QStringLiteral(", in %1 s").arg(timer.elapsed() / 1000));
    }
};
