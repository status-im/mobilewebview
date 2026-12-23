"""Adds a measurement to the live tests: how long does a calling page take to leave for another host?"""
import pathlib

file = pathlib.Path('mobilewebview/tests/tst_mobilewebview_e2e.mm')
text = file.read_text()
for old, new in (
        ('    void bridgeRoundtripSmoke();\n', '    void bridgeRoundtripSmoke();\n    void leaving();\n'),
        ('void MobileWebViewE2ETest::bridgeRoundtripSmoke()\n', r'''
#include <QElapsedTimer>
#import <Foundation/Foundation.h>
static bool waits(bool running, const std::function<bool()> &done, int timeout)
{
    if (!running)
        return QTest::qWaitFor(done, timeout);
    QDeadlineTimer deadline(timeout);
    while (!done()) {
        if (deadline.hasExpired())
            return false;
        QTestEventLoop().enterLoopMSecs(10);
    }
    return true;
}

void MobileWebViewE2ETest::leaving()
{
    for (int round = 0; round < 4; ++round) {
        for (const char *before : {"/", "/silent"}) {
            for (const char *host : {"127.0.0.1", "localhost"}) {
                for (bool running : {false, true}) {
                    OriginServer first;
                    OriginServer second(QString::fromLatin1(host));
                    QQuickWindow window;
                    MobileWebViewBackend backend;
                    attachToWindow(backend, window);
                    Host app(backend);
                    QElapsedTimer timer;
                    timer.start();
                    backend.loadUrl(QUrl(first.origin() + QLatin1String(before)));
                    const bool started = waits(running, [&]() { return backend.loaded(); }, 20000);
                    const qint64 opened = timer.restart();
                    const char *loop = running ? "running" : "polled";
                    NSLog(@"MARK %d %s %s %s", round, before, host, loop);
                    backend.runJavaScript(QStringLiteral("location.href = '%1'").arg(second.url().toString()));
                    const bool asked = waits(running, [&]() { return second.requests > 0; }, 20000);
                    const qint64 askedAfter = timer.elapsed();
                    const bool came = waits(running, [&]() { return backend.url() == second.url() && backend.loaded(); }, 20000);
                    printf("RESULT %d from %-8s to %-10s %-8s first page %5lld ms (%d), requested %5lld ms (%d), loaded %5lld ms (%d)\n",
                           round, before, host, loop, opened, started, askedAfter, asked, timer.elapsed(), came);
                    fflush(stdout);
                }
            }
        }
    }
    NSLog(@"MARK end");
}

void MobileWebViewE2ETest::bridgeRoundtripSmoke()
''')):
    assert text.count(old) == 1, old
    text = text.replace(old, new)
file.write_text(text)
