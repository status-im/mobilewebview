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
        around.inner = loud.page;
        around.page = "<!doctype html><iframe src='/inner'></iframe>";
        say(QStringLiteral("audio of a frame of the same site: ") + seen(plays(around, true)));
        say(QStringLiteral("silence after it: ") + seen(plays(silent, false)));
    }

    // Pages that leave for another site sooner or later, some before they are drawn. Every one should
    // run the scripts once, after it has begun, and be heard once.
    void hurry()
    {
        const int hops = 243; // Each pause from 0 to 242 ms once.
        Site site;
        site.bodyAfterMs = 40;
        site.page = "<!doctype html><body>page<script>"
                    "const [left, next, stay] = location.search.slice(1).split(',');"
                    "const leave = () => {"
                    "  if (!window.qt) return setTimeout(leave, 5);"
                    "  qt.webChannelTransport.send(left + ' ' + window.__runs + (window.__rootless ? ' too early' : ''));"
                    "  if (left > 0) location.href = `${next}/?${[left - 1, origin, (stay * 7 + 13) % 243]}`;"
                    "};"
                    "setTimeout(leave, stay);</script>";
        QQuickWindow window;
        MobileWebViewBackend view;
        view.setUserScripts({QStringLiteral(":/first.js")});
        attachToWindow(view, window);
        QMap<QString, int> heard; // How many times each page was, by "<its number> <runs of the scripts>".
        QString last;
        connect(&view, &MobileWebViewBackend::webMessageReceived, &view, [&](const QString &message) {
            last = QJsonDocument::fromJson(message.toUtf8()).object().value(QStringLiteral("data")).toString();
            ++heard[last];
        });
        QElapsedTimer timer;
        timer.start();
        view.loadUrl(QUrl(site.origin() + QStringLiteral("/?%1,http://localhost:%2,0").arg(hops).arg(site.serverPort())));
        const bool over = QTest::qWaitFor([&]() { return last.startsWith(QLatin1String("0 ")); }, 150000);
        QTest::qWait(200);
        QMap<QString, int> outcomes;
        bool good = over && heard.size() == hops + 1;
        for (auto page = heard.cbegin(); page != heard.cend(); ++page) {
            const QString runs = page.key().section(QLatin1Char(' '), 1);
            ++outcomes[QStringLiteral("scripts ran %1, heard %2").arg(runs).arg(page.value())];
            // Where the scripts cannot start with the page, they come when they come, one after another.
            const bool once = runs == QLatin1String("1")
                || (api < 31 && (runs == QLatin1String("1 too early") || runs.startsWith(QLatin1String("undefined"))));
            good = good && once && page.value() == 1;
        }
        QStringList text;
        for (auto outcome = outcomes.cbegin(); outcome != outcomes.cend(); ++outcome)
            text += QStringLiteral("%1 x [%2]").arg(outcome.value()).arg(outcome.key());
        say(QStringLiteral("in a hurry, %1 pages of %2 heard: %3, in %4 s%5").arg(heard.size()).arg(hops + 1)
                .arg(text.join(QStringLiteral(", "))).arg(timer.elapsed() / 1000)
                .arg(over ? QString() : QStringLiteral(", NOT over, the last one is %1").arg(last)));
        QVERIFY(good);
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
        QScopedPointer<MobileWebViewBackend> view;
        QElapsedTimer timer;
        timer.start();
        for (int round = 0; round < 40; ++round) {
            const Site &site = round % 2 ? second : first;
            if (freshView || !view) {
                view.reset();
                view.reset(new MobileWebViewBackend);
                view->setUserScripts({QStringLiteral(":/first.js")});
                attachToWindow(*view, theWindow());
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
