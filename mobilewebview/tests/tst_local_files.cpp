#include "enginetest.h"

#include <QDir>
#include <QStandardPaths>
#include <QTemporaryDir>

using namespace EngineTesting;

/// What a page from a local file reaches under its Read Grant (ADR 0007).
class LocalFilesTest : public EngineTest
{
    Q_OBJECT

private slots:
    void directoryGrantOpensTheSiblings();
    void fileGrantHidesTheSiblings();
    void linkOutOfTheGrantIsNotFollowed();
    void plainUrlOpensNoFile();
    void fileNameMayHoldAnything();
    void pdfShowsInTheView();
};

namespace {

// WebKit may always read the temporary files of the system and what is beside
// the program, so the files of a test are neither.
QString folderTemplate()
{
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QDir().mkpath(cache);
    return cache + QStringLiteral("/files-XXXXXX");
}

QUrl writeFile(const QTemporaryDir &dir, const QString &name, const QByteArray &content)
{
    const QString path = dir.filePath(name);
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size())
        qFatal("cannot write %s", qPrintable(path));
    return QUrl::fromLocalFile(path);
}

QString shownText(MobileWebViewBackend &backend)
{
    return runJs(backend, QStringLiteral("document.body.innerText.trim()"));
}

// Says "read" when the script beside it could be read.
QUrl writePageWithSibling(const QTemporaryDir &dir)
{
    writeFile(dir, QStringLiteral("site/sibling.js"), "document.body.innerText = 'read'");
    return writeFile(dir, QStringLiteral("site/page.html"),
                     "<body>not read<script src='sibling.js'></script></body>");
}

} // namespace

void LocalFilesTest::directoryGrantOpensTheSiblings()
{
    QTemporaryDir dir(folderTemplate());
    const QUrl page = writePageWithSibling(dir);
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);

    QVERIFY(load(backend, [&]() { backend.loadFileUrl(page); }));
    QCOMPARE(shownText(backend), QStringLiteral("read"));
    QCOMPARE(backend.url(), page);
}

void LocalFilesTest::fileGrantHidesTheSiblings()
{
    QTemporaryDir dir(folderTemplate());
    const QUrl page = writePageWithSibling(dir);
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);

    QVERIFY(load(backend, [&]() { backend.loadFileUrl(page, page); }));
    QCOMPARE(shownText(backend), QStringLiteral("not read"));
}

void LocalFilesTest::linkOutOfTheGrantIsNotFollowed()
{
    QTemporaryDir dir(folderTemplate());
    writeFile(dir, QStringLiteral("secret.html"), "secret");
    writeFile(dir, QStringLiteral("site/next.html"), "next");
    const QUrl page = writeFile(dir, QStringLiteral("site/page.html"), "page");
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);
    QVERIFY(load(backend, [&]() { backend.loadFileUrl(page); }));

    backend.runJavaScript(QStringLiteral("location.href = '../secret.html'"));
    QTest::qWait(1000);
    QVERIFY(shownText(backend) != QStringLiteral("secret"));

    // Within the grant a link works.
    QVERIFY(load(backend, [&]() { backend.loadFileUrl(page); }));
    QVERIFY(load(backend, [&]() { backend.runJavaScript(QStringLiteral("location.href = 'next.html'")); }));
    QCOMPARE(shownText(backend), QStringLiteral("next"));
}

void LocalFilesTest::plainUrlOpensNoFile()
{
    QTemporaryDir dir(folderTemplate());
    const QUrl page = writeFile(dir, QStringLiteral("page.html"), "secret");
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);

    QSignalSpy loadingSpy(&backend, &MobileWebViewBackend::loadingChanged);
    QVERIFY(!loadUrl(backend, page));
    QCOMPARE(loadingSpy.count(), 2);

    // A page on show stays there.
    PageServer server;
    server.setPage("/", "page");
    QVERIFY(loadUrl(backend, server.url("/")));
    QVERIFY(loadUrl(backend, page));
    QCOMPARE(backend.url(), server.url("/"));
    QCOMPARE(runJs(backend, QStringLiteral("document.body.innerText")), QStringLiteral("page"));
}

void LocalFilesTest::fileNameMayHoldAnything()
{
    QTemporaryDir dir(folderTemplate());
    const QUrl page = writeFile(dir, QStringLiteral("отчёт #1 100% a+b.html"), "<meta charset=utf-8>shown");
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);

    QVERIFY(load(backend, [&]() { backend.loadFileUrl(page, page); }));
    QCOMPARE(shownText(backend), QStringLiteral("shown"));
    QCOMPARE(backend.url().toLocalFile(), page.toLocalFile());

    QVERIFY(load(backend, [&]() { backend.reload(); }));
    QCOMPARE(shownText(backend), QStringLiteral("shown"));
}

void LocalFilesTest::pdfShowsInTheView()
{
    QTemporaryDir dir(folderTemplate());
    const QUrl pdf = writeFile(dir, QStringLiteral("page.pdf"),
        "%PDF-1.4\n"
        "1 0 obj<</Type/Catalog/Pages 2 0 R>>endobj\n"
        "2 0 obj<</Type/Pages/Kids[3 0 R]/Count 1>>endobj\n"
        "3 0 obj<</Type/Page/Parent 2 0 R/MediaBox[0 0 200 200]>>endobj\n"
        "trailer<</Root 1 0 R>>\n"
        "%%EOF\n");
    QQuickWindow window;
    MobileWebViewBackend backend;
    attachToWindow(backend, window);

    QSignalSpy downloads(&backend, &MobileWebViewBackend::downloadRequested);
    QVERIFY(load(backend, [&]() { backend.loadFileUrl(pdf, pdf); }));
    QCOMPARE(backend.url(), pdf);
    QCOMPARE(downloads.count(), 0);
}

QTEST_MAIN(LocalFilesTest)
#include "tst_local_files.moc"
