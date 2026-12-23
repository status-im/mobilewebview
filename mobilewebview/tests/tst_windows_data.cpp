#include "enginetest.h"

#include <QDir>
#include <QDirIterator>
#include <QStandardPaths>
#include <QUuid>

using namespace EngineTesting;

/// What the engine keeps on the disk. The tests go in this order: the first one
/// starts the engine.
class WindowsDataTest : public EngineTest
{
    Q_OBJECT

private slots:
    void whatACrashLeftOfPrivateViewsGoes();
    void privateViewLeavesNothing();
    void engineStartsAgainAfterTheLastView();
};

namespace {

QDir engineFolder()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                + QStringLiteral("/WebView2/EBWebView"));
}

QStringList privateFolders()
{
    return engineFolder().entryList({QStringLiteral("WV2Profile_otr-*")}, QDir::Dirs);
}

// It ends a while after its last view.
bool waitForTheEnd()
{
    return QTest::qWaitFor([]() { return !engineFolder().exists(QStringLiteral("lockfile")); }, kTimeoutMs);
}

} // namespace

void WindowsDataTest::whatACrashLeftOfPrivateViewsGoes()
{
    QVERIFY(waitForTheEnd()); // of an earlier run
    QVERIFY(engineFolder().mkpath(QStringLiteral("WV2Profile_otr-left/Cache")));
    QVERIFY(engineFolder().mkpath(QStringLiteral("WV2Profile_kept/Cache")));

    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "page");
    QVERIFY(loadUrl(backend, server.url("/")));
    QVERIFY(privateFolders().isEmpty());
    QVERIFY(engineFolder().exists(QStringLiteral("WV2Profile_kept")));
}

void WindowsDataTest::privateViewLeavesNothing()
{
    const QByteArray secret = QUuid::createUuid().toByteArray(QUuid::Id128);
    {
        QQuickWindow window;
        MobileWebViewBackend backend;
        backend.setOffTheRecord(true);
        attachToWindow(backend, window);
        PageServer server;
        server.setPage('/' + secret, "<title>" + secret + "</title>", "Set-Cookie: secret=" + secret + "; Max-Age=1000\r\n");
        QVERIFY(loadUrl(backend, server.url('/' + secret)));
        QCOMPARE(runJs(backend, QStringLiteral("localStorage.secret = document.title")), QString::fromLatin1(secret));
        QCOMPARE(privateFolders().size(), 1);
    }
    QVERIFY(waitForTheEnd());
    QTRY_COMPARE(privateFolders(), QStringList());

    const QString text = QString::fromLatin1(secret);
    const QByteArray wide(reinterpret_cast<const char *>(text.utf16()), text.size() * 2);
    QDirIterator files(engineFolder().path(), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    int searched = 0;
    while (files.hasNext()) {
        QFile file(files.next());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        ++searched;
        const QByteArray content = file.readAll();
        QVERIFY2(!content.contains(secret) && !content.contains(wide), qPrintable(file.fileName()));
    }
    QVERIFY(searched > 0);
}

void WindowsDataTest::engineStartsAgainAfterTheLastView()
{
    QVERIFY(waitForTheEnd());
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    PageServer server;
    server.setPage("/", "page");
    QVERIFY(loadUrl(backend, server.url("/")));
}

QTEST_MAIN(WindowsDataTest)
#include "tst_windows_data.moc"
