#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "enginetest.h"

using namespace EngineTesting;

/// The page as a window inside the window of Qt, with QT_SCALE_FACTOR=1.5.
class WindowsWindowTest : public EngineTest
{
    Q_OBJECT

private slots:
    void pageFollowsQtScaleFactor();
    void programStaysActiveWhilePageHasTheKeyboard();
    void pageGetsTheKeyboardBackWithTheProgram();
    void lastPageGetsTheKeyboardBackWithTheProgram();
    void browserKeysDoNothing();
    void keysInTime_data();
    void keysInTime();
    void clickInTheSceneTakesTheKeyboard();
    void clickThatBringsTheProgramBackTakesTheKeyboard();
    void hiddenPageGivesTheKeyboardAway();
    void closedViewGivesTheKeyboardAway();
    void otherViewsLeaveTheKeyboardWithThePage();
    void pageShutMeanwhileGetsNoKeyboardBack();
};

namespace {

// A shown view with a page that has the keyboard.
class Shown
{
public:
    Shown()
    {
        attachToWindow(backend, window);
        server.setPage("/", "<input id=i autofocus>");
        ready = loadUrl(backend, server.url("/")) && QTest::qWaitForWindowActive(&window);
        host = HWND(window.winId());
        page = GetWindow(host, GW_CHILD);
    }

    bool giveKeyboardToPage()
    {
        SetFocus(page);
        return QTest::qWaitFor([this]() { return pageHasKeyboard(); }, kTimeoutMs);
    }
    bool pageHasKeyboard() { return IsChild(host, GetFocus()) && pageIsFocused() == QLatin1String("true"); }
    QString pageIsFocused() { return runJs(backend, QStringLiteral("String(document.hasFocus())")); }

    QQuickWindow window;
    MobileWebViewBackend backend;
    PageServer server;
    HWND host = nullptr;
    HWND page = nullptr;
    bool ready = false;
};

// The user goes there; SetActiveWindow() brings them back.
class OtherWindow
{
public:
    OtherWindow() { SetActiveWindow(m_window); }
    ~OtherWindow() { DestroyWindow(m_window); }

private:
    const HWND m_window = CreateWindowExW(0, L"STATIC", L"other", WS_POPUP | WS_VISIBLE, 0, 0, 50, 50,
                                          nullptr, nullptr, nullptr, nullptr);
};

} // namespace

void WindowsWindowTest::pageFollowsQtScaleFactor()
{
    Shown view;
    QVERIFY(view.page);
    view.backend.setPosition(QPointF(10, 20));
    view.backend.setSize(QSizeF(200, 100));

    const auto place = [&view]() {
        RECT rect = {};
        GetWindowRect(view.page, &rect);
        MapWindowPoints(nullptr, view.host, reinterpret_cast<POINT *>(&rect), 2);
        return QRect(QPoint(rect.left, rect.top), QSize(rect.right - rect.left, rect.bottom - rect.top));
    };
    const qreal ratio = view.window.devicePixelRatio();
    QTRY_COMPARE(place(), QRectF(10 * ratio, 20 * ratio, 200 * ratio, 100 * ratio).toRect());
    // One logical pixel of Qt spans one and a half of the page.
    QTRY_COMPARE(runJs(view.backend, QStringLiteral("innerWidth + 'x' + innerHeight")), QStringLiteral("300x150"));
}

void WindowsWindowTest::programStaysActiveWhilePageHasTheKeyboard()
{
    Shown view;
    QVERIFY(view.ready);
    QVERIFY(view.giveKeyboardToPage());

    QTest::qWait(200);
    QVERIFY(view.window.isActive());
    QCOMPARE(QGuiApplication::applicationState(), Qt::ApplicationActive);
}

void WindowsWindowTest::pageGetsTheKeyboardBackWithTheProgram()
{
    Shown view;
    QVERIFY(view.ready);
    QVERIFY(view.giveKeyboardToPage());

    OtherWindow other;
    QTRY_VERIFY(!view.window.isActive());
    QTRY_COMPARE(view.pageIsFocused(), QStringLiteral("false"));

    SetActiveWindow(view.host);
    QTRY_VERIFY(view.window.isActive());
    QTRY_VERIFY(view.pageHasKeyboard());
}

void WindowsWindowTest::lastPageGetsTheKeyboardBackWithTheProgram()
{
    Shown view;
    QVERIFY(view.ready);
    MobileWebViewBackend next;
    attachToWindow(next, view.window);
    QVERIFY(loadUrl(next, view.server.url("/")));
    const auto nextIsFocused = [&next]() { return runJs(next, QStringLiteral("String(document.hasFocus())")); };
    HWND nextPage = GetWindow(view.host, GW_CHILD);
    if (nextPage == view.page)
        nextPage = GetWindow(nextPage, GW_HWNDNEXT);

    QVERIFY(view.giveKeyboardToPage());
    SetFocus(nextPage);
    QTRY_COMPARE(nextIsFocused(), QStringLiteral("true"));

    OtherWindow other;
    QTRY_COMPARE(nextIsFocused(), QStringLiteral("false"));
    SetActiveWindow(view.host);
    QTRY_COMPARE(nextIsFocused(), QStringLiteral("true"));
}

void WindowsWindowTest::browserKeysDoNothing()
{
    Shown view;
    QVERIFY(view.ready);
    runJs(view.backend, QStringLiteral("addEventListener('keydown', e => fetch('/' + e.key, {keepalive: true}))"));

    // Windows gives the keys of the user to the window in front.
    const DWORD front = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
    AttachThreadInput(front, GetCurrentThreadId(), TRUE);
    SetForegroundWindow(view.host);
    AttachThreadInput(front, GetCurrentThreadId(), FALSE);
    QTRY_COMPARE(GetForegroundWindow(), view.host);
    QVERIFY(view.giveKeyboardToPage());

    const auto press = [](WORD key) {
        INPUT keys[2] = {};
        keys[0].type = keys[1].type = INPUT_KEYBOARD;
        keys[0].ki.wVk = keys[1].ki.wVk = key;
        keys[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, keys, sizeof(INPUT));
        QTest::qWait(100);
    };
    // Runtime 131 drops the keys of the first 0.2 s.
    const auto pageGetsKeys = [&]() {
        press('A');
        return view.server.requestCount("/a") > 0;
    };
    QVERIFY(QTest::qWaitFor(pageGetsKeys, kTimeoutMs));

    press(VK_F5);
    QTRY_COMPARE(view.server.requestCount("/F5"), 1);
    QTest::qWait(500);
    QCOMPARE(view.server.requestCount("/"), 1);
}

// Only for the trials: from when on do the keys of the user come to the page?
void WindowsWindowTest::keysInTime_data()
{
    QTest::addColumn<QString>("how");
    for (const char *how : {"focus", "focused", "back", "click"})
        QTest::newRow(how) << QString::fromLatin1(how);
}

void WindowsWindowTest::keysInTime()
{
    QFETCH(QString, how);
    const auto toFront = [](HWND window) {
        const DWORD front = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
        AttachThreadInput(front, GetCurrentThreadId(), TRUE);
        SetForegroundWindow(window);
        AttachThreadInput(front, GetCurrentThreadId(), FALSE);
    };
    const auto type = [](int key) {
        INPUT keys[2] = {};
        keys[0].type = keys[1].type = INPUT_KEYBOARD;
        keys[0].ki.wVk = keys[1].ki.wVk = WORD(key);
        keys[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, keys, sizeof(INPUT));
    };
    Shown view;
    QVERIFY(view.ready);
    runJs(view.backend, QStringLiteral("window.keys = ''; addEventListener('keydown', e => window.keys += e.key)"));
    toFront(view.host);
    QTest::qWait(300);
    if (how == QLatin1String("focus")) {
        SetFocus(view.page);
    } else if (how == QLatin1String("focused")) {
        QVERIFY(view.giveKeyboardToPage());
    } else if (how == QLatin1String("back")) {
        QVERIFY(view.giveKeyboardToPage());
        QTest::qWait(1000);
        const HWND other = CreateWindowExW(0, L"STATIC", L"other", WS_POPUP | WS_VISIBLE, 0, 0, 50, 50, nullptr, nullptr, nullptr, nullptr);
        toFront(other);
        QTRY_COMPARE(view.pageIsFocused(), QStringLiteral("false"));
        QTest::qWait(500);
        toFront(view.host);
        DestroyWindow(other);
    } else {
        SetWindowPos(view.host, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        RECT rect = {};
        GetWindowRect(view.page, &rect);
        SetCursorPos((rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2);
        INPUT mouse[2] = {};
        mouse[0].type = mouse[1].type = INPUT_MOUSE;
        mouse[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        mouse[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
        SendInput(2, mouse, sizeof(INPUT));
    }
    for (int key = 'A'; key <= 'Z'; ++key) {
        type(key);
        QTest::qWait(50);
    }
    QTest::qWait(1000);
    qInfo() << "ENDS" << how << "in front" << (GetForegroundWindow() == view.host) << "the page got" << runJs(view.backend, QStringLiteral("window.keys"));
}

void WindowsWindowTest::clickInTheSceneTakesTheKeyboard()
{
    Shown view;
    QVERIFY(view.ready);
    QVERIFY(view.giveKeyboardToPage());

    QTest::mouseClick(&view.window, Qt::LeftButton, {}, QPoint(400, 300));
    QTRY_COMPARE(GetFocus(), view.host);
    QTRY_COMPARE(view.pageIsFocused(), QStringLiteral("false"));
    QVERIFY(view.window.isActive());
}

void WindowsWindowTest::clickThatBringsTheProgramBackTakesTheKeyboard()
{
    Shown view;
    QVERIFY(view.ready);
    QVERIFY(view.giveKeyboardToPage());
    OtherWindow other;
    QTRY_COMPARE(view.pageIsFocused(), QStringLiteral("false"));

    SetActiveWindow(view.host);
    QTest::mouseClick(&view.window, Qt::LeftButton, {}, QPoint(400, 300));
    QTest::qWait(300);
    QCOMPARE(GetFocus(), view.host);
}

void WindowsWindowTest::hiddenPageGivesTheKeyboardAway()
{
    Shown view;
    QVERIFY(view.ready);
    QVERIFY(view.giveKeyboardToPage());
    view.backend.setInteractionEnabled(false);
    QTRY_COMPARE(GetFocus(), view.host);

    view.backend.setInteractionEnabled(true);
    QVERIFY(view.giveKeyboardToPage());
    view.backend.setVisible(false);
    QTRY_COMPARE(GetFocus(), view.host);
    QVERIFY(view.window.isActive());
}

void WindowsWindowTest::closedViewGivesTheKeyboardAway()
{
    Shown view;
    QVERIFY(view.ready);
    QVERIFY(view.giveKeyboardToPage());
    view.backend.setParentItem(nullptr);
    QTRY_COMPARE(GetFocus(), view.host);

    view.backend.setParentItem(view.window.contentItem());
    QTRY_VERIFY(GetWindow(view.host, GW_CHILD));
    view.page = GetWindow(view.host, GW_CHILD);
    QVERIFY(view.giveKeyboardToPage());
    view.backend.setOffTheRecord(true); // makes a new view
    QTRY_COMPARE(GetFocus(), view.host);
    QVERIFY(view.window.isActive());
}

void WindowsWindowTest::otherViewsLeaveTheKeyboardWithThePage()
{
    Shown view;
    QVERIFY(view.ready);
    QVERIFY(view.giveKeyboardToPage());
    {
        // Another tab comes up, is hidden and closed.
        MobileWebViewBackend other;
        attachToWindow(other, view.window);
        QVERIFY(loadUrl(other, view.server.url("/")));
        QTest::qWait(200);
        QVERIFY(view.pageHasKeyboard());

        other.setInteractionEnabled(false);
        other.setVisible(false);
        QSignalSpy pictured(&other, &MobileWebViewBackend::snapshotReady);
        other.requestSnapshot();
        QTRY_COMPARE_WITH_TIMEOUT(pictured.size(), 1, kTimeoutMs);
        QTest::qWait(200);
        QVERIFY(view.pageHasKeyboard());
    }
    QTest::qWait(200);
    QVERIFY(view.pageHasKeyboard());
}

void WindowsWindowTest::pageShutMeanwhileGetsNoKeyboardBack()
{
    Shown view;
    QVERIFY(view.ready);
    QVERIFY(view.giveKeyboardToPage());

    OtherWindow other;
    QTRY_COMPARE(view.pageIsFocused(), QStringLiteral("false"));
    view.backend.setInteractionEnabled(false);

    SetActiveWindow(view.host);
    QTRY_VERIFY(view.window.isActive());
    QTest::qWait(300);
    QCOMPARE(GetFocus(), view.host);
}

int main(int argc, char *argv[])
{
    qputenv("QT_SCALE_FACTOR", "1.5");
    QGuiApplication app(argc, argv);
    WindowsWindowTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_windows_window.moc"
