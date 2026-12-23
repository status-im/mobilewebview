#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <QtTest/QtTest>

#include <QQuickWindow>

#include "MobileWebView/mobilewebviewbackend.h"
#include "MobileWebView/mobilewebviewcapabilities.h"

extern "C" HRESULT __stdcall GetAvailableCoreWebView2BrowserVersionString(PCWSTR folder, LPWSTR *version);

/// A machine without a WebView2 Runtime that will do.
class WindowsNoRuntimeTest : public QObject
{
    Q_OBJECT

private slots:
    void whatTheLoaderFinds();
    void hostKnowsAndNothingBreaks_data();
    void hostKnowsAndNothingBreaks();
};

// Only for the trials: which made-up Runtime does the loader take for one?
void WindowsNoRuntimeTest::whatTheLoaderFinds()
{
    const auto ask = [](const char *what, const wchar_t *folder) {
        LPWSTR text = nullptr;
        const HRESULT code = GetAvailableCoreWebView2BrowserVersionString(folder, &text);
        qInfo() << "ENDS" << what << "code" << QString::number(quint32(code), 16) << "version" << (text ? QString::fromWCharArray(text) : QStringLiteral("-"));
        CoTaskMemFree(text);
    };
    const QString part = QStringLiteral("/EBWebView/x64/EmbeddedBrowserWebView.dll");
    const QString system = qEnvironmentVariable("SystemRoot") + QStringLiteral("/System32/version.dll");
    const QDir installed(QStringLiteral("C:/Program Files (x86)/Microsoft/EdgeWebView/Application"));
    const QString real = installed.filePath(installed.entryList({QStringLiteral("1*")}, QDir::Dirs).value(0)) + part;
    qInfo() << "ENDS the real one" << real << QFile::exists(real) << "size" << QFileInfo(real).size();
    ask("nothing", nullptr);
    for (const QString &source : {system, real}) {
        for (const QString &name : {QStringLiteral("runtime"), QStringLiteral("100.0.1000.0")}) {
            QTemporaryDir temp;
            const QString folder = temp.filePath(name);
            QDir().mkpath(folder + QStringLiteral("/EBWebView/x64"));
            QFile::copy(source, folder + part);
            const std::wstring native = QDir::toNativeSeparators(folder).toStdWString();
            qInfo() << "ENDS ---" << (source == real ? "copy of the real one in" : "copy of version.dll in") << name;
            ask("named in the call", native.c_str());
            qputenv("WEBVIEW2_BROWSER_EXECUTABLE_FOLDER", QDir::toNativeSeparators(folder).toLocal8Bit());
            ask("named by the variable", nullptr);
            qunsetenv("WEBVIEW2_BROWSER_EXECUTABLE_FOLDER");
            for (const wchar_t *path : {L"SOFTWARE\\Microsoft\\EdgeUpdate\\ClientState\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}",
                                        L"SOFTWARE\\WOW6432Node\\Microsoft\\EdgeUpdate\\ClientState\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}"}) {
                HKEY key = nullptr;
                RegCreateKeyExW(HKEY_LOCAL_MACHINE, path, 0, nullptr, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &key, nullptr);
                RegSetValueExW(key, L"EBWebView", 0, REG_SZ, reinterpret_cast<const BYTE *>(native.c_str()), DWORD((native.size() + 1) * sizeof(wchar_t)));
                RegCloseKey(key);
                ask(path[9] == L'M' ? "named in the registry" : "named in the registry for 32 bits", nullptr);
                RegDeleteKeyW(HKEY_LOCAL_MACHINE, path);
            }
        }
    }
}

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
