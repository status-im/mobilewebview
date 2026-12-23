
// The app opens each page 0 to 242 ms after the one before it was first heard: by its address, once
// more, or going back. Every page should run the scripts once, and be heard once.
class AppInAHurry : public QObject
{
    Q_OBJECT

private slots:
    void opens_data()
    {
        QTest::addColumn<int>("bodyAfterMs");
        QTest::newRow("the body comes with the headers") << 0;
        QTest::newRow("the body comes 150 ms later") << 150;
    }

    void opens()
    {
        QFETCH(int, bodyAfterMs);
        const int openings = 243; // Each pause once.
        Site site;
        site.bodyAfterMs = bodyAfterMs;
        site.page = "<!doctype html><body>page<script>let said = 0;"
                    "const say = () => { if (!window.qt) return;"
                    "qt.webChannelTransport.send([performance.timeOrigin, window.__runs + '+' + window.__pageRuns, ++said].join(' '));"
                    "document.documentElement.dataset.said = said; };"
                    "say(); setInterval(say, 5);</script>";
        MobileWebViewBackend view;
        QTemporaryDir dir;
        view.setUserScripts({
            userScript(dir, QStringLiteral("everywhere.js"), "window.__runs = (window.__runs || 0) + 1;", true),
            userScript(dir, QStringLiteral("page.js"), "window.__pageRuns = (window.__pageRuns || 0) + 1;", false),
        });
        attachToWindow(view, theWindow());

        struct Page { QString way; QString runs; int last = 0; bool twice = false; };
        QMap<QString, Page> pages;
        int opened = 0, silent = 0;
        QString way;
        QTimer patience;
        patience.setInterval(5000);
        const auto open = [&]() {
            if (opened == openings)
                return;
            ++opened;
            patience.start();
            if (opened % 4 == 3) {
                way = QStringLiteral("once more");
                view.reload();
            } else if (opened % 4 == 0) {
                way = QStringLiteral("going back");
                view.goBack();
            } else {
                way = QStringLiteral("by address");
                view.loadUrl(QUrl(QStringLiteral("http://%1:%2/?%3")
                                      .arg(opened % 2 ? QStringLiteral("localhost") : QStringLiteral("127.0.0.1"))
                                      .arg(site.serverPort()).arg(opened)));
            }
        };
        connect(&patience, &QTimer::timeout, &view, [&]() { ++silent; open(); });
        connect(&view, &MobileWebViewBackend::webMessageReceived, &view, [&](const QString &message) {
            const QStringList said = QJsonDocument::fromJson(message.toUtf8()).object()
                                         .value(QStringLiteral("data")).toString().split(QLatin1Char(' '));
            if (said.size() != 3)
                return;
            Page &page = pages[said[0]];
            if (page.last == 0) {
                page.way = way;
                patience.stop();
                QTimer::singleShot((opened * 7 + 13) % 243, &view, open);
            }
            page.runs = said[1];
            page.twice = page.twice || said[2].toInt() == page.last;
            page.last = said[2].toInt();
        });
        QElapsedTimer timer;
        timer.start();
        open();
        const bool over = QTest::qWaitFor([&]() { return pages.size() + silent == openings; }, 240000);
        QTest::qWait(400);

        QMap<QString, int> outcomes;
        int bad = silent;
        for (const Page &page : std::as_const(pages)) {
            const bool good = page.runs == QLatin1String("1+1") && !page.twice;
            bad += !good;
            ++outcomes[good ? QStringLiteral("fine")
                            : QStringLiteral("%1: scripts ran %2, heard %3").arg(page.way).arg(page.runs)
                                  .arg(page.twice ? QStringLiteral("twice") : QStringLiteral("once"))];
        }
        QStringList text;
        for (auto outcome = outcomes.cbegin(); outcome != outcomes.cend(); ++outcome)
            text += QStringLiteral("%1 x [%2]").arg(outcome.value()).arg(outcome.key());
        say(QStringLiteral("the app in a hurry, %1: %2 of %3 pages bad, %4, %5 not heard, in %6 s%7")
                .arg(QString::fromLatin1(QTest::currentDataTag())).arg(bad).arg(pages.size())
                .arg(text.join(QStringLiteral(", "))).arg(silent).arg(timer.elapsed() / 1000)
                .arg(over ? QString() : QStringLiteral(", NOT over")));
        QVERIFY(over && bad == 0);
    }
};
