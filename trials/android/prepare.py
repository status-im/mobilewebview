"""Turns the test-app of a checkout into an app that runs the live tests: prepare.py <checkout> <api> [short|explore]"""
import pathlib, shutil, sys

here = pathlib.Path(__file__).parent
sys.path.insert(0, str(here.parent))
from neutral import functions as functions_of, swap
from same_site import STAYING

root, api = pathlib.Path(sys.argv[1]), int(sys.argv[2])
short = 'short' in sys.argv[3:]
explore = 'explore' in sys.argv[3:]
app = root / 'test-app'
tests = here.parent.parent / 'mobilewebview/tests'

# The file the Apple tests are, but for the platform it names.
live = swap((tests / 'tst_mobilewebview_e2e.mm').read_text(),
            ('#if defined(Q_OS_MACOS) || defined(Q_OS_IOS)', '#if 1'),
            ('QFINDTESTDATA("e2e_bridge_probe.js")', 'QStringLiteral(":/e2e_bridge_probe.js")'),
            # The library shows a file here without running its scripts.
            ('QStringLiteral("file://") << false << true;', 'QStringLiteral("file://") << false << false;'),
            # WebView follows the app here, and seldom the page.
            ("""location.href = '%1/never'").arg(third.origin()));

""", """location.href = '%1/never'").arg(third.origin()));
    if (waitFor([&]() { return third.requests > 0; }, 1000)) {
        qInfo("WebView has followed the page");
    } else {
        QCOMPARE(backend.url(), QUrl(second.origin() + QStringLiteral("/never")));
        backend.stop();
    }

"""))
live = live[:live.index('\nQTEST_')]
functions = functions_of(live)
# A WebView has a page of its own about an error.
functions.remove('pageIsStillHeardWhenAnotherCannotBeReached')
functions.remove('pageIsStillHeardWhenItCannotBeLoadedAgain')
# A WebView opens the next page all the same.
functions.remove('pageThatMovesMeanwhileIsStillHeard')
staying = [name for name in functions if name.startswith(STAYING)]
assert len(staying) == 10, staying
if explore:
    # explore.py has put them into the tests.
    staying = [name for name in functions if name.startswith('what')]
    assert staying, staying
if api < 31:
    # No scripts at document start in this WebView: they never come to a frame or to a page that
    # writes itself anew, and a page waits for them.
    functions.remove('framesGetTheirScriptsButNoBridge')
    functions.remove('pageThatWritesItselfAnewIsHeard')
    live = swap(live,
                ('    QCOMPARE(sent(QStringLiteral("for the listed page"))',
                 '    QVERIFY(pageKeepsCalling(backend, 1));\n'
                 '    QCOMPARE(sent(QStringLiteral("for the listed page"))'),
                ('"var call = () => { qt.webChannelTransport.send(String(++calls)); shown.calls = calls; };"',
                 '"var call = () => { if (!window.qt) return;"\n'
                 '            "qt.webChannelTransport.onmessage = event => shown.got = event.data;"\n'
                 '            "qt.webChannelTransport.send(String(++calls)); shown.calls = calls; };"'),
                ('            "qt.webChannelTransport.onmessage = event => shown.got = event.data;"\n'
                 '            "onpageshow', '            "onpageshow'),
                ('"qt.webChannelTransport.onmessage ="\n', '"const wait = setInterval(() => { if (!window.qt) return; clearInterval(wait);"\n'
                 '                            "qt.webChannelTransport.onmessage ="\n'),
                ('"qt.webChannelTransport.send(\'hello\');"',
                 '"qt.webChannelTransport.send(\'hello\'); document.documentElement.dataset.ready = 1; }, 10);"'),
                ('    // The script runs after the message', '    // The page is ready now, and the script runs after the message'),
                ('    QTRY_VERIFY_WITH_TIMEOUT(backend.loaded(), 10000);\n\n    backend.postMessageToJavaScript(QStringLiteral("answer"));',
                 '    QTRY_VERIFY_WITH_TIMEOUT(backend.loaded(), 10000);\n'
                 '    QTRY_VERIFY_WITH_TIMEOUT(baseUrl.isEmpty() || runJs(backend, QStringLiteral(\n'
                 '        "document.documentElement.dataset.ready")) == QLatin1String("1"), 10000);\n\n'
                 '    backend.postMessageToJavaScript(QStringLiteral("answer"));'),
                ('"<script>new QWebChannel(qt.webChannelTransport,"',
                 '"<script>const wait = setInterval(() => window.QWebChannel && !clearInterval(wait) &&"\n'
                 '                    "new QWebChannel(qt.webChannelTransport,"'),
                ('"channel => shown.seen = channel.objects.app.objectName);</script>"',
                 '"channel => shown.seen = channel.objects.app.objectName), 10);</script>"'))
if api < 30:
    # Nothing tells the page from a frame here, nor from the page before it, which calls once more
    # after the new one has begun when the app opens another site.
    live = swap(live, ('    QVERIFY(readyPayload.isMainFrame);\n', ''), ('    QVERIFY(ackPayload.isMainFrame);\n', ''),
                ('        else if (call != m_calls + 1 && !std::exchange(mayMissCalls, false))\n'
                 '            wrong.append(QStringLiteral("call %1 came after call %2").arg(call).arg(m_calls));\n', ''))

live = swap(live, ('static void attachToWindow(', '''constexpr int api = %d;

// One window for all the tests: now and then Qt waits forever for the surface of one more.
static QQuickWindow &theWindow()
{
    static auto *window = new QQuickWindow;
    return *window;
}

static void attachToWindow(''' % api))
code = live + (here / 'extra.cpp').read_text()
assert code.count('QQuickWindow window;') > 15, code.count('QQuickWindow window;')
code = code.replace('QQuickWindow window;', 'QQuickWindow &window = theWindow();')


def names(functions):
    return '{' + ', '.join('QStringLiteral("%s")' % name for name in functions) + '}'


(app / 'main.cpp').write_text(code + '''
#endif

#include <QDir>
#include <QGuiApplication>
#include <android/log.h>

static int run(QObject &test, const QStringList &functions = {})
{
    const QString path = QDir(QDir::tempPath()).filePath(QStringLiteral("live.txt"));
    const int failed = QTest::qExec(&test, QStringList{QStringLiteral("live"), QStringLiteral("-o"),
                                                       path + QStringLiteral(",txt")} + functions);
    QFile log(path);
    QByteArray before;
    if (log.open(QIODevice::ReadOnly))
        for (const QByteArray &line : log.readAll().split('\\n')) {
            // Hundreds of equal warnings in a row push the verdict out of the log.
            if (line != before)
                __android_log_write(ANDROID_LOG_INFO, "LIVE", line.constData());
            before = line;
        }
    return failed;
}

int main(int argc, char **argv)
{
    // Longer than run.sh waits, so that it finds a stuck app alive.
    qputenv("QTEST_FUNCTION_TIMEOUT", "1200000");
    QGuiApplication app(argc, argv);
    MobileWebViewE2ETest live;
    Extra extra;
    int failed = run(live, ''' + names(staying if short or explore else functions) + ''');
''' + ('' if explore else '    failed += run(extra);\n') + ('' if short or explore or root.name == 'base' else '''    for (int round = 0; round < 5; ++round)
        failed += run(live, ''' + names(staying) + ''');
''') + '''    __android_log_print(ANDROID_LOG_INFO, "LIVE", "DONE, failed: %d", failed);
    return 0;
}

#include "main.moc"
''')
shutil.copy(here / 'CMakeLists.txt', app)
shutil.copy(here / 'probe.js', app)
shutil.copy(here / 'first.js', app)
shutil.copy(tests / 'e2e_bridge_probe.js', app)
# The user stays on a page that asks whether to leave it.
client = root / 'mobilewebview/android/src/org/mobilewebview/MobileWebChromeClient.java'
client.write_text(swap(client.read_text(), ('    @Override\n    public void onReceivedTitle(', '''    @Override
    public boolean onJsBeforeUnload(WebView view, String url, String message, android.webkit.JsResult result) {
        android.util.Log.i("LIVE", "the page asks whether to leave it");
        result.cancel();
        return true;
    }

    @Override
    public void onReceivedTitle(''')))
manifest = app / 'android/AndroidManifest.xml'
manifest.write_text(swap(manifest.read_text(),
                         ('<application\n', '<application\n        android:usesCleartextTraffic="true"\n'),
                         ('org.mobilewebview.testapp.TestAppActivity', 'org.qtproject.qt.android.bindings.QtActivity')))
