
// Cases nobody has promised anything about yet: what happens?

static void tell(const QString &text) { qInfo().noquote() << "TELLS" << text; }

#ifdef Q_OS_ANDROID
#include <QtCore/qcoreapplication_platform.h>
#include <android/log.h>
static void mark(const QString &text) { __android_log_print(ANDROID_LOG_INFO, "LIVE", "SAYS CASE %s", qPrintable(text)); }
// For 40 ms the app does something else on the thread WebView needs as well.
static bool keepBusy()
{
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([]() { QThread::msleep(40); });
    return true;
}
#else
static void mark(const QString &text) { qInfo().noquote() << "SAYS CASE" << text; }
static bool keepBusy() { return false; }
#endif

// The host waits for a page, and the page on show goes to another one by itself. WebView then drops
// one of the two loads, and the next page never opens.
void CLASS::whatWhenThePageAsksAsWell()
{
    constexpr int rounds = 60;
    int followed = 0, back = 0;
    for (int round = 1; round <= rounds; ++round) {
        OriginServer first;
        OriginServer second(QStringLiteral("localhost"));
        OriginServer third;
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        Host app(backend);
        app.mayMissCalls = true;
        mark(QStringLiteral("asks as well %1").arg(round));
        backend.loadUrl(first.url());
        if (!app.servesPage(1)) {
            tell(QStringLiteral("asks as well %1: the first page is not heard: %2").arg(QString::number(round), app.state()));
            continue;
        }
        backend.loadUrl(QUrl(second.origin() + QStringLiteral("/never")));
        if (!waitFor([&]() { return second.requests > 0; })) {
            tell(QStringLiteral("asks as well %1: the app's page is not asked for").arg(round));
            continue;
        }
        runJs(backend, QStringLiteral("location.href = '%1/never'").arg(third.origin()));
        if (!waitFor([&]() { return third.requests > 0; }, 700))
            continue;
        ++followed;
        if (waitFor([&]() { return backend.url() == first.url(); }, 4000)) {
            ++back;
            continue;
        }
        const QString stuck = backend.url().toString();
        third.answerTheRest();
        const bool then = waitFor([&]() { return backend.url() == first.url(); }, 3000);
        tell(QStringLiteral("asks as well %1: url stays at %2, the page is at %3; once the page's own load has ended without a page url is %4")
                 .arg(QString::number(round), stuck == second.origin() + QStringLiteral("/never") ? QStringLiteral("the app's page") : stuck,
                      runJs(backend, QStringLiteral("location.href")), then ? QStringLiteral("back") : backend.url().toString()));
    }
    tell(QStringLiteral("the page asks as well: WebView has followed the page in %1 of %2 rounds, url went back in %3 of them")
             .arg(followed).arg(rounds).arg(back));
}

// The host asks for the next page as soon as one has loaded.
void CLASS::whatWhenTheHostGoesOnAtOnce()
{
    constexpr int rounds = 100;
    int asked = 0;
    for (int round = 1; round <= rounds; ++round) {
        OriginServer first;
        OriginServer second(QStringLiteral("localhost"));
        QQuickWindow window;
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        int loads = 0, connections = 0;
        connect(&second, &QTcpServer::newConnection, &backend, [&]() { ++connections; });
        const QUrl next(second.origin() + QStringLiteral("/never"));
        connect(&backend, &MobileWebViewBackend::loadedChanged, &backend, [&]() {
            if (backend.loaded()) {
                ++loads;
                backend.loadUrl(next);
            }
        });
        mark(QStringLiteral("goes on at once %1").arg(round));
        backend.loadUrl(first.url());
        if (waitFor([&]() { return second.requests > 0; }, 5000)) {
            ++asked;
            continue;
        }
        const QString before = QStringLiteral("loads %1, connections %2, loading %3, url %4").arg(loads).arg(connections)
                                   .arg(backend.loading()).arg(backend.url() == next ? QStringLiteral("the next page") : backend.url().toString());
        const bool late = waitFor([&]() { return second.requests > 0; }, 10000);
        tell(QStringLiteral("goes on at once %1: not asked for in 5 s, %2; the page is at %3, %4")
                 .arg(QString::number(round), before, runJs(backend, QStringLiteral("location.href")),
                      late ? QStringLiteral("asked for in 10 s more") : QStringLiteral("nor in 10 s more")));
    }
    tell(QStringLiteral("the app goes on at once: the next page is asked for in %1 of %2 rounds").arg(asked).arg(rounds));
}
