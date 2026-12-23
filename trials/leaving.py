"""Adds a measurement to the live tests: how long does a page take to leave for another host?"""
import pathlib

file = pathlib.Path('mobilewebview/tests/tst_mobilewebview_e2e.mm')
text = file.read_text()
for old, new in (
        ('    void bridgeRoundtripSmoke();\n', '    void bridgeRoundtripSmoke();\n    void leaving();\n'),
        ('void MobileWebViewE2ETest::bridgeRoundtripSmoke()\n', r'''
#include <QElapsedTimer>
#import <Foundation/Foundation.h>
void MobileWebViewE2ETest::leaving()
{
    const std::pair<const char *, const char *> ways[] = {
        {"click", "Object.assign(document.createElement('a'), { href: '%1' }).click()"},
        {"replace", "location.replace('%1')"},
        {"href", "location.href = '%1'"},
        {"href by the page", "document.documentElement.append(Object.assign(document.createElement('script'),"
                             " { textContent: \"location.href = '%1'\" }))"},
        {"app", nullptr},
        {"app, html", nullptr},
    };
    for (int round = 0; round < 3; ++round) {
        for (const char *before : {"/", "/silent"}) {
            for (const char *host : {"127.0.0.1", "localhost"}) {
                for (const auto &[way, script] : ways) {
                    OriginServer first;
                    OriginServer second(QString::fromLatin1(host));
                    QQuickWindow window;
                    MobileWebViewBackend backend;
                    attachToWindow(backend, window);
                    Host app(backend);
                    QElapsedTimer timer;
                    timer.start();
                    backend.loadUrl(QUrl(first.origin() + QLatin1String(before)));
                    const bool started = QTest::qWaitFor([&]() { return backend.loaded(); }, 40000);
                    const qint64 opened = timer.restart();
                    NSLog(@"MARK %d %s %s %s", round, before, host, way);
                    if (script)
                        backend.runJavaScript(QString::fromLatin1(script).arg(second.url().toString()));
                    else if (qstrcmp(way, "app") == 0)
                        backend.loadUrl(second.url());
                    else
                        backend.loadHtml(QString::fromUtf8(OriginServer::page()), second.url());
                    const bool html = qstrcmp(way, "app, html") == 0;
                    const bool asked = html || QTest::qWaitFor([&]() { return second.requests > 0; }, 40000);
                    const qint64 askedAfter = timer.elapsed();
                    const bool came = QTest::qWaitFor([&]() {
                        return runJs(backend, QStringLiteral("location.origin")) == second.origin(); }, 40000);
                    printf("RESULT %d from %-8s to %-10s %-17s first page %5lld ms (%d), requested %5lld ms (%d), on show %5lld ms (%d)\n",
                           round, before, host, way, opened, started, askedAfter, asked, timer.elapsed(), came);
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
