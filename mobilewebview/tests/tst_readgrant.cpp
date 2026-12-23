#include <QtTest/QtTest>

#include <QElapsedTimer>
#include <QFileInfo>
#include <QTemporaryDir>

#include "filelinks.h"
#include "readgrant.h"

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

// The spelling of paths, which only this layer knows; the cases shared with
// Android are in read_grant_cases.txt.
class ReadGrantTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void coversWhatIsUnderTheDirectory();
    void linkOutOfTheGrantIsRefused();
    void linkToNowhereIsRefused();
    void linkAsGrantCovers();
    void readsUrlsAsEnginesDo_data();
    void readsUrlsAsEnginesDo();
    void otherUrlsNameNoFile_data();
    void otherUrlsNameNoFile();
    void directoryIsTheOneOfTheFile();
    void localhostIsThisMachine();
#ifndef Q_OS_WIN
    void serverNamesNoFile();
#else
    void letterCaseDoesNotMatter();
    void shortNamesAreTheSameFile();
    void streamsDevicesAndRelativePathsNameNoFile_data();
    void streamsDevicesAndRelativePathsNameNoFile();
    void trailingDotsAreReadAsWindowsReadsThem();
    void anotherVolumeIsRefusedWithoutTouchingIt();
    void shareCoversItsOwnFiles();
#endif

private:
    QString url(const QString &relative) const { return urlOf(m_dir->filePath(relative)); }
    static QString urlOf(const QString &path) { return QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded); }
    bool makeFile(const QString &relative) const;

    QScopedPointer<QTemporaryDir> m_dir;
};

void ReadGrantTest::init()
{
    m_dir.reset(new QTemporaryDir);
    QVERIFY(m_dir->isValid());
    QVERIFY(QDir(m_dir->path()).mkpath(QStringLiteral("granted/inner")));
    QVERIFY(QDir(m_dir->path()).mkpath(QStringLiteral("secret")));
    QVERIFY(makeFile(QStringLiteral("granted/page.html")));
    QVERIFY(makeFile(QStringLiteral("granted/inner/image.png")));
    QVERIFY(makeFile(QStringLiteral("secret/key.txt")));
}

bool ReadGrantTest::makeFile(const QString &relative) const
{
    QFile file(m_dir->filePath(relative));
    return file.open(QIODevice::WriteOnly) && file.write("x") == 1;
}

void ReadGrantTest::coversWhatIsUnderTheDirectory()
{
    const QString grant = url(QStringLiteral("granted"));
    QVERIFY(ReadGrant::covers(grant, url(QStringLiteral("granted/page.html"))));
    QVERIFY(ReadGrant::covers(grant, url(QStringLiteral("granted/inner/image.png"))));
    QVERIFY(ReadGrant::covers(grant, url(QStringLiteral("granted/not there yet.png"))));
    QVERIFY(!ReadGrant::covers(grant, url(QStringLiteral("secret/key.txt"))));
    QVERIFY(!ReadGrant::covers(grant, url(QStringLiteral("granted/../secret/key.txt"))));
    QVERIFY(!ReadGrant::covers(grant, url(QStringLiteral("granted2/page.html"))));

    // The root of the drive, or of the only tree.
    const QString root = urlOf(m_dir->path().left(m_dir->path().indexOf(QLatin1Char('/')) + 1));
    QVERIFY(ReadGrant::covers(root, url(QStringLiteral("granted/page.html"))));

    const QString oneFile = url(QStringLiteral("granted/page.html"));
    QVERIFY(ReadGrant::covers(oneFile, oneFile));
    QVERIFY(!ReadGrant::covers(oneFile, url(QStringLiteral("granted/inner/image.png"))));
}

void ReadGrantTest::linkOutOfTheGrantIsRefused()
{
    QVERIFY(linkDirectory(m_dir->filePath(QStringLiteral("secret")),
                          m_dir->filePath(QStringLiteral("granted/link"))));
    QVERIFY(QFileInfo::exists(m_dir->filePath(QStringLiteral("granted/link/key.txt"))));
    const QString grant = url(QStringLiteral("granted"));
    QVERIFY(!ReadGrant::covers(grant, url(QStringLiteral("granted/link/key.txt"))));
    QVERIFY(!ReadGrant::covers(grant, url(QStringLiteral("granted/link/not there yet.txt"))));
}

void ReadGrantTest::linkToNowhereIsRefused()
{
    // The target may appear later, outside the grant.
    QVERIFY(linkDirectory(m_dir->filePath(QStringLiteral("later")), m_dir->filePath(QStringLiteral("granted/lost"))));
    const QString grant = url(QStringLiteral("granted"));
    QVERIFY(!ReadGrant::covers(grant, url(QStringLiteral("granted/lost"))));
    QVERIFY(!ReadGrant::covers(grant, url(QStringLiteral("granted/lost/key.txt"))));
#ifndef Q_OS_WIN
    const QString loop = m_dir->filePath(QStringLiteral("granted/loop"));
    QVERIFY(linkDirectory(loop, loop));
    QVERIFY(!ReadGrant::covers(grant, url(QStringLiteral("granted/loop/key.txt"))));
#endif
}

void ReadGrantTest::linkAsGrantCovers()
{
    QVERIFY(linkDirectory(m_dir->filePath(QStringLiteral("granted")),
                          m_dir->filePath(QStringLiteral("link"))));
    QVERIFY(ReadGrant::covers(url(QStringLiteral("link")), url(QStringLiteral("granted/page.html"))));
    QVERIFY(ReadGrant::covers(url(QStringLiteral("granted")), url(QStringLiteral("link/page.html"))));
}

void ReadGrantTest::readsUrlsAsEnginesDo_data()
{
    QTest::addColumn<QString>("end");
    QTest::addColumn<bool>("covered");

    // A "%" that starts no code is itself, and those beside it are still codes.
    QTest::newRow("percent") << QStringLiteral("/100%.png") << true;
    QTest::newRow("percent beside a code") << QStringLiteral("/a%20b/100%.png") << true;
    QTest::newRow("percent beside an encoded link") << QStringLiteral("/l%69nk/100%.txt") << false;
    QTest::newRow("percent beside encoded slashes") << QStringLiteral("/x%/..%2F..%2Fsecret%2Fkey.txt") << false;

    // Only the path names the file.
    QTest::newRow("percent in a query") << QStringLiteral("/page.html?v=100%") << true;
    QTest::newRow("backslash in a query") << QStringLiteral("/page.html?p=C:\\x") << true;
    QTest::newRow("percent in a fragment") << QStringLiteral("/page.html#50%") << true;

    // Engines go up before they decode a slash, and out of an empty name.
    QTest::newRow("up past an encoded slash") << QStringLiteral("/a%2Fb/../../secret/key.txt") << false;
    QTest::newRow("up past an empty name") << QStringLiteral("/link//..") << false;

    QTest::newRow("replacement character") << QStringLiteral("/%EF%BF%BD.pdf") << true;
    QTest::newRow("bytes that are no UTF-8") << QStringLiteral("/%E9link/key.txt") << false;
    QTest::newRow("NUL byte") << QStringLiteral("/page%00.html") << false;

    // Engines never write these in a path, and read them unlike QUrl.
    QTest::newRow("backslashes") << QStringLiteral("/x\\..\\..\\secret\\key.txt") << false;
    QTest::newRow("line break") << QStringLiteral("/.\n./secret/key.txt") << false;
    QTest::newRow("space at the end") << QStringLiteral("/.. ") << false;
    QTest::newRow("half a character")
        << QStringLiteral("/x%/..%2F..%2Fsecret%2Fkey.txt#") + QChar(0xD800) << false;
}

void ReadGrantTest::readsUrlsAsEnginesDo()
{
    QFETCH(QString, end);
    QFETCH(bool, covered);
    QVERIFY(linkDirectory(m_dir->filePath(QStringLiteral("secret")),
                          m_dir->filePath(QStringLiteral("granted/link"))));
    const QString grant = url(QStringLiteral("granted"));
    QCOMPARE(ReadGrant::covers(grant, grant + end), covered);
}

void ReadGrantTest::otherUrlsNameNoFile_data()
{
    QTest::addColumn<QString>("url");
    QTest::newRow("nothing") << QString();
    QTest::newRow("name") << QStringLiteral("page.html");
    QTest::newRow("web page") << QStringLiteral("http://localhost/page.html");
    // QUrl takes these for files on a share.
    QTest::newRow("WebDAV") << QStringLiteral("webdavs://server/share/page.html");
    QTest::newRow("share on localhost") << QStringLiteral("file://localhost//server/share/page.html");
}

void ReadGrantTest::otherUrlsNameNoFile()
{
    QFETCH(QString, url);
    QVERIFY(!ReadGrant::covers(url, url));
    QVERIFY(ReadGrant::directoryOf(url).isEmpty());
}

void ReadGrantTest::directoryIsTheOneOfTheFile()
{
    const QString file = url(QStringLiteral("granted/a file.html"));
    QString onLocalhost = file;
    onLocalhost.replace(QStringLiteral("file://"), QStringLiteral("file://localhost"));
    for (const QString &spelled : {file, onLocalhost, file + QStringLiteral("?query#fragment")}) {
        const QString directory = ReadGrant::directoryOf(spelled);
        QCOMPARE(QUrl(directory).fileName(), QStringLiteral("granted"));
        QVERIFY2(ReadGrant::covers(directory, spelled), qPrintable(directory));
        QVERIFY(!ReadGrant::covers(directory, url(QStringLiteral("secret/key.txt"))));
    }
}

void ReadGrantTest::localhostIsThisMachine()
{
    QString file = url(QStringLiteral("granted/page.html"));
    file.replace(QStringLiteral("file://"), QStringLiteral("file://localhost"));
    QVERIFY(ReadGrant::covers(url(QStringLiteral("granted")), file));
    QVERIFY(!ReadGrant::covers(url(QStringLiteral("secret")), file));
}

#ifndef Q_OS_WIN

void ReadGrantTest::serverNamesNoFile()
{
    // An engine drops the server's name and would open /secret, outside /granted.
    const QString file = QStringLiteral("file://granted/secret");
    QVERIFY(!ReadGrant::covers(QStringLiteral("file:///granted"), file));
}

#else

void ReadGrantTest::letterCaseDoesNotMatter()
{
    const QString lower = m_dir->filePath(QStringLiteral("granted")).toLower();
    const QString upper = m_dir->filePath(QStringLiteral("granted/page.html")).toUpper();
    QVERIFY(ReadGrant::covers(urlOf(lower), urlOf(upper)));
    QVERIFY(ReadGrant::covers(urlOf(upper), url(QStringLiteral("granted/page.html"))));

    // The drive letter alone, for a file that is not there.
    QString missing = m_dir->filePath(QStringLiteral("granted/not there yet.png"));
    missing[0] = missing.at(0).isUpper() ? missing.at(0).toLower() : missing.at(0).toUpper();
    QVERIFY(ReadGrant::covers(url(QStringLiteral("granted")), urlOf(missing)));
}

void ReadGrantTest::shortNamesAreTheSameFile()
{
    QVERIFY(QDir(m_dir->path()).mkpath(QStringLiteral("a rather long name")));
    const QString longPath = m_dir->filePath(QStringLiteral("a rather long name"));
    wchar_t buffer[MAX_PATH];
    const DWORD length = GetShortPathNameW(
        reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(longPath).utf16()), buffer, MAX_PATH);
    const QString shortPath = QDir::fromNativeSeparators(QString::fromWCharArray(buffer, length));
    if (!shortPath.contains(QLatin1Char('~')))
        QSKIP("This volume keeps no short names");
    QVERIFY(ReadGrant::covers(urlOf(longPath),
                              urlOf(shortPath + QStringLiteral("/x.png"))));
    QVERIFY(ReadGrant::covers(urlOf(shortPath),
                              urlOf(longPath + QStringLiteral("/x.png"))));
}

void ReadGrantTest::streamsDevicesAndRelativePathsNameNoFile_data()
{
    QTest::addColumn<QString>("path");
    QTest::newRow("stream of a file") << QStringLiteral("{granted}/page.html:hidden");
    QTest::newRow("stream of the directory") << QStringLiteral("{granted}/inner::$INDEX_ALLOCATION");
    QTest::newRow("device namespace") << QStringLiteral("//./{granted}/page.html");
    QTest::newRow("path that skips the rules") << QStringLiteral("//?/{granted}/page.html");
    QTest::newRow("no drive") << QStringLiteral("/Windows/win.ini");
    QTest::newRow("relative to a drive") << QStringLiteral("C:page.html");
    QTest::newRow("drive alone") << QStringLiteral("C:");
    // Chromium follows a shortcut by itself.
    QTest::newRow("shortcut") << QStringLiteral("{granted}/page.lnk");
    QTest::newRow("shortcut in capitals, with a dot") << QStringLiteral("{granted}/PAGE.LNK.");
    QTest::newRow("stream on a share") << QStringLiteral("//server/share/page.html:hidden");
}

void ReadGrantTest::streamsDevicesAndRelativePathsNameNoFile()
{
    QFETCH(QString, path);
    path.replace(QLatin1String("{granted}"), m_dir->filePath(QStringLiteral("granted")));
    const QString file = urlOf(path);
    QCOMPARE(QUrl(file).toLocalFile(), path);
    QVERIFY(!ReadGrant::covers(url(QStringLiteral("granted")), file));
    QVERIFY(!ReadGrant::covers(file, file));
}

void ReadGrantTest::trailingDotsAreReadAsWindowsReadsThem()
{
    // "page.html." opens page.html.
    const QString spelled = url(QStringLiteral("granted/page.html. "));
    QVERIFY(ReadGrant::covers(url(QStringLiteral("granted/page.html")), spelled));
    QVERIFY(!ReadGrant::covers(url(QStringLiteral("granted/inner")), spelled));
}

void ReadGrantTest::anotherVolumeIsRefusedWithoutTouchingIt()
{
    // Nobody answers there, so touching the share would take many seconds.
    const QString share = QStringLiteral("file://192.0.2.1/share/image.png");
    QElapsedTimer timer;
    timer.start();
    QVERIFY(!ReadGrant::covers(url(QStringLiteral("granted")), share));
    QVERIFY2(timer.elapsed() < 1000, qPrintable(QString::number(timer.elapsed())));
    QVERIFY(!ReadGrant::covers(QStringLiteral("file://192.0.2.1/other"), share));
    // An engine leaves the share here, Windows would not.
    QVERIFY(!ReadGrant::covers(QStringLiteral("file://192.0.2.1/other"),
                               QStringLiteral("file://192.0.2.1/other/../share/image.png")));
    // The granted file itself needs no look either.
    QVERIFY(ReadGrant::covers(share, share));
    QVERIFY2(timer.elapsed() < 1000, qPrintable(QString::number(timer.elapsed())));
}

void ReadGrantTest::shareCoversItsOwnFiles()
{
    QString onShare = m_dir->filePath(QStringLiteral("granted"));
    onShare.replace(1, 1, QLatin1Char('$'));
    onShare.prepend(QStringLiteral("//127.0.0.1/"));
    if (!QFileInfo::exists(onShare))
        QSKIP("The drive is not shared to this user");
    QVERIFY(ReadGrant::covers(urlOf(onShare),
                              urlOf(onShare + QStringLiteral("/page.html"))));
    QVERIFY(ReadGrant::covers(urlOf(onShare),
                              urlOf(onShare.toUpper() + QStringLiteral("/page.html"))));
    QVERIFY(!ReadGrant::covers(urlOf(onShare),
                               urlOf(onShare + QStringLiteral("/../secret/key.txt"))));
}

#endif // Q_OS_WIN

QTEST_MAIN(ReadGrantTest)
#include "tst_readgrant.moc"
