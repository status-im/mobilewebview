#include "enginetest.h"

#include <QDir>
#include <QStandardPaths>

#include <algorithm>

using namespace EngineTesting;

/// Whether the next private view finds something of a page that the engine cannot end at once.
class BusyProbe : public EngineTest
{
    Q_OBJECT

private slots:
    void nothingIsLeft_data();
    void nothingIsLeft();
};

namespace {

const QString kWrite = QStringLiteral(R"(
(async () => {
  localStorage.kept = 'yes'; sessionStorage.kept = 'yes'; document.cookie = 'js=1';
  await new Promise((ok, no) => {
    const r = indexedDB.open('kept');
    r.onupgradeneeded = () => r.result.createObjectStore('s');
    r.onsuccess = () => { r.result.close(); ok(); };
    r.onerror = () => no(r.error);
  });
  const c = await caches.open('kept');
  await c.put('/x', new Response('x'));
  if (KIND === 'service worker') {
    await navigator.serviceWorker.register('/sw.js');
    await navigator.serviceWorker.ready;
  }
  document.title = 'written';
})().catch(e => { document.title = 'failed ' + e; }); 1
)");

const QString kRead = QStringLiteral(R"(
(async () => {
  const left = [];
  if (localStorage.kept) left.push('localStorage');
  if (sessionStorage.kept) left.push('sessionStorage');
  if (document.cookie) left.push('cookie ' + document.cookie);
  if ((await indexedDB.databases()).length) left.push('indexedDB');
  if ((await caches.keys()).length) left.push('caches');
  if ((await navigator.serviceWorker.getRegistrations()).length) left.push('service worker');
  document.title = left.length ? 'left ' + left.join(', ') : 'left nothing';
})().catch(e => { document.title = 'failed ' + e; }); 1
)");

QString busyScript(const QByteArray &kind)
{
    if (kind == "hung")
        return QStringLiteral("setTimeout(() => { for (;;); }, 1); 1");
    if (kind == "worker")
        return QStringLiteral("for (let i = 0; i < 4; ++i) new Worker(URL.createObjectURL(new Blob(['for(;;);']))); 1");
    if (kind == "unload")
        return QStringLiteral("const busy = () => { const end = Date.now() + 5000; while (Date.now() < end); };"
                              "addEventListener('pagehide', busy); addEventListener('unload', busy); addEventListener('beforeunload', busy); 1");
    if (kind == "fetch")
        return QStringLiteral("for (let i = 0; i < 5; ++i) fetch('/never' + i, {keepalive: true}); 1");
    if (kind == "service worker")
        return QStringLiteral("navigator.serviceWorker.controller || 1; fetch('/slow'); 1");
    if (kind == "writes")
        return QStringLiteral("const r = indexedDB.open('big'); r.onupgradeneeded = () => r.result.createObjectStore('s');"
                              "r.onsuccess = () => { let n = 0; const go = () => { const t = r.result.transaction('s', 'readwrite');"
                              "t.objectStore('s').put(new Uint8Array(4000000), ++n % 10); t.oncomplete = go; }; go(); }; 1");
    return QStringLiteral("1");
}

int privateFolders()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/WebView2/EBWebView"))
        .entryList({QStringLiteral("WV2Profile_otr-*")}, QDir::Dirs).size();
}

} // namespace

void BusyProbe::nothingIsLeft_data()
{
    QTest::addColumn<QByteArray>("kind");
    QTest::addColumn<int>("pauseMs");
    for (const QByteArray kind : {"plain", "hung", "worker", "unload", "fetch", "service worker", "writes"}) {
        for (const int ms : {0, 200, 1000})
            QTest::addRow("%s, %d", kind.constData(), ms) << kind << ms;
    }
}

void BusyProbe::nothingIsLeft()
{
    QFETCH(QByteArray, kind);
    QFETCH(int, pauseMs);
    constexpr int kRounds = 15;
    PageServer server;
    server.setPage("/write", "<title>write</title>", "Set-Cookie: kept=1; Max-Age=1000\r\nSet-Cookie: session=1\r\n");
    server.setPage("/read", "<title>read</title>");
    server.setPage("/sw.js", "onfetch = e => { if (e.request.url.endsWith('/slow')) e.respondWith(new Promise(() => {})); for (const end = Date.now() + 3000; Date.now() < end;); };",
                   "Content-Type: text/javascript\r\n");
    QQuickWindow window;
    MobileWebViewBackend stays;
    attachToWindow(stays, window);
    QVERIFY(loadUrl(stays, server.url("/read")));

    int bad = 0, failed = 0;
    QList<qint64> times;
    for (int i = 0; i < kRounds; ++i) {
        auto first = std::make_unique<MobileWebViewBackend>();
        first->setOffTheRecord(true);
        attachToWindow(*first, window);
        if (!loadUrl(*first, server.url("/write"))) {
            ++failed;
            qWarning("BUSY round %d: the first page did not load", i);
            continue;
        }
        first->runJavaScript(QStringLiteral("const KIND = '%1';").arg(QString::fromLatin1(kind)) + kWrite);
        QTest::qWaitFor([&]() { return first->title() != QLatin1String("write"); }, 20000);
        if (first->title() != QLatin1String("written")) {
            ++failed;
            qWarning("BUSY round %d: %s", i, qPrintable(first->title()));
        }
        first->runJavaScript(busyScript(kind));
        QTest::qWait(150);
        first.reset();
        if (pauseMs)
            QTest::qWait(pauseMs);

        MobileWebViewBackend second;
        second.setOffTheRecord(true);
        attachToWindow(second, window);
        QElapsedTimer timer;
        timer.start();
        if (!loadUrl(second, server.url("/read"))) {
            ++failed;
            qWarning("BUSY round %d: the second page did not load", i);
            continue;
        }
        times.append(timer.elapsed());
        const QByteArray sent = server.lastHeader("/read", "cookie");
        second.runJavaScript(kRead);
        QTest::qWaitFor([&]() { return second.title() != QLatin1String("read"); }, 20000);
        QString left = second.title();
        if (!sent.isEmpty())
            left += QStringLiteral("; sent ") + QString::fromLatin1(sent);
        if (left != QLatin1String("left nothing")) {
            ++bad;
            qWarning("BUSY round %d: %s", i, qPrintable(left));
        }
    }
    std::sort(times.begin(), times.end());
    qWarning("BUSY %s ms: %d of %d found something, %d failed; loads: median %lld ms, longest %lld ms; private folders %d",
             QTest::currentDataTag(), bad, kRounds, failed, times.value(times.size() / 2), times.isEmpty() ? 0 : times.last(),
             privateFolders());
}

QTEST_MAIN(BusyProbe)
#include "tst_private_busy.moc"
