#include "enginetest.h"

#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickView>
#include <QTemporaryDir>

using namespace EngineTesting;

/// The view in its window, its scripts and its pictures.
class ViewTest : public EngineTest
{
    Q_OBJECT

private slots:
    void scriptGivesItsResult_data();
    void scriptGivesItsResult();
    void booleanResultIsABoolean();
    void scriptThatFailsGivesTheError_data();
    void scriptThatFailsGivesTheError();
    void scriptActsForTheUser();
    void loadedPageHasSeenNoClick();
    void pageFillsTheItem();
    void pageStaysWhenTheItemMovesToAnotherWindow();
    void hiddenItemHidesThePage();
    void pageEndsWithItsView();
    void lastLoadWins();
    void htmlHasTheOriginOfItsAddress();
    void htmlNeedsNoAddress();
    void htmlTakesThePlaceOfThePageAtItsAddress_data();
    void htmlTakesThePlaceOfThePageAtItsAddress();
    void addressOfHtmlStillLeadsToTheServer();
    void htmlComesBeforeAServiceWorker();
    void htmlWinsOverTheLoadBefore_data();
    void htmlWinsOverTheLoadBefore();
    void reloadShowsTheHtmlAgain_data();
    void reloadShowsTheHtmlAgain();
    void errorPageOfTheServerIsShown();
    void hostScriptsRunBeforeThePage();
    void hostScriptsRunInFramesWhenAsked();
    void userAgentOverrideComesAndGoes();
    void snapshotShowsThePage();
    void snapshotShowsAHiddenView();
    void frozenViewThaws();
    void findStepsThroughTheMatches();
    void playingAudioFollowsThePage();
};

namespace {

QUrl writeScript(const QTemporaryDir &dir, const QString &name, const QByteArray &source)
{
    QFile file(dir.filePath(name));
    if (!file.open(QIODevice::WriteOnly) || file.write(source) != source.size())
        qFatal("cannot write %s", qPrintable(file.fileName()));
    return QUrl::fromLocalFile(file.fileName());
}

QString visibility(MobileWebViewBackend &backend)
{
    return runJs(backend, QStringLiteral("document.visibilityState"));
}

QString shownText(MobileWebViewBackend &backend)
{
    return runJs(backend, QStringLiteral("document.body.innerText.trim()"));
}

// The window has the QML engine that keeps the pictures.
QImage takeSnapshot(MobileWebViewBackend &backend, QQuickView &window)
{
    QSignalSpy ready(&backend, &MobileWebViewBackend::snapshotReady);
    backend.requestSnapshot();
    if (!ready.wait(kTimeoutMs) || !ready.at(0).at(1).toBool())
        return {};
    const QUrl url = ready.at(0).at(0).toUrl();
    auto *provider = static_cast<QQuickImageProvider *>(window.engine()->imageProvider(url.host()));
    QSize size;
    return provider ? provider->requestImage(url.path().mid(1), &size, QSize()) : QImage();
}

// A screen has its own colours.
bool isGreen(const QColor &color)
{
    return color.green() > 200 && color.red() < 60 && color.blue() < 60;
}

} // namespace

void ViewTest::scriptGivesItsResult_data()
{
    QTest::addColumn<QString>("script");
    QTest::addColumn<QVariant>("result");
    QTest::newRow("text") << "'one' + ' two'" << QVariant(QStringLiteral("one two"));
    QTest::newRow("empty text") << "''" << QVariant(QString());
    QTest::newRow("number") << "1 + 1" << QVariant(2.0);
    QTest::newRow("fraction") << "0.5" << QVariant(0.5);
    QTest::newRow("null") << "null" << QVariant();
    QTest::newRow("undefined") << "undefined" << QVariant();
    QTest::newRow("statement") << "var unused = 1;" << QVariant();
    QTest::newRow("array") << "[1, 'a', null]" << QVariant(QStringLiteral("[1,\"a\",null]"));
    QTest::newRow("object") << "({a: {b: true}})" << QVariant(QStringLiteral("{\"a\":{\"b\":true}}"));
}

void ViewTest::scriptGivesItsResult()
{
    QFETCH(QString, script);
    QFETCH(QVariant, result);
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "page");
    QVERIFY(loadUrl(backend, server.url("/")));

    QSignalSpy resultSpy(&backend, &MobileWebViewBackend::javaScriptResult);
    backend.runJavaScript(script);
    QVERIFY(resultSpy.wait(kTimeoutMs));
    QCOMPARE(resultSpy.at(0).at(1).toString(), QString());
    const QVariant actual = resultSpy.at(0).at(0).value<QVariant>();
    QCOMPARE(actual, result);
    QCOMPARE(actual.typeId(), result.typeId());
}

void ViewTest::booleanResultIsABoolean()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "page");
    QVERIFY(loadUrl(backend, server.url("/")));

    // QML would tell 1 from true.
    QCOMPARE(runJs(backend, QStringLiteral("1 < 2")), QStringLiteral("true"));
}

void ViewTest::scriptThatFailsGivesTheError_data()
{
    QTest::addColumn<QString>("script");
    QTest::newRow("exception") << "throw new Error('broken')";
    QTest::newRow("syntax") << "this is no script";
    QTest::newRow("function") << "(function() {})";
    QTest::newRow("thrown null") << "throw null";
    QTest::newRow("thrown empty text") << "throw ''";
}

void ViewTest::scriptThatFailsGivesTheError()
{
    QFETCH(QString, script);
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "page");
    QVERIFY(loadUrl(backend, server.url("/")));

    QSignalSpy resultSpy(&backend, &MobileWebViewBackend::javaScriptResult);
    backend.runJavaScript(script);
    QVERIFY(resultSpy.wait(kTimeoutMs));
    QVERIFY(!resultSpy.at(0).at(0).value<QVariant>().isValid());
    QVERIFY(!resultSpy.at(0).at(1).toString().isEmpty());
}

void ViewTest::scriptActsForTheUser()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "page");
    QVERIFY(loadUrl(backend, server.url("/")));

    // Without a click a page may not play sound or go to full screen.
    QCOMPARE(runJs(backend, QStringLiteral("String(navigator.userActivation.isActive)")), QStringLiteral("true"));
}

void ViewTest::loadedPageHasSeenNoClick()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "<script>onload = () => setTimeout(() => {"
                        "document.title = 'active: ' + navigator.userActivation.isActive;"
                        "window.open('/other') }, 700)</script>");
    QSignalSpy newWindow(&backend, &MobileWebViewBackend::newWindowRequested);
    QVERIFY(loadUrl(backend, server.url("/")));

    // The engine has run scripts of its own by then.
    QTRY_COMPARE_WITH_TIMEOUT(backend.title(), QStringLiteral("active: false"), kTimeoutMs);
    QTRY_COMPARE_WITH_TIMEOUT(newWindow.size(), 1, kTimeoutMs);
    QCOMPARE(newWindow.at(0).at(1).toBool(), false);
}

void ViewTest::pageFillsTheItem()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "page");
    QVERIFY(loadUrl(backend, server.url("/")));

    const QString size = QStringLiteral("innerWidth + 'x' + innerHeight");
    QTRY_COMPARE(runJs(backend, size), QStringLiteral("320x240"));
    backend.setSize(QSizeF(200, 100));
    QTRY_COMPARE(runJs(backend, size), QStringLiteral("200x100"));
}

void ViewTest::pageStaysWhenTheItemMovesToAnotherWindow()
{
    QQuickWindow first;
    QQuickWindow second;
    MobileWebViewBackend backend;
    attachToWindow(backend, first);
    PageServer server;
    server.setPage("/", "page");
    QVERIFY(loadUrl(backend, server.url("/")));
    runJs(backend, QStringLiteral("window.mark = 'kept'"));

    attachToWindow(backend, second);
    first.destroy();
    QTRY_COMPARE(runJs(backend, QStringLiteral("window.mark")), QStringLiteral("kept"));
    QCOMPARE(server.requestCount("/"), 1);

    // Out of every window and back.
    backend.setParentItem(nullptr);
    QTest::qWait(100);
    attachToWindow(backend, second);
    QCOMPARE(runJs(backend, QStringLiteral("window.mark")), QStringLiteral("kept"));
}

void ViewTest::hiddenItemHidesThePage()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "page");
    QVERIFY(loadUrl(backend, server.url("/")));

    // macOS calls a page hidden as well when another program covers its window.
    const QString shown = visibility(backend);
    backend.setVisible(false);
    QTRY_COMPARE(visibility(backend), QStringLiteral("hidden"));
    backend.setVisible(true);
    QTRY_COMPARE(visibility(backend), shown);
}

void ViewTest::pageEndsWithItsView()
{
    QQuickWindow window;
    PageServer server;
    server.setPage("/", "<script>setInterval(() => fetch('/still-here'), 100)</script>");
    server.setPage("/still-here", "");
    const auto count = [&server]() { return server.requestCount("/still-here"); };
    {
        MobileWebViewBackend backend;
        attachToWindow(backend, window);
        QVERIFY(loadUrl(backend, server.url("/")));
        QTRY_VERIFY(count() > 0);
    }
    const auto isQuiet = [&count]() {
        const int before = count();
        QTest::qWait(1000);
        return count() == before;
    };
    QTRY_VERIFY_WITH_TIMEOUT(isQuiet(), 5000);
}

void ViewTest::lastLoadWins()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/1", "one");
    server.setPage("/2", "two");
    QVERIFY(loadUrl(backend, server.url("/1")));

    backend.loadHtml(QStringLiteral("html"), server.url("/html"));
    backend.loadUrl(server.url("/1"));
    backend.loadUrl(server.url("/2"));
    QTRY_COMPARE_WITH_TIMEOUT(shownText(backend), QStringLiteral("two"), kTimeoutMs);
    QTRY_VERIFY(backend.loaded());
    QCOMPARE(backend.url(), server.url("/2"));
}

void ViewTest::htmlHasTheOriginOfItsAddress()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/app/page", "from the server");
    server.setPage("/app/data", "data");
    const QUrl address = server.url("/app/page");

    QVERIFY(loadHtml(backend, QStringLiteral(
        "<script>fetch('data').then(r => r.text()).then(t => document.title = t)</script>from the host"), address));
    QCOMPARE(shownText(backend), QStringLiteral("from the host"));
    QCOMPARE(runJs(backend, QStringLiteral("location.href")), address.toString());
    QCOMPARE(backend.url(), address);
    QTRY_COMPARE(backend.title(), QStringLiteral("data"));
    QCOMPARE(server.requestCount("/app/page"), 0);
}

void ViewTest::htmlNeedsNoAddress()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);

    QVERIFY(loadHtml(backend, QStringLiteral("from the host"), QUrl()));
    QCOMPARE(shownText(backend), QStringLiteral("from the host"));
}

void ViewTest::htmlTakesThePlaceOfThePageAtItsAddress_data()
{
    QTest::addColumn<QByteArray>("onShow");
    QTest::newRow("page") << QByteArray("/page");
    QTest::newRow("part of the page") << QByteArray("/page#part");
}

void ViewTest::htmlTakesThePlaceOfThePageAtItsAddress()
{
    QFETCH(QByteArray, onShow);
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/page", "from the server");
    QVERIFY(loadUrl(backend, server.url(onShow)));

    QVERIFY(loadHtml(backend, QStringLiteral("from the host"), server.url("/page#part")));
    QCOMPARE(shownText(backend), QStringLiteral("from the host"));
}

void ViewTest::addressOfHtmlStillLeadsToTheServer()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/page", "from the server");
    QVERIFY(loadHtml(backend, QStringLiteral("from the host"), server.url("/page")));
    QCOMPARE(shownText(backend), QStringLiteral("from the host"));

    QVERIFY(loadUrl(backend, server.url("/page")));
    QCOMPARE(shownText(backend), QStringLiteral("from the server"));
    QVERIFY(load(backend, [&]() { backend.reload(); }));
    QCOMPARE(shownText(backend), QStringLiteral("from the server"));
}

void ViewTest::htmlComesBeforeAServiceWorker()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setOffTheRecord(true);
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/worker.js", "addEventListener('fetch', e => e.respondWith(new Response('from the worker')))",
                   "Content-Type: text/javascript\r\n");
    server.setPage("/page", "<script>navigator.serviceWorker.register('/worker.js')"
                            ".then(() => navigator.serviceWorker.ready).then(() => document.title = 'ready')</script>");
    QVERIFY(loadUrl(backend, server.url("/page")));
    if (runJs(backend, QStringLiteral("String('serviceWorker' in navigator)")) != QLatin1String("true"))
        QSKIP("This engine has no service workers");
    QTRY_COMPARE_WITH_TIMEOUT(backend.title(), QStringLiteral("ready"), kTimeoutMs);

    QVERIFY(loadHtml(backend, QStringLiteral("from the host"), server.url("/page")));
    QCOMPARE(shownText(backend), QStringLiteral("from the host"));
}

void ViewTest::htmlWinsOverTheLoadBefore_data()
{
    QTest::addColumn<bool>("html");
    QTest::addColumn<bool>("onItsWay");
    QTest::newRow("of its address") << false << false;
    QTest::newRow("of its address, on its way") << false << true;
    QTest::newRow("of other HTML") << true << false;
}

void ViewTest::htmlWinsOverTheLoadBefore()
{
    QFETCH(bool, html);
    QFETCH(bool, onItsWay);
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "first");
    server.hold("/page");
    QVERIFY(loadUrl(backend, server.url("/")));

    if (html)
        backend.loadHtml(QStringLiteral("other"), server.url("/page"));
    else
        backend.loadUrl(server.url("/page"));
    if (onItsWay)
        QTRY_COMPARE_WITH_TIMEOUT(server.requestCount("/page"), 1, kTimeoutMs);
    backend.loadHtml(QStringLiteral("from the host"), server.url("/page"));
    QTest::qWait(300);
    server.setPage("/page", "from the server");
    QTRY_COMPARE_WITH_TIMEOUT(shownText(backend), QStringLiteral("from the host"), kTimeoutMs);
    QTRY_VERIFY_WITH_TIMEOUT(backend.loaded() && !backend.loading(), kTimeoutMs);
    QCOMPARE(shownText(backend), QStringLiteral("from the host"));
}

void ViewTest::reloadShowsTheHtmlAgain_data()
{
    QTest::addColumn<QUrl>("address");
    QTest::addColumn<bool>("offTheRecord");
    const QUrl site(QStringLiteral("http://www.example.com/page"));
    QTest::newRow("with an address") << site << false;
    QTest::newRow("without an address") << QUrl() << false;
    QTest::newRow("in a private view") << site << true;
}

void ViewTest::reloadShowsTheHtmlAgain()
{
    QFETCH(QUrl, address);
    QFETCH(bool, offTheRecord);
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setOffTheRecord(offTheRecord);
    attachToWindow(backend, window);
    QVERIFY(loadHtml(backend, QStringLiteral("from the host"), address));

    QVERIFY(load(backend, [&]() { backend.reload(); }));
    QCOMPARE(shownText(backend), QStringLiteral("from the host"));
}

void ViewTest::errorPageOfTheServerIsShown()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "not here", QByteArray(), "404 Not Found");

    QVERIFY(loadUrl(backend, server.url("/")));
    QCOMPARE(shownText(backend), QStringLiteral("not here"));
}

void ViewTest::hostScriptsRunBeforeThePage()
{
    QTemporaryDir dir;
    const QUrl script = writeScript(dir, QStringLiteral("host.js"),
        "window.fromHost = 'host first';"
        "addEventListener('DOMContentLoaded', () => { document.body.append(', then policy') });");
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setUserScripts({script.toLocalFile()});
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "<body><script>document.body.append(window.fromHost)</script></body>");
    // The policy of a page is not for the scripts of the host.
    server.setPage("/strict", "<body>strict</body>", "Content-Security-Policy: default-src 'none'\r\n");

    QVERIFY(loadUrl(backend, server.url("/")));
    QCOMPARE(shownText(backend), QStringLiteral("host first, then policy"));
    QVERIFY(loadUrl(backend, server.url("/strict")));
    QCOMPARE(shownText(backend), QStringLiteral("strict, then policy"));
}

void ViewTest::hostScriptsRunInFramesWhenAsked()
{
    QTemporaryDir dir;
    const auto add = [&dir](const QString &name) {
        return writeScript(dir, name + QStringLiteral(".js"),
                           "window.names = (window.names || '') + '" + name.toLatin1() + ",';").toLocalFile();
    };
    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setUserScripts({add(QStringLiteral("main")),
                            QVariantMap{{QStringLiteral("path"), add(QStringLiteral("everywhere"))},
                                        {QStringLiteral("runOnSubFrames"), true}}});
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "<iframe src='/frame'></iframe><script>document.title = 'page: ' + names</script>");
    server.setPage("/frame", "<script>parent.document.title += ' frame: ' + names</script>");

    QVERIFY(loadUrl(backend, server.url("/")));
    QTRY_COMPARE(backend.title(), QStringLiteral("page: main,everywhere, frame: everywhere,"));
}

void ViewTest::userAgentOverrideComesAndGoes()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "page");
    QVERIFY(loadUrl(backend, server.url("/")));
    const QByteArray ownAgent = server.lastHeader("/", "User-Agent");
    QTRY_COMPARE(backend.defaultHttpUserAgent(), QString::fromLatin1(ownAgent));

    backend.setHttpUserAgent(QStringLiteral("Host/1.0"));
    QVERIFY(loadUrl(backend, server.url("/")));
    QCOMPARE(server.lastHeader("/", "User-Agent"), QByteArray("Host/1.0"));
    QCOMPARE(runJs(backend, QStringLiteral("navigator.userAgent")), QStringLiteral("Host/1.0"));

    backend.setHttpUserAgent(QString());
    QVERIFY(loadUrl(backend, server.url("/")));
    QCOMPARE(server.lastHeader("/", "User-Agent"), ownAgent);
}

void ViewTest::snapshotShowsThePage()
{
    QQuickView window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "<body style='background: #00ff00'></body>");
    QVERIFY(loadUrl(backend, server.url("/")));

    const QImage image = takeSnapshot(backend, window);
    QCOMPARE(image.size(), QSize(320, 240) * window.devicePixelRatio());
    QVERIFY(isGreen(image.pixelColor(image.rect().center())));
}

void ViewTest::snapshotShowsAHiddenView()
{
    QQuickView window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "<body style='background: #00ff00'></body>");
    QVERIFY(loadUrl(backend, server.url("/")));
    backend.setVisible(false);
    QTRY_COMPARE(visibility(backend), QStringLiteral("hidden"));

    const QImage image = takeSnapshot(backend, window);
    QCOMPARE(image.size(), QSize(320, 240) * window.devicePixelRatio());
    QVERIFY(isGreen(image.pixelColor(image.rect().center())));
    QTRY_COMPARE(visibility(backend), QStringLiteral("hidden"));
}

void ViewTest::frozenViewThaws()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "page");
    QVERIFY(loadUrl(backend, server.url("/")));

    const QString shown = visibility(backend);
    backend.setFreeze(true);
    QVERIFY(backend.freeze());
    // The native view leaves once its picture is up.
    QTRY_COMPARE_WITH_TIMEOUT(visibility(backend), QStringLiteral("hidden"), kTimeoutMs);
    QVERIFY(!backend.childItems().isEmpty());

    backend.setFreeze(false);
    QVERIFY(!backend.freeze());
    QTRY_VERIFY(backend.childItems().isEmpty());
    QTRY_COMPARE(visibility(backend), shown);
}

void ViewTest::findStepsThroughTheMatches()
{
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "alpha beta Alpha gamma alpha");
    QVERIFY(loadUrl(backend, server.url("/")));
#ifdef Q_OS_WIN
    const QString agent = backend.defaultHttpUserAgent();
    const int version = agent.mid(agent.indexOf(QLatin1String("Edg/")) + 4).section(QLatin1Char('.'), 0, 0).toInt();
    QVERIFY2(version > 0, qPrintable(agent));
    QCOMPARE(MobileWebViewCapabilities::isFindSupported(), version >= 139);
#endif
    if (!MobileWebViewCapabilities::isFindSupported() || MobileWebViewCapabilities::hasNativeFindPanel())
        QSKIP("This engine has no search that the host drives");

    int active = -2;
    int count = -2;
    connect(&backend, &MobileWebViewBackend::findTextResult, &backend, [&](int index, int matches) {
        active = index;
        count = matches;
    });
    const auto shows = [&](int index, int matches) {
        return QTest::qWaitFor([&]() { return active == index && count == matches; }, kTimeoutMs);
    };
    constexpr int kBackwards = 1;
    constexpr int kCaseSensitive = 2;

    backend.findText(QStringLiteral("alpha"));
    QVERIFY2(shows(0, 3), qPrintable(QStringLiteral("%1 of %2").arg(active).arg(count)));
    backend.findText(QStringLiteral("alpha"));
    QVERIFY(shows(1, 3));
    backend.findText(QStringLiteral("alpha"), kBackwards);
    QVERIFY(shows(0, 3));
    backend.findText(QStringLiteral("alpha"), kCaseSensitive);
    QVERIFY(shows(0, 2));
    backend.findText(QStringLiteral("omega"));
    QVERIFY(shows(-1, 0));
    backend.findText(QStringLiteral("alpha"), kBackwards);
    QVERIFY(shows(2, 3));
    backend.findText(QStringLiteral("beta"));
    QVERIFY(shows(0, 1));
    backend.stopFind();
    QVERIFY(shows(-1, 0));
}

void ViewTest::playingAudioFollowsThePage()
{
    if (!MobileWebViewCapabilities::isPlayingAudioSupported())
        QSKIP("This engine does not tell about sound");
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "page");
    QVERIFY(loadUrl(backend, server.url("/")));
    QVERIFY(!backend.playingAudio());

    const QString play = QStringLiteral(
        "var sound = new AudioContext(); var tone = sound.createOscillator();"
        "tone.connect(sound.destination); tone.start(); null");
    backend.runJavaScript(play);
    QTRY_VERIFY_WITH_TIMEOUT(backend.playingAudio(), kTimeoutMs);
    backend.runJavaScript(QStringLiteral("sound.close(); null"));
    QTRY_VERIFY_WITH_TIMEOUT(!backend.playingAudio(), kTimeoutMs);

    backend.runJavaScript(play);
    QTRY_VERIFY_WITH_TIMEOUT(backend.playingAudio(), kTimeoutMs);
    backend.setOffTheRecord(true); // makes a new view
    QVERIFY(!backend.playingAudio());
}

QTEST_MAIN(ViewTest)
#include "tst_view.moc"
