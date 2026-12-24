"""The app of the emulator trials. It also tells how long the main thread of Android stood still while
a file made in the page came: prepare.py <checkout> <api>"""
import pathlib, subprocess, sys

root, api = sys.argv[1:]
subprocess.run([sys.executable, 'trials/android/prepare.py', root, api], check=True)
main = pathlib.Path(root) / 'test-app/main.cpp'
text = main.read_text()


def put(before, after, new):
    """Puts the new text in place of everything from before up to after."""
    global text
    assert text.count(before) == 1 and text.count(after) == 1, (before, after)
    start, end = text.index(before), text.index(after)
    assert start <= end
    text = text[:start] + new + text[end:]


comment = '// What no test of the library covers on a real WebView.\n'
put(comment, comment, '''#include <QElapsedTimer>
#include <QThread>
#include <QtCore/qcoreapplication_platform.h>
#include <atomic>

// Asks the main thread of Android for an answer all the time: how long did the longest one take?
class Pulse
{
public:
    Pulse() : m_thread(QThread::create([this]() { beat(); })) { m_thread->start(); }
    ~Pulse()
    {
        m_over = true;
        m_thread->wait();
    }
    qint64 longest() const { return m_longest; }

private:
    void beat()
    {
        while (!m_over) {
            QElapsedTimer timer;
            timer.start();
            QNativeInterface::QAndroidApplication::runOnAndroidMainThread([]() { return QVariant(); }).waitForFinished();
            m_longest = qMax<qint64>(m_longest, timer.elapsed());
            QThread::msleep(5);
        }
    }

    std::atomic_bool m_over = false;
    std::atomic<qint64> m_longest = 0;
    QScopedPointer<QThread> m_thread;
};

''')
put('    void largeInlineDownload()\n', '    void audioOfThePageAndOfAFrame()\n', '''    void largeInlineDownload()
    {
        OriginServer site;
        QQuickWindow &window = theWindow();
        MobileWebViewBackend view;
        attachToWindow(view, window);
        QStringList names;
        connect(&view, &MobileWebViewBackend::downloadRequested, &view, [&names](MobileWebViewDownload *download) {
            names += download->suggestedFileName();
            download->cancel();
        });
        view.loadUrl(QUrl(site.origin() + QStringLiteral("/silent")));
        QTRY_VERIFY_WITH_TIMEOUT(view.loaded(), 10000);
        for (int size : {1, 8, 31}) {
            QStringList took;
            QStringList still;
            for (int round = 0; round < 5; ++round) {
                const QString name = QStringLiteral("%1-%2.bin").arg(size).arg(round);
                Pulse pulse;
                QElapsedTimer timer;
                timer.start();
                runJs(view, QStringLiteral("{ const link = document.createElement('a'); link.download = '%1';"
                                           "link.href = URL.createObjectURL(new Blob([new Uint8Array(%2 << 20)]));"
                                           "document.body.append(link); link.click(); }").arg(name).arg(size));
                QVERIFY(QTest::qWaitFor([&]() { return names.contains(name); }, 40000));
                took += QString::number(timer.elapsed());
                still += QString::number(pulse.longest());
                runJs(view, QStringLiteral("{ const link = document.querySelector('a');"
                                           "URL.revokeObjectURL(link.href); link.remove(); }"));
            }
            say(QStringLiteral("a file of %1 MB made in the page came after %2 ms, the main thread stood still for %3 ms")
                    .arg(QString::number(size), took.join(QStringLiteral(", ")), still.join(QStringLiteral(", "))));
        }
    }

''')
main.write_text(text)
