#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <QtTest/QtTest>

#include <QQuickWindow>

#include "MobileWebView/mobilewebviewbackend.h"
#include "MobileWebView/mobilewebviewcapabilities.h"

/// A machine without a WebView2 Runtime that will do.
class WindowsNoRuntimeTest : public QObject
{
    Q_OBJECT

private slots:
    void hostKnowsAndNothingBreaks_data();
    void hostKnowsAndNothingBreaks();
};

void WindowsNoRuntimeTest::hostKnowsAndNothingBreaks_data()
{
    QTest::addColumn<bool>("old");
    QTest::newRow("no Runtime") << false;
    QTest::newRow("an old one") << true;
}

void WindowsNoRuntimeTest::hostKnowsAndNothingBreaks()
{
    QFETCH(bool, old);
    QTemporaryDir folder;
    const auto forget = qScopeGuard([]() { qunsetenv("WEBVIEW2_BROWSER_EXECUTABLE_FOLDER"); });
    if (old) {
        // A Runtime is as old as this file, and the files of Windows have version 10.
        QVERIFY(QDir(folder.path()).mkpath(QStringLiteral("EBWebView/x64")));
        QVERIFY(QFile::copy(qEnvironmentVariable("SystemRoot") + QStringLiteral("/System32/version.dll"),
                            folder.filePath(QStringLiteral("EBWebView/x64/EmbeddedBrowserWebView.dll"))));
        qputenv("WEBVIEW2_BROWSER_EXECUTABLE_FOLDER", QDir::toNativeSeparators(folder.path()).toLocal8Bit());
    }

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
