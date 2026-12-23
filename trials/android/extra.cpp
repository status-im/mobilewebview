#include <QMap>
#include <QRegularExpression>
#include <QCoreApplication>
#include <QThread>
#include <QTimer>

// Pages off the list that call the native bridge themselves, past qt.webChannelTransport.
class PastTheScript : public QObject
{
    Q_OBJECT

private slots:
    void foreignFrame()
    {
        Site listed;
        Site other;
        other.page = "<!doctype html><script>setInterval(() => NativeBridge.postMessage(JSON.stringify("
                     "{invokeKey: 'guess', data: 'frame: ' + (document.documentElement.dataset.sqBridgeReady ? 'bridge' : 'no bridge')})), 100)</script>";
        listed.page = "<!doctype html><body><iframe src='" + other.origin().toUtf8() + "/'></iframe>";
        QQuickWindow window;
        MobileWebViewBackend view;
        attachToWindow(view, window);
        view.installMessageBridge(QStringLiteral("qt"), {listed.origin()}, QStringLiteral("key"));
        QSignalSpy messages(&view, &MobileWebViewBackend::webMessageReceived);
        view.loadUrl(QUrl(listed.origin() + QLatin1Char('/')));
        QTRY_VERIFY_WITH_TIMEOUT(!messages.isEmpty(), 10000);
        qInfo().noquote() << "RESULT frame off the list" << messages.first();
        QVERIFY(messages.first().at(0).toString().contains(QStringLiteral("no bridge")));
    }

    // A message carries the address the view knew when the page called. Does it keep up when
    // the page calls as early as it can?
    void callsAtDocumentStart_data()
    {
        QTest::addColumn<bool>("list");
        QTest::addColumn<int>("uiThreadSleepsMs");
        QTest::newRow("list") << true << 0;
        QTest::newRow("list, busy UI thread") << true << 8;
        QTest::newRow("list, very busy UI thread") << true << 40;
        QTest::newRow("no list, very busy UI thread") << false << 40;
    }

    void callsAtDocumentStart()
    {
        QFETCH(bool, list);
        QFETCH(int, uiThreadSleepsMs);
        Site listed;
        Site other;
        QQuickWindow window;
        MobileWebViewBackend view;
        view.setUserScripts({QStringLiteral(":/first.js")});
        attachToWindow(view, window);
        if (list)
            view.installMessageBridge(QStringLiteral("qt"), {listed.origin()}, QStringLiteral("key"));
        QSignalSpy messages(&view, &MobileWebViewBackend::webMessageReceived);
        QTimer load;
        connect(&load, &QTimer::timeout, this, [uiThreadSleepsMs]() {
            QNativeInterface::QAndroidApplication::runOnAndroidMainThread([uiThreadSleepsMs]() {
                QThread::msleep(uiThreadSleepsMs);
                return QVariant();
            });
        });
        if (uiThreadSleepsMs)
            load.start(uiThreadSleepsMs + 4);

        const auto show = [&view](const Site &site) {
            runJs(view, QStringLiteral("location.href = '%1/'").arg(site.origin()));
            return QTest::qWaitFor([&]() {
                return runJs(view, QStringLiteral("location.port + document.readyState"))
                    == QString::number(site.serverPort()) + QLatin1String("complete");
            }, 10000);
        };
        // The runs of the script in one visit that were heard: "1", "1 2", or "none".
        const auto runs = [&messages](const char *kind, const Site &site) {
            QStringList found;
            const QRegularExpression call(QLatin1String(kind) + QString::number(site.serverPort())
                                          + QStringLiteral(" run (\\d+);"));
            for (const QList<QVariant> &message : std::as_const(messages)) {
                const auto match = call.match(message.at(0).toString());
                if (match.hasMatch())
                    found += match.captured(1);
            }
            return found.isEmpty() ? QStringLiteral("none") : found.join(QLatin1Char(' '));
        };
        const auto tally = [](const QStringList &visits) {
            QMap<QString, int> kinds;
            for (const QString &visit : visits)
                ++kinds[visit];
            QStringList text;
            for (auto kind = kinds.cbegin(); kind != kinds.cend(); ++kind)
                text += QStringLiteral("%1 x [%2]").arg(kind.value()).arg(kind.key());
            return text.join(QStringLiteral(", "));
        };

        view.loadUrl(QUrl(other.origin() + QLatin1Char('/')));
        QVERIFY(QTest::qWaitFor([&]() { return view.loaded(); }, 10000));
        const int visits = 25;
        QStringList bridged;
        QStringList directListed;
        QStringList directOther;
        for (int visit = 0; visit < visits; ++visit) {
            messages.clear();
            QVERIFY(show(listed));
            QTest::qWait(60);
            bridged += runs("bridged ", listed);
            directListed += runs("direct ", listed);
            messages.clear();
            QVERIFY(show(other));
            QTest::qWait(60);
            directOther += runs("direct ", other);
        }
        qInfo().noquote() << "RESULT listed page over the bridge:" << tally(bridged);
        qInfo().noquote() << "RESULT listed page directly:" << tally(directListed);
        qInfo().noquote() << "RESULT other page directly:" << tally(directOther);
    }
};
