#include <QtTest/QtTest>

#include "bridgemessage.h"
#include "origin_utils.h"

class BridgeMessageTest : public QObject
{
    Q_OBJECT

private slots:
    void saysWhereTheBodyComesFrom_data();
    void saysWhereTheBodyComesFrom();
    void refusesWhatTheBridgeDidNotSend_data();
    void refusesWhatTheBridgeDidNotSend();
};

void BridgeMessageTest::saysWhereTheBodyComesFrom_data()
{
    QTest::addColumn<QString>("message");
    QTest::addColumn<QString>("origin");
    QTest::addColumn<bool>("isMainFrame");
    QTest::addColumn<QString>("body");

    QTest::newRow("page") << "https://dapp.invalid\nmain\n{}" << "https://dapp.invalid" << true << "{}";
    QTest::newRow("frame") << "https://ads.invalid:8443\nsub\n{}" << "https://ads.invalid:8443" << false << "{}";
    QTest::newRow("body with lines") << "http://a.invalid\nmain\none\ntwo" << "http://a.invalid" << true << "one\ntwo";
    QTest::newRow("no body") << "http://a.invalid\nmain\n" << "http://a.invalid" << true << "";
    QTest::newRow("international name") << "https://xn--e1afmkfd.xn--p1ai\nmain\n{}"
                                       << extractOrigin(QUrl("https://xn--e1afmkfd.xn--p1ai/page")) << true << "{}";
    // An empty origin is on no allow list.
    QTest::newRow("opaque origin") << "null\nmain\n{}" << "" << true << "{}";
    QTest::newRow("local file") << "file://\nmain\n{}" << "" << true << "{}";
}

void BridgeMessageTest::saysWhereTheBodyComesFrom()
{
    QFETCH(QString, message);
    const std::optional<BridgeMessage> parsed = parseBridgeMessage(message);
    QVERIFY(parsed);
    QTEST(parsed->origin, "origin");
    QTEST(parsed->isMainFrame, "isMainFrame");
    QTEST(parsed->body, "body");
}

void BridgeMessageTest::refusesWhatTheBridgeDidNotSend_data()
{
    QTest::addColumn<QString>("message");
    QTest::newRow("empty") << "";
    QTest::newRow("body alone") << "{\"invokeKey\":\"key\"}";
    QTest::newRow("no frame") << "https://dapp.invalid\n{}";
    QTest::newRow("unknown frame") << "https://dapp.invalid\ntop\n{}";
}

void BridgeMessageTest::refusesWhatTheBridgeDidNotSend()
{
    QFETCH(QString, message);
    QVERIFY(!parseBridgeMessage(message));
}

QTEST_MAIN(BridgeMessageTest)
#include "tst_bridgemessage.moc"
