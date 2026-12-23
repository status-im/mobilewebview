#include "enginetest.h"

#include <QElapsedTimer>
#include <QFile>

#include <algorithm>

using namespace EngineTesting;

/// How long an incognito page takes to load while another incognito view closes.
class PrivateProbe : public EngineTest
{
    Q_OBJECT

private slots:
    void closing_data();
    void closing();
};

void PrivateProbe::closing_data()
{
    QTest::addColumn<bool>("fromServer");
    QTest::addColumn<int>("closeAfterMs");
    for (const bool fromServer : {false, true}) {
        for (const int ms : {-1, 0, 100, 250, 500, 1000})
            QTest::addRow("%s, %d", fromServer ? "server" : "html", ms) << fromServer << ms;
    }
}

void PrivateProbe::closing()
{
    QFETCH(bool, fromServer);
    QFETCH(int, closeAfterMs);
    QFile file(qEnvironmentVariable("PAGE"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray html = file.readAll();
    PageServer server;
    server.setPage("/", html);
    const auto start = [&](MobileWebViewBackend &view) {
        if (fromServer)
            view.loadUrl(server.url("/"));
        else
            view.loadHtml(QString::fromUtf8(html), QUrl(QStringLiteral("https://storage-test.local/")));
    };

    QQuickWindow window;
    MobileWebViewBackend stays;
    attachToWindow(stays, window);
    start(stays);
    QVERIFY(waitForLoaded(stays));
    QList<qint64> times;
    for (int i = 0; i < 8; ++i) {
        auto first = std::make_unique<MobileWebViewBackend>();
        first->setOffTheRecord(true);
        attachToWindow(*first, window);
        start(*first);
        QVERIFY(QTest::qWaitFor([&]() { return first->loaded(); }, 120000));
        if (closeAfterMs == 0)
            first.reset();
        MobileWebViewBackend second;
        second.setOffTheRecord(true);
        attachToWindow(second, window);
        QElapsedTimer timer;
        timer.start();
        start(second);
        if (closeAfterMs > 0)
            QTimer::singleShot(closeAfterMs, &second, [&first]() { first.reset(); });
        QTest::qWaitFor([&]() { return second.loaded(); }, 120000);
        times.append(timer.elapsed());
        QTest::qWait(1000);
    }
    std::sort(times.begin(), times.end());
    QStringList all;
    for (const qint64 time : times)
        all.append(QString::number(time));
    qWarning("PRIVATE %s ms: %s", QTest::currentDataTag(), qPrintable(all.join(QLatin1Char(' '))));
}

QTEST_MAIN(PrivateProbe)
#include "tst_private_probe.moc"
