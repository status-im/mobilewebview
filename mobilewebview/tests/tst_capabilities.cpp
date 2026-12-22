#include <QtTest/QtTest>

#include <QMetaProperty>

#include "MobileWebView/mobilewebviewbackend.h"
#include "MobileWebView/mobilewebviewcapabilities.h"

using Capabilities = MobileWebViewCapabilities;

namespace {

struct Answer
{
    const char *property;
    bool (*withoutInstance)();
    bool onMacos;
    bool onIos;
    bool onWindows;
    bool onLinux;

    bool expected() const
    {
#if defined(Q_OS_IOS)
        return onIos;
#elif defined(Q_OS_MACOS)
        return onMacos;
#elif defined(Q_OS_WIN)
        return onWindows;
#else
        return onLinux;
#endif
    }
};

// What each platform tells its host, which decides by these answers and keeps
// no platform table of its own. iOS: from 17.4 on.
constexpr Answer kAnswers[] = {
    //                                                                            macOS  iOS    Win    Linux
    {"available",                    &Capabilities::isAvailable,                  true,  true,  false, false},
    {"findSupported",                &Capabilities::isFindSupported,              false, true,  false, false},
    {"hasNativeFindPanel",           &Capabilities::hasNativeFindPanel,           false, true,  false, false},
    {"clearSiteDataSupported",       &Capabilities::isClearSiteDataSupported,     true,  true,  false, false},
    {"inPageMediaPlaybackSupported", &Capabilities::isInPageMediaPlaybackSupported, true, true, false, false},
    {"pdfViewerSupported",           &Capabilities::isPdfViewerSupported,         true,  true,  false, false},
    {"playingAudioSupported",        &Capabilities::isPlayingAudioSupported,      false, false, false, false},
    {"stateRestoreSupported",        &Capabilities::isStateRestoreSupported,      false, false, false, false},
    {"terminateRendererSupported",   &Capabilities::isTerminateRendererSupported, false, false, false, false},
};

} // namespace

class CapabilitiesTest : public QObject
{
    Q_OBJECT

private slots:
    void tableNamesEveryCapability();
    void answers_data();
    void answers();
};

void CapabilitiesTest::tableNamesEveryCapability()
{
    const QMetaObject &meta = Capabilities::staticMetaObject;
    QCOMPARE(int(std::size(kAnswers)), meta.propertyCount() - meta.propertyOffset());
}

void CapabilitiesTest::answers_data()
{
    QTest::addColumn<int>("row");
    for (int row = 0; row < int(std::size(kAnswers)); ++row)
        QTest::newRow(kAnswers[row].property) << row;
}

void CapabilitiesTest::answers()
{
    QFETCH(int, row);
    const Answer &answer = kAnswers[row];

    QCOMPARE(answer.withoutInstance(), answer.expected());

    const Capabilities singleton;
    QCOMPARE(singleton.property(answer.property), QVariant(answer.expected()));

    // A view repeats some of them as properties of its own.
    const MobileWebViewBackend view;
    if (view.metaObject()->indexOfProperty(answer.property) >= 0)
        QCOMPARE(view.property(answer.property), QVariant(answer.expected()));
}

QTEST_MAIN(CapabilitiesTest)
#include "tst_capabilities.moc"
