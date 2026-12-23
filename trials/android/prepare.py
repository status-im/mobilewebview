"""Turns the test-app of a checkout into an app that runs the live tests: prepare.py <checkout> <api>"""
import pathlib, shutil, sys

here = pathlib.Path(__file__).parent
sys.path.insert(0, str(here.parent))
from neutral import functions as functions_of, neutral, swap

root, api = pathlib.Path(sys.argv[1]), int(sys.argv[2])
app = root / 'test-app'
tests = here.parent.parent / 'mobilewebview/tests'
old = root.name == 'before'

# The file the Apple tests are, but for the platform it names.
live = swap((tests / 'tst_mobilewebview_e2e.mm').read_text(),
            ('#if defined(Q_OS_MACOS) || defined(Q_OS_IOS)', '#if 1'),
            ('QFINDTESTDATA("e2e_bridge_probe.js")', 'QStringLiteral(":/e2e_bridge_probe.js")'),
            # The library shows a file here without running its scripts.
            ('QStringLiteral("file://") << false << true;', 'QStringLiteral("file://") << false << false;'))
live = live[:live.index('\nQTEST_')]
functions = functions_of(live)
if old:
    live, functions = neutral(live)
elif api < 31:
    # No scripts at document start in this WebView: they never come to a frame, and a page waits for them.
    functions.remove('framesGetTheirScriptsButNoBridge')
    live = swap(live,
                ('"const call = () => { qt.webChannelTransport.send(String(++calls)); shown.calls = calls; };"',
                 '"const call = () => { if (!window.qt) return;"\n'
                 '            "qt.webChannelTransport.onmessage = event => shown.got = event.data;"\n'
                 '            "qt.webChannelTransport.send(String(++calls)); shown.calls = calls; };"'),
                ('            "qt.webChannelTransport.onmessage = event => shown.got = event.data;"\n'
                 '            "onpageshow', '            "onpageshow'),
                ('"<script>new QWebChannel(qt.webChannelTransport,"',
                 '"<script>const wait = setInterval(() => window.QWebChannel && !clearInterval(wait) &&"\n'
                 '                    "new QWebChannel(qt.webChannelTransport,"'),
                ('"channel => shown.seen = channel.objects.app.objectName);</script>"',
                 '"channel => shown.seen = channel.objects.app.objectName), 10);</script>"'))
if api < 30:
    # Nothing tells the page from a frame here.
    live = swap(live, ('    QVERIFY(readyPayload.isMainFrame);\n', ''), ('    QVERIFY(ackPayload.isMainFrame);\n', ''))

(app / 'main.cpp').write_text(live + (here / 'auto.cpp').read_text() + (here / 'extra.cpp').read_text() + '''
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
    if (log.open(QIODevice::ReadOnly))
        for (const QByteArray &line : log.readAll().split('\\n'))
            __android_log_write(ANDROID_LOG_INFO, "LIVE", line.constData());
    return failed;
}

int main(int argc, char **argv)
{
    // Longer than run.sh waits, so that it finds a stuck app alive.
    qputenv("QTEST_FUNCTION_TIMEOUT", "1200000");
    QGuiApplication app(argc, argv);
    MobileWebViewE2ETest live;
    int failed = run(live, {''' + ', '.join('QStringLiteral("%s")' % name for name in functions) + '''});
#ifndef LIVE_TESTS_ONLY
    AutoBridge autoBridge;
    Extra extra;
    failed += run(autoBridge) + run(extra);
#endif
    __android_log_print(ANDROID_LOG_INFO, "LIVE", "DONE, failed: %d", failed);
    return 0;
}

#include "main.moc"
''')
shutil.copy(here / 'CMakeLists.txt', app)
shutil.copy(here / 'probe.js', app)
shutil.copy(here / 'first.js', app)
shutil.copy(tests / 'e2e_bridge_probe.js', app)
manifest = app / 'android/AndroidManifest.xml'
manifest.write_text(swap(manifest.read_text(),
                         ('<application\n', '<application\n        android:usesCleartextTraffic="true"\n'),
                         ('org.mobilewebview.testapp.TestAppActivity', 'org.qtproject.qt.android.bindings.QtActivity')))
