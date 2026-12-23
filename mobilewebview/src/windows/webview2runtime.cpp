#include "webview2runtime.h"

#include "webview2support.h"

#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>
#include <QUuid>

#include <vector>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;

namespace {

// The oldest one that the engine was tested on.
constexpr auto kOldestVersion = L"131.0.2903.0";
const QString kPrivatePrefix = QStringLiteral("otr-");
const QString kPrivateFolder = QStringLiteral("WV2Profile_") + kPrivatePrefix; // the engine names it so

using Ready = std::function<void(HRESULT, ICoreWebView2Environment10 *)>;

struct Shared
{
    ComPtr<ICoreWebView2Environment10> environment;
    std::vector<Ready> waiting;
    QStringList foldersToRemove;
};

Shared &shared()
{
    static Shared state;
    return state;
}

void giveEnvironment(HRESULT code)
{
    const std::vector<Ready> waiting = std::exchange(shared().waiting, {});
    for (const Ready &ready : waiting)
        ready(code, shared().environment.Get());
}

// What a crash left of private views and of downloads without an answer.
void removeLeftovers()
{
    QDir folder(WebView2Runtime::dataFolder() + QStringLiteral("/EBWebView"));
    if (folder.exists(QStringLiteral("lockfile")))
        return; // another process of the program uses it
    const QStringList left = folder.entryList({kPrivateFolder + QLatin1Char('*')}, QDir::Dirs);
    for (const QString &name : left)
        QDir(folder.filePath(name)).removeRecursively();
    QDir(WebView2Runtime::waitingDownloadsFolder()).removeRecursively();
}

QString ownFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/WebView2");
}

void removeFolders()
{
    const QStringList folders = std::exchange(shared().foldersToRemove, {});
    for (const QString &folder : folders) {
        if (!QDir(folder).removeRecursively())
            shared().foldersToRemove.append(folder);
    }
}

void useEnvironment(ICoreWebView2Environment10 *environment)
{
    shared().environment = environment;
    // The engine ends a while after its last view.
    EventRegistrationToken token = {};
    environment->add_BrowserProcessExited(Callback<ICoreWebView2BrowserProcessExitedEventHandler>(
        [](ICoreWebView2Environment *, ICoreWebView2BrowserProcessExitedEventArgs *args) -> HRESULT {
            trace(QStringLiteral("engine %1 ended, kind %2").arg(valueOf(args, &ICoreWebView2BrowserProcessExitedEventArgs::get_BrowserProcessId))
                      .arg(int(valueOf(args, &ICoreWebView2BrowserProcessExitedEventArgs::get_BrowserProcessExitKind))));
            removeFolders();
            return S_OK;
        }).Get(), &token);
}

void createEnvironment()
{
    // Qt does this for its windows platform, but not for the offscreen one.
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    removeLeftovers();

    // Crash reports stay on this machine.
    const auto options = Make<CoreWebView2EnvironmentOptions>();
    ComPtr<ICoreWebView2EnvironmentOptions3> crashOptions;
    if (SUCCEEDED(options.As(&crashOptions)))
        crashOptions->put_IsCustomCrashReportingEnabled(TRUE);

    const QString netLog = qEnvironmentVariable("MWV_NETLOG");
    if (!netLog.isEmpty())
        options->put_AdditionalBrowserArguments(wide(QStringLiteral("--log-net-log=%1 --net-log-capture-mode=IncludeSensitive").arg(netLog)));
    const QString folder = QDir::toNativeSeparators(WebView2Runtime::dataFolder());
    const HRESULT code = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, wide(folder), options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [](HRESULT code, ICoreWebView2Environment *created) -> HRESULT {
                ComPtr<ICoreWebView2Environment10> environment;
                if (created)
                    code = created->QueryInterface(IID_PPV_ARGS(&environment));
                trace(QStringLiteral("env created %1 %2").arg(errorText(code)).arg(quintptr(environment.Get()), 0, 16));
                if (environment)
                    useEnvironment(environment.Get());
                giveEnvironment(code);
                return S_OK;
            }).Get());
    if (FAILED(code))
        giveEnvironment(code);
}

} // namespace

namespace WebView2Runtime {

QString version()
{
    // Asked again while there is none: it can be installed while the program runs.
    static QString known;
    if (known.isEmpty()) {
        LPWSTR text = nullptr;
        const HRESULT code = GetAvailableCoreWebView2BrowserVersionString(nullptr, &text);
        const QString found = takeText(text);
        int order = -1;
        if (SUCCEEDED(code) && !found.isEmpty()
            && SUCCEEDED(CompareBrowserVersions(wide(found), kOldestVersion, &order)) && order >= 0)
            known = found;
    }
    return known;
}

QString dataFolder()
{
    const QString named = qEnvironmentVariable("WEBVIEW2_USER_DATA_FOLDER");
    return named.isEmpty() ? ownFolder() : named;
}

QString waitingDownloadsFolder()
{
    return ownFolder() + QStringLiteral("/Downloads");
}

QString newPrivateProfile()
{
    return kPrivatePrefix + QUuid::createUuid().toString(QUuid::WithoutBraces);
}

void removeAfterEngine(const QString &folder)
{
    // Nothing else goes this way, whatever path comes: an empty one is the current folder.
    if (QDir(folder).dirName().startsWith(kPrivateFolder))
        shared().foldersToRemove.append(folder);
}

void withEnvironment(std::function<void(HRESULT, ICoreWebView2Environment10 *)> ready)
{
    if (shared().environment) {
        ready(S_OK, shared().environment.Get());
        return;
    }
    shared().waiting.push_back(std::move(ready));
    if (shared().waiting.size() > 1)
        return; // being created

    static const bool releasedAtExit = [] {
        qAddPostRoutine([] { shared() = Shared(); });
        return true;
    }();
    Q_UNUSED(releasedAtExit)
    createEnvironment();
}

void dropEnvironment(ICoreWebView2Environment10 *ended)
{
    trace(QStringLiteral("env %1 dropped, shared %2").arg(quintptr(ended), 0, 16).arg(quintptr(shared().environment.Get()), 0, 16));
    if (shared().environment.Get() == ended)
        shared().environment.Reset();
}

} // namespace WebView2Runtime
