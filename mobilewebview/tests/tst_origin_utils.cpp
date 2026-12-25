#include <QtTest/QtTest>

#include "origin_utils.h"

class OriginUtilsTest : public QObject
{
    Q_OBJECT

private slots:
    void testExtractOrigin_data();
    void testExtractOrigin();
    void testLocationOrigin_data();
    void testLocationOrigin();
    void testOriginSpellings_data();
    void testOriginSpellings();
    void testIsOriginAllowed();
};

void OriginUtilsTest::testExtractOrigin_data()
{
    QTest::addColumn<QString>("url");
    QTest::addColumn<QString>("expectedOrigin");

    QTest::newRow("https default port") << QStringLiteral("https://example.com/path")
                                        << QStringLiteral("https://example.com");
    QTest::newRow("http custom port") << QStringLiteral("http://example.com:8080/path")
                                      << QStringLiteral("http://example.com:8080");
    QTest::newRow("https explicit default port omitted") << QStringLiteral("https://example.com:443/path")
                                                         << QStringLiteral("https://example.com");
    QTest::newRow("http explicit default port omitted") << QStringLiteral("http://example.com:80/path")
                                                        << QStringLiteral("http://example.com");
    QTest::newRow("https on the port of http") << QStringLiteral("https://example.com:80/path")
                                               << QStringLiteral("https://example.com:80");
    QTest::newRow("http on the port of https") << QStringLiteral("http://example.com:443/path")
                                               << QStringLiteral("http://example.com:443");
    QTest::newRow("IPv6") << QStringLiteral("http://[::1]:8080/path") << QStringLiteral("http://[::1]:8080");
    QTest::newRow("missing host") << QStringLiteral("https:///path") << QString();
    QTest::newRow("missing scheme") << QStringLiteral("//example.com/path") << QString();
    QTest::newRow("invalid url") << QStringLiteral("not-a-url") << QString();
    QTest::newRow("page made by another") << QStringLiteral("blob:https://example.com:8080/9c4a")
                                          << QStringLiteral("https://example.com:8080");
    QTest::newRow("page made by one without an origin") << QStringLiteral("blob:null/9c4a") << QString();
}

void OriginUtilsTest::testExtractOrigin()
{
    QFETCH(QString, url);
    QFETCH(QString, expectedOrigin);

    QCOMPARE(extractOrigin(QUrl(url)), expectedOrigin);
}

void OriginUtilsTest::testLocationOrigin_data()
{
    QTest::addColumn<QString>("url");
    QTest::addColumn<QString>("expected");

    QTest::newRow("page") << QStringLiteral("https://user:pass@example.com/a/b?c=d#e")
                          << QStringLiteral("https://example.com");
    QTest::newRow("port") << QStringLiteral("http://127.0.0.1:8080/") << QStringLiteral("http://127.0.0.1:8080");
    QTest::newRow("https default port") << QStringLiteral("https://example.com:443/")
                                        << QStringLiteral("https://example.com");
    QTest::newRow("http default port") << QStringLiteral("http://example.com:80/")
                                       << QStringLiteral("http://example.com");
    QTest::newRow("another scheme's port") << QStringLiteral("http://example.com:443/")
                                           << QStringLiteral("http://example.com:443");
    QTest::newRow("IPv6") << QStringLiteral("http://[::1]:8080/") << QStringLiteral("http://[::1]:8080");
    QTest::newRow("international name") << QString::fromUtf8("https://bücher.de/")
                                        << QStringLiteral("https://xn--bcher-kva.de");
    QTest::newRow("file") << QStringLiteral("file:///tmp/page.html") << QStringLiteral("file://");
    QTest::newRow("own scheme") << QStringLiteral("myapp://ui/page.html") << QStringLiteral("myapp://");
    QTest::newRow("page made by another") << QStringLiteral("blob:https://example.com:8080/9c4a")
                                          << QStringLiteral("https://example.com:8080");
    QTest::newRow("page made by one without an origin") << QStringLiteral("blob:null/9c4a")
                                                        << QStringLiteral("null");
    QTest::newRow("no page") << QString() << QString();
}

void OriginUtilsTest::testLocationOrigin()
{
    QFETCH(QString, url);
    QFETCH(QString, expected);

    QCOMPARE(locationOrigin(QUrl(url)), expected);
}

void OriginUtilsTest::testOriginSpellings_data()
{
    QTest::addColumn<QString>("entry");
    QTest::addColumn<QStringList>("spellings");

    const QString origin = QStringLiteral("https://example.com");
    for (const char *entry : {"https://example.com", "https://example.com/", "https://Example.COM",
                              "https://example.com:443", "https://example.com/app?x=1"}) {
        QTest::newRow(entry) << QString::fromLatin1(entry) << QStringList{origin};
    }
    const QStringList international{QString::fromUtf8("https://bücher.de"),
                                    QStringLiteral("https://xn--bcher-kva.de")};
    for (const QString &entry : international) {
        QTest::newRow(qPrintable(entry)) << entry << international;
    }
    for (const char *entry : {"https://example.com:80", "http://example.com:443", "http://[::1]:8080"}) {
        QTest::newRow(entry) << QString::fromLatin1(entry) << QStringList{QString::fromLatin1(entry)};
    }
    for (const char *pattern : {"*", "https://*", "https://*.example.com", "*.example.com", "*://example.com"}) {
        QTest::newRow(pattern) << QString::fromLatin1(pattern) << QStringList{QString::fromLatin1(pattern)};
    }
    QTest::newRow("file") << QStringLiteral("file://") << QStringList{QStringLiteral("file://")};
    QTest::newRow("own scheme") << QStringLiteral("myapp://ui")
                                << QStringList{QStringLiteral("myapp://ui"), QStringLiteral("myapp://")};
    QTest::newRow("capitals in a pattern") << QStringLiteral("https://*.Example.COM")
                                           << QStringList{QStringLiteral("https://*.example.com")};
}

void OriginUtilsTest::testOriginSpellings()
{
    QFETCH(QString, entry);
    QFETCH(QStringList, spellings);

    QCOMPARE(originSpellings(entry), spellings);
}

void OriginUtilsTest::testIsOriginAllowed()
{
    QVERIFY(!isOriginAllowed(QStringLiteral("https://example.com"), {}));
    QVERIFY(!isOriginAllowed(QString(), {QStringLiteral("*")}));
    QVERIFY(isOriginAllowed(QStringLiteral("https://example.com"),
                            {QStringLiteral("https://example.com")}));
    QVERIFY(isOriginAllowed(QStringLiteral("https://api.example.com"),
                            {QStringLiteral("https://*.example.com")}));
    QVERIFY(isOriginAllowed(QStringLiteral("https://example.com"),
                            {QStringLiteral("*://example.com")}));
    QVERIFY(isOriginAllowed(QStringLiteral("https://example.com"),
                            {QStringLiteral("*")}));
    QVERIFY(!isOriginAllowed(QStringLiteral("https://example.org"),
                             {QStringLiteral("https://*.example.com")}));
}

QTEST_MAIN(OriginUtilsTest)
#include "tst_origin_utils.moc"
