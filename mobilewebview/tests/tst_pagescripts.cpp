#include <QtTest/QtTest>

#include <QTemporaryDir>

#include "pagescripts.h"

class PageScriptsTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void bridgeComesBeforeTheScriptsOfTheHost();
    void unreadableScriptOfTheHostIsLeftOut();
    void messageKeepsItsText();

private:
    QString fileWith(const QByteArray &source);

    QTemporaryDir m_dir;
    int m_files = 0;
};

void PageScriptsTest::initTestCase()
{
    Q_INIT_RESOURCE(customwebview);
    QVERIFY(m_dir.isValid());
}

QString PageScriptsTest::fileWith(const QByteArray &source)
{
    QFile file(m_dir.filePath(QStringLiteral("%1.js").arg(++m_files)));
    if (!file.open(QIODevice::WriteOnly) || file.write(source) != source.size())
        qFatal("cannot write a script");
    return file.fileName();
}

void PageScriptsTest::bridgeComesBeforeTheScriptsOfTheHost()
{
    const QList<PageScript> scripts = pageScripts(
        QStringLiteral("space"), QStringLiteral("secret"), fileWith("channel"),
        {UserScriptInfo(fileWith("main only")), UserScriptInfo(fileWith("every frame"), true)});

    QCOMPARE(scripts.size(), 6);
    QVERIFY(scripts.at(0).source.contains(QStringLiteral("('space')")));
    QVERIFY(scripts.at(1).source.contains(QStringLiteral("'__mwv_download__'")));
    QVERIFY(scripts.at(2).source.contains(QStringLiteral("('secret')")));
    QCOMPARE(scripts.at(3).source, QStringLiteral("channel"));
    QCOMPARE(scripts.at(4).source, QStringLiteral("main only"));
    QCOMPARE(scripts.at(5).source, QStringLiteral("every frame"));
    for (qsizetype i = 0; i < scripts.size(); ++i) {
        QCOMPARE(scripts.at(i).bridgeWorld, i == 2);
        QCOMPARE(scripts.at(i).mainFrameOnly, i != 5);
        QVERIFY(!scripts.at(i).source.contains(QRegularExpression(QStringLiteral("%[A-Z_]+%"))));
    }
}

void PageScriptsTest::unreadableScriptOfTheHostIsLeftOut()
{
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("cannot read the script.*missing")));
    const QList<PageScript> scripts = pageScripts(
        QStringLiteral("qt"), QStringLiteral("key"), QString(),
        {UserScriptInfo(m_dir.filePath(QStringLiteral("missing.js"))), UserScriptInfo(fileWith("here"))});
    QCOMPARE(scripts.size(), 4);
    QCOMPARE(scripts.last().source, QStringLiteral("here"));
}

void PageScriptsTest::messageKeepsItsText()
{
    const QString script = pushMessageScript(QStringLiteral("{\"a\":\"it's\\n%1\"}"));
    QVERIFY(script.contains(QStringLiteral("'{\"a\":\"it\\'s\\\\n%1\"}'")));
}

QTEST_MAIN(PageScriptsTest)
#include "tst_pagescripts.moc"
