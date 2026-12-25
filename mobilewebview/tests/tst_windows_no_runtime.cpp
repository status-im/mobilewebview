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

namespace {

// A Runtime is found in the registry, and this program sees a key of its own there.
HKEY registry = nullptr;

// As the real one is installed: in a folder named by its version.
void installRuntime(const QString &folder)
{
    const QString engine = folder + QStringLiteral("/EBWebView/x64");
    QVERIFY(QDir().mkpath(engine));
    QVERIFY(QFile::copy(qEnvironmentVariable("SystemRoot") + QStringLiteral("/System32/version.dll"),
                        engine + QStringLiteral("/EmbeddedBrowserWebView.dll")));

    HKEY key = nullptr;
    RegCreateKeyExW(registry, L"SOFTWARE\\Microsoft\\EdgeUpdate\\ClientState\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}", 0,
                    nullptr, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &key, nullptr);
    const std::wstring path = QDir::toNativeSeparators(folder).toStdWString();
    RegSetValueExW(key, L"EBWebView", 0, REG_SZ, reinterpret_cast<const BYTE *>(path.c_str()),
                   DWORD((path.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
}

} // namespace

void WindowsNoRuntimeTest::hostKnowsAndNothingBreaks_data()
{
    QTest::addColumn<QString>("installed");
    QTest::newRow("none") << QString();
    QTest::newRow("an old one") << QStringLiteral("100.0.1000.0");
}

void WindowsNoRuntimeTest::hostKnowsAndNothingBreaks()
{
    QFETCH(QString, installed);
    QTemporaryDir folder;
    const auto uninstall = qScopeGuard([]() { RegDeleteTreeW(registry, nullptr); });
    if (!installed.isEmpty())
        installRuntime(folder.filePath(installed));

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
    RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\tst_windows_no_runtime", 0, nullptr, REG_OPTION_VOLATILE,
                    KEY_ALL_ACCESS, nullptr, &registry, nullptr);
    RegOverridePredefKey(HKEY_LOCAL_MACHINE, registry);
    RegOverridePredefKey(HKEY_CURRENT_USER, registry);
    WindowsNoRuntimeTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_windows_no_runtime.moc"
