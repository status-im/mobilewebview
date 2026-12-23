#include <QMap>

// How often do the scripts run twice in one page, and does the page still get messages then?
class PastTheScript : public QObject
{
    Q_OBJECT

private slots:
    void scriptsRunTwice_data()
    {
        QTest::addColumn<bool>("list");
        QTest::addColumn<bool>("freshView");
        QTest::newRow("no list, first page of a view") << false << true;
        QTest::newRow("list, first page of a view") << true << true;
        QTest::newRow("no list, next page") << false << false;
        QTest::newRow("list, next page") << true << false;
    }

    void scriptsRunTwice()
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
            QVERIFY(QTest::qWaitFor([&]() {
                return runJs(*view, QStringLiteral("location.port + document.readyState"))
                    == QString::number(site.serverPort()) + QLatin1String("complete") && view->loaded();
            }, 10000));
            QTest::qWait(250);
            view->postMessageToJavaScript(QStringLiteral("hello"));
            ++outcomes[runJs(*view, QStringLiteral("'scripts ran ' + window.__runs + ', message '"
                                                   "+ (document.documentElement.dataset.got ? 'arrived' : 'lost')"))];
        }
        QStringList text;
        for (auto outcome = outcomes.cbegin(); outcome != outcomes.cend(); ++outcome)
            text += QStringLiteral("%1 x [%2]").arg(outcome.value()).arg(outcome.key());
        qInfo().noquote() << "RESULT" << text.join(QStringLiteral(", "));
    }
};
