#include "enginetest.h"

#include <QElapsedTimer>

#include <algorithm>

using namespace EngineTesting;

/// Whether a page in a private profile that is taken again finds something of the page before.
class PoolProbe : public EngineTest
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
  await (await fetch('/cached.js')).text();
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
  await (await fetch('/cached.js')).text();
  document.title = left.length ? 'left ' + left.join(', ') : 'left nothing';
})().catch(e => { document.title = 'failed ' + e; }); 1
)");

} // namespace

void PoolProbe::nothingIsLeft_data()
{
    QTest::addColumn<int>("pauseMs");
    for (const int ms : {1, 30, 100, 300, 1000, 3000})
        QTest::addRow("%d", ms) << ms;
}

void PoolProbe::nothingIsLeft()
{
    QFETCH(int, pauseMs);
    constexpr int kRounds = 40;
    PageServer server;
    server.setPage("/write", "<title>write</title>", "Set-Cookie: kept=1; Max-Age=1000\r\nSet-Cookie: session=1\r\n");
    server.setPage("/read", "<title>read</title>");
    server.setPage("/cached.js", "1", "Content-Type: text/javascript\r\nCache-Control: max-age=1000\r\n");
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
            qWarning("POOL round %d: the first page did not load", i);
            continue;
        }
        first->runJavaScript(kWrite);
        QTest::qWaitFor([&]() { return first->title() != QLatin1String("write"); }, 20000);
        if (first->title() != QLatin1String("written")) {
            ++failed;
            qWarning("POOL round %d: %s", i, qPrintable(first->title()));
        }
        first.reset();
        QTest::qWait(pauseMs);

        MobileWebViewBackend second;
        second.setOffTheRecord(true);
        attachToWindow(second, window);
        const int asked = server.requestCount("/cached.js");
        QElapsedTimer timer;
        timer.start();
        if (!loadUrl(second, server.url("/read"))) {
            ++failed;
            qWarning("POOL round %d: the second page did not load", i);
            continue;
        }
        times.append(timer.elapsed());
        const QByteArray sent = server.lastHeader("/read", "cookie");
        second.runJavaScript(kRead);
        QTest::qWaitFor([&]() { return second.title() != QLatin1String("read"); }, 20000);
        QString left = second.title();
        if (!sent.isEmpty())
            left += QStringLiteral("; sent ") + QString::fromLatin1(sent);
        if (server.requestCount("/cached.js") == asked)
            left += QStringLiteral("; from the cache");
        if (left != QLatin1String("left nothing")) {
            ++bad;
            qWarning("POOL round %d: %s", i, qPrintable(left));
        }
    }
    std::sort(times.begin(), times.end());
    qWarning("POOL pause %d ms: %d of %d found something, %d failed; loads: median %lld ms, longest %lld ms",
             pauseMs, bad, kRounds, failed, times.value(times.size() / 2), times.isEmpty() ? 0 : times.last());
}

QTEST_MAIN(PoolProbe)
#include "tst_private_pool.moc"
