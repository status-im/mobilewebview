#include "enginetest.h"

#include <QDir>
#include <QStandardPaths>

using namespace EngineTesting;

/// How long after a private view has closed the next one with its name still finds its data.
class WindowProbe : public EngineTest
{
    Q_OBJECT

private slots:
    void dataOfTheClosedView_data();
    void dataOfTheClosedView();
};

namespace {

QString busyScript(const QByteArray &kind)
{
    if (kind == "hung")
        return QStringLiteral("setTimeout(() => { for (;;); }, 1); 1");
    if (kind == "workers")
        return QStringLiteral("for (let i = 0; i < 4; ++i) new Worker(URL.createObjectURL(new Blob(['for(;;);']))); 1");
    if (kind == "unload")
        return QStringLiteral("const busy = () => { const end = Date.now() + 5000; while (Date.now() < end); };"
                              "addEventListener('pagehide', busy); addEventListener('unload', busy); 1");
    return QStringLiteral("1");
}

int privateFolders()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/WebView2/EBWebView"))
        .entryList({QStringLiteral("WV2Profile_otr-*")}, QDir::Dirs).size();
}

const QString kRead = QStringLiteral(
    "(localStorage.kept || '-') + ' ' + (sessionStorage.kept || '-') + ' ' + (document.cookie || '-')");

} // namespace

void WindowProbe::dataOfTheClosedView_data()
{
    QTest::addColumn<QByteArray>("kind");
    QTest::addColumn<bool>("sameItem");
    QTest::addColumn<int>("pauseMs");
    const QStringList pauses = qEnvironmentVariable("PAUSES", QStringLiteral("0,5,20,50,100,200,500,1000")).split(QLatin1Char(','));
    for (const QByteArray kind : {"plain", "hung", "workers", "unload", "service worker"}) {
        for (const bool sameItem : {true, false}) {
            for (const QString &ms : pauses)
                QTest::addRow("%s, %s, %s", kind.constData(), sameItem ? "same item" : "new item", qPrintable(ms))
                    << kind << sameItem << ms.toInt();
        }
    }
}

void WindowProbe::dataOfTheClosedView()
{
    QFETCH(QByteArray, kind);
    QFETCH(bool, sameItem);
    QFETCH(int, pauseMs);
    const int rounds = qEnvironmentVariableIntValue("ROUNDS");
    PageServer server;
    server.setPage("/", "<title>page</title>", "Cache-Control: no-store\r\n");
    server.setPage("/worker", "<title>worker</title><script>navigator.serviceWorker.register('/sw.js')"
                              ".then(() => navigator.serviceWorker.ready).then(() => { document.title = 'ready'; })</script>");
    server.setPage("/sw.js", "onfetch = e => { for (const end = Date.now() + 3000; Date.now() < end;); };",
                   "Content-Type: text/javascript\r\n");
    QQuickWindow window;
    MobileWebViewBackend stays;
    attachToWindow(stays, window);
    QVERIFY(loadUrl(stays, server.url("/")));

    int found = 0, failed = 0;
    QString example;
    for (int i = 0; i < rounds; ++i) {
        auto view = std::make_unique<MobileWebViewBackend>();
        view->setOffTheRecord(true);
        attachToWindow(*view, window);
        bool ok = true;
        if (kind == "service worker")
            ok = loadUrl(*view, server.url("/worker")) && QTest::qWaitFor([&]() { return view->title() == QLatin1String("ready"); }, 20000);
        ok = ok && loadUrl(*view, server.url("/"));
        const QString secret = QStringLiteral("secret%1").arg(i);
        ok = ok && !runJs(*view, QStringLiteral("localStorage.kept = sessionStorage.kept = '%1'; document.cookie = 'kept=%1'; 'ok'").arg(secret)).isEmpty();
        if (kind != "plain")
            view->runJavaScript(busyScript(kind));
        QTest::qWait(kind == "plain" ? 0 : 100);

        if (sameItem) {
            view->setOffTheRecord(false);
            if (pauseMs)
                QTest::qWait(pauseMs);
            view->setOffTheRecord(true);
            ok = ok && waitForLoaded(*view);
        } else {
            view.reset();
            if (pauseMs)
                QTest::qWait(pauseMs);
            view = std::make_unique<MobileWebViewBackend>();
            view->setOffTheRecord(true);
            attachToWindow(*view, window);
            ok = ok && loadUrl(*view, server.url("/"));
        }
        if (!ok) {
            ++failed;
            continue;
        }
        const QString left = runJs(*view, kRead);
        if (left != QLatin1String("- - -")) {
            ++found;
            example = left;
        }
    }
    qWarning("WINDOW %s ms: %d of %d found something, %d failed; private folders %d %s",
             QTest::currentDataTag(), found, rounds, failed, privateFolders(), qPrintable(example));
}

QTEST_MAIN(WindowProbe)
#include "tst_private_window.moc"
