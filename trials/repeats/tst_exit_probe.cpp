#include "enginetest.h"

#include <QElapsedTimer>

#include <cstdio>
#include <memory>
#include <vector>

using namespace EngineTesting;

/// One run of an app that reads the cookies of the run before in each of several Storage
/// Profiles, writes new ones and quits at once. exits.py starts it over and over.
class ExitProbe : public EngineTest
{
    Q_OBJECT

private slots:
    void cookiesOutliveTheApp();
};

void ExitProbe::cookiesOutliveTheApp()
{
    const int profiles = qEnvironmentVariableIntValue("PROFILES");
    const int shown = qEnvironmentVariableIntValue("SHOWN");
    const QString expected = qEnvironmentVariable("EXPECT");
    const QString written = QStringLiteral("kept=") + qEnvironmentVariable("WRITE");
    PageServer server;
    server.setPage("/", "<title>page</title>", "Cache-Control: no-store\r\n");
    QQuickWindow window;
    QElapsedTimer clock;
    clock.start();
    qint64 firstMs = 0;
    std::vector<std::unique_ptr<MobileWebViewBackend>> views;
    for (int i = 0; i < profiles; ++i) {
        views.push_back(std::make_unique<MobileWebViewBackend>());
        views.back()->setStorageName(QStringLiteral("exit%1").arg(i));
        attachToWindow(*views.back(), window);
        QVERIFY(loadUrl(*views.back(), server.url("/")));
        if (!firstMs)
            firstMs = clock.elapsed();
        const QString found = runJs(*views.back(), QStringLiteral("document.cookie || '-'"));
        if (!expected.isEmpty() && found != QStringLiteral("kept=") + expected)
            std::printf("LOST profile %d: %s in place of %s\n", i, qPrintable(found), qPrintable(expected));
    }
    for (const auto &view : views)
        QCOMPARE(runJs(*view, QStringLiteral("document.cookie = '%1; max-age=86400'; document.cookie").arg(written)), written);
    std::printf("WRITTEN first view %lld ms, all %lld ms\n", firstMs, clock.elapsed());
    std::fflush(stdout);
    std::getchar(); // exits.py looks at the processes
    views.resize(shown);
}

QTEST_MAIN(ExitProbe)
#include "tst_exit_probe.moc"
