#include "webview2runtime.h"

#include "webview2support.h"
#include "webview2view.h"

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
    QStringList freePrivateProfiles;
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

// Where the engine keeps the profiles.
QDir engineFolder()
{
    return QDir(WebView2Runtime::dataFolder() + QStringLiteral("/EBWebView"));
}

// What a crash left of private views and of downloads without an answer.
void removeLeftovers()
{
    const QDir folder = engineFolder();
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
        [environment](ICoreWebView2Environment *, ICoreWebView2BrowserProcessExitedEventArgs *) -> HRESULT {
            removeFolders();
            WebView2Runtime::dropEnvironment(environment);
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

    const bool isNew = !engineFolder().exists();
    const QString folder = QDir::toNativeSeparators(WebView2Runtime::dataFolder());
    const HRESULT code = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, wide(folder), options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [isNew](HRESULT code, ICoreWebView2Environment *created) -> HRESULT {
                ComPtr<ICoreWebView2Environment10> environment;
                if (created)
                    code = created->QueryInterface(IID_PPV_ARGS(&environment));
                const auto give = [environment, code]() {
                    if (environment)
                        useEnvironment(environment.Get());
                    giveEnvironment(code);
                };
                // An engine whose first profile has a name may stand still for five seconds.
                // In a new data folder it does so after an empty page.
                if (environment && !isNew)
                    showFirstPage(environment.Get(), give);
                else
                    give();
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

std::shared_ptr<QString> privateProfile()
{
    QStringList &free = shared().freePrivateProfiles;
    const std::shared_ptr<QString> name(
        new QString(free.isEmpty() ? kPrivatePrefix + QUuid::createUuid().toString(QUuid::WithoutBraces) : free.takeLast()),
        [](QString *used) {
            shared().freePrivateProfiles.append(*used);
            delete used;
        });
    shared().foldersToRemove.removeIf([&name](const QString &folder) { return folder.endsWith(*name); }); // in use again
    return name;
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
    if (shared().environment.Get() == ended)
        shared().environment.Reset();
}

} // namespace WebView2Runtime
