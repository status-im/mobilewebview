#include <QtTest/QtTest>

#include <QMetaProperty>

#include "MobileWebView/mobilewebviewbackend.h"
#include "MobileWebView/mobilewebviewcapabilities.h"

using Capabilities = MobileWebViewCapabilities;

namespace {

enum Expected { No, Yes, VersionDecides };

struct Answer
{
    const char *property;
    bool (*withoutInstance)();
    Expected onMacos;
    Expected onIos;
    Expected onWindows;
    Expected onLinux;

    Expected expected() const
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
// no platform table of its own. iOS: from 17.4 on. Windows: with a WebView2
// Runtime, which can search from version 139 on.
constexpr Answer kAnswers[] = {
    //                                                                              macOS iOS  Windows         Linux
    {"available",                    &Capabilities::isAvailable,                    Yes,  Yes, Yes,            No},
    {"findSupported",                &Capabilities::isFindSupported,                No,   Yes, VersionDecides, No},
    {"hasNativeFindPanel",           &Capabilities::hasNativeFindPanel,             No,   Yes, No,             No},
    {"clearSiteDataSupported",       &Capabilities::isClearSiteDataSupported,       Yes,  Yes, Yes,            No},
    {"inPageMediaPlaybackSupported", &Capabilities::isInPageMediaPlaybackSupported, Yes,  Yes, Yes,            No},
    {"pdfViewerSupported",           &Capabilities::isPdfViewerSupported,           Yes,  Yes, Yes,            No},
    {"playingAudioSupported",        &Capabilities::isPlayingAudioSupported,        No,   No,  Yes,            No},
    {"stateRestoreSupported",        &Capabilities::isStateRestoreSupported,        No,   No,  No,             No},
    {"terminateRendererSupported",   &Capabilities::isTerminateRendererSupported,   No,   No,  No,             No},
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

    const bool actual = answer.withoutInstance();
    if (answer.expected() != VersionDecides)
        QCOMPARE(actual, answer.expected() == Yes);

    const Capabilities singleton;
    QCOMPARE(singleton.property(answer.property), QVariant(actual));

    // A view repeats some of them as properties of its own.
    const MobileWebViewBackend view;
    if (view.metaObject()->indexOfProperty(answer.property) >= 0)
        QCOMPARE(view.property(answer.property), QVariant(actual));
}

QTEST_MAIN(CapabilitiesTest)
#include "tst_capabilities.moc"
