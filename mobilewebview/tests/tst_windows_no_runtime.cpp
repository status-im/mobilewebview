#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <QtTest/QtTest>

#include <QQuickWindow>

#include "MobileWebView/mobilewebviewbackend.h"
#include "MobileWebView/mobilewebviewcapabilities.h"

/// A machine without the WebView2 Runtime.
class WindowsNoRuntimeTest : public QObject
{
    Q_OBJECT

private slots:
    void hostKnowsAndNothingBreaks();
};

void WindowsNoRuntimeTest::hostKnowsAndNothingBreaks()
{
    QVERIFY(!MobileWebViewCapabilities::isAvailable());
    QVERIFY(!MobileWebViewCapabilities::isFindSupported());

    QQuickWindow window;
    MobileWebViewBackend backend;
    backend.setParentItem(window.contentItem());
    backend.setSize(QSizeF(100, 100));
    window.show();
    QTest::qWait(300);

    QSignalSpy result(&backend, &MobileWebViewBackend::javaScriptResult);
    backend.loadUrl(QUrl(QStringLiteral("http://127.0.0.1/")));
    backend.runJavaScript(QStringLiteral("1"));
    QTRY_COMPARE(result.count(), 1);
    QVERIFY(!result.at(0).at(1).toString().isEmpty());
    QVERIFY(!backend.loading());
}

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    // A Runtime is found in the registry, so this program sees an empty one.
    HKEY empty = nullptr;
    RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\tst_windows_no_runtime", 0, nullptr, REG_OPTION_VOLATILE,
                    KEY_ALL_ACCESS, nullptr, &empty, nullptr);
    RegOverridePredefKey(HKEY_LOCAL_MACHINE, empty);
    RegOverridePredefKey(HKEY_CURRENT_USER, empty);
    WindowsNoRuntimeTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_windows_no_runtime.moc"
