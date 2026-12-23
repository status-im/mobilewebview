"""Turns the test-app of a checkout into an app that runs the live tests: prepare.py <checkout>"""
import pathlib, shutil, sys

here = pathlib.Path(__file__).parent
app = pathlib.Path(sys.argv[1]) / 'test-app'
tests = here.parent.parent / 'mobilewebview/tests'


def swap(text, *pairs):
    for old, new in pairs:
        assert text.count(old) == 1, (text.count(old), old)
        text = text.replace(old, new)
    return text


live = swap((tests / 'tst_mobilewebview_e2e.mm').read_text(),
            ('#if defined(Q_OS_MACOS) || defined(Q_OS_IOS)', '#if 1'),
            ('QFINDTESTDATA("e2e_bridge_probe.js")', 'QStringLiteral(":/e2e_bridge_probe.js")'),
            # A page off the list has no bridge here, so it calls the native one with a guessed key.
            ('"let calls = 0; const shown = document.documentElement.dataset;"',
             '"let calls = 0; const shown = document.documentElement.dataset;"\n'
             '                        "const send = text => window.qt ? qt.webChannelTransport.send(text)"\n'
             '                        "    : NativeBridge.postMessage(JSON.stringify({invokeKey: \'guess\', data: text}));"'),
            ('qt.webChannelTransport.send(String(++calls))', 'send(String(++calls))'),
            # Android cannot tell a frame from the page, and gives a file page no bridge at all.
            ('    QVERIFY(readyPayload.isMainFrame);\n', ''),
            ('    QVERIFY(ackPayload.isMainFrame);\n', ''),
            ('QStringLiteral("file://") << false << true;', 'QStringLiteral("file://") << false << false;'),
            ('"qt.webChannelTransport.onmessage = event => shown.got = event.data;"',
             '"if (window.qt) qt.webChannelTransport.onmessage = event => shown.got = event.data;"'))
live = live[:live.index('#else') if '\n#else' in live else live.index('\nQTEST_')]
auto = (here / 'auto.cpp').read_text()
(app / 'main.cpp').write_text(live + '\n' + auto + (here / 'extra.cpp').read_text() + '''
#endif

#include <QDir>
#include <QGuiApplication>
#include <android/log.h>

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    const QString path = QDir(QDir::tempPath()).filePath(QStringLiteral("live.txt"));
    int failed = 0;
    MobileWebViewE2ETest live;
    AutoBridge autoBridge;
    PastTheScript pastTheScript;
    for (QObject *test : {static_cast<QObject *>(&live), static_cast<QObject *>(&autoBridge),
                          static_cast<QObject *>(&pastTheScript)}) {
        failed += QTest::qExec(test, {QStringLiteral("live"), QStringLiteral("-o"), path + QStringLiteral(",txt")});
        QFile log(path);
        if (log.open(QIODevice::ReadOnly))
            for (const QByteArray &line : log.readAll().split('\\n'))
                __android_log_write(ANDROID_LOG_INFO, "LIVE", line.constData());
    }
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

# Say which message was ignored, not only from where.
common = pathlib.Path(sys.argv[1]) / 'mobilewebview/src/common/mobilewebviewbackend.cpp'
common.write_text(swap(common.read_text(), ('an origin off the list:" << origin;', 'an origin off the list:" << origin << message;')))
