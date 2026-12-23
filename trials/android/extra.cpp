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
                     "{invokeKey: 'guess', data: 'frame: ' + (window.qt ? 'bridge' : 'no bridge')})), 100)</script>";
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

    void whileAPageArrives()
    {
        Site listed;
        Site other;
        other.page = "<!doctype html><body><script>let n = 0; const call = () => NativeBridge.postMessage("
                     "JSON.stringify({invokeKey: 'guess', data: 'other ' + (++n)})); call(); setInterval(call, 1)</script>";
        QQuickWindow window;
        MobileWebViewBackend view;
        attachToWindow(view, window);
        view.installMessageBridge(QStringLiteral("qt"), {listed.origin()}, QStringLiteral("key"));
        QSignalSpy messages(&view, &MobileWebViewBackend::webMessageReceived);
        QStringList heard;
        for (int round = 0; round < 10; ++round) {
            view.loadUrl(QUrl(listed.origin() + QLatin1Char('/')));
            QVERIFY(QTest::qWaitFor([&]() { return view.url().port() == listed.serverPort() && view.loaded(); }, 10000));
            messages.clear();
            runJs(view, QStringLiteral("location.href = '%1/'").arg(other.origin()));
            QVERIFY(QTest::qWaitFor([&]() { return view.url().port() == other.serverPort() && view.loaded(); }, 10000));
            QTest::qWait(200);
            heard += QString::number(messages.count());
        }
        qInfo().noquote() << "RESULT calls of a page off the list that got through, per visit:" << heard.join(QLatin1Char(' '));
    }
};
