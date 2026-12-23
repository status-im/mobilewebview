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
    // The loader looks for the Runtime only there.
    qputenv("WEBVIEW2_BROWSER_EXECUTABLE_FOLDER", "C:\\no-runtime-here");
    QGuiApplication app(argc, argv);
    WindowsNoRuntimeTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_windows_no_runtime.moc"
