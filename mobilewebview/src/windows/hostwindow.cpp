#include "hostwindow.h"

#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#include <QHash>
#include <QPlatformSurfaceEvent>

#include <utility>

namespace {

// A page is a window of another process inside of ours. Qt would take a move of
// the keyboard there for leaving the program, so it does not learn about it, and
// then has to be told when the user really leaves.
class KeyboardFilter final : public QAbstractNativeEventFilter
{
public:
    static KeyboardFilter &instance()
    {
        static KeyboardFilter filter;
        return filter;
    }

    void add(HWND window)
    {
        if (m_windows.isEmpty())
            QCoreApplication::instance()->installNativeEventFilter(this);
        ++m_windows[window].views;
    }

    void remove(HWND window, const HostWindow *view)
    {
        const auto it = m_windows.find(window);
        if (it != m_windows.end()) {
            if (it->owner == view)
                it->owner = nullptr;
            if (--it->views == 0)
                m_windows.erase(it);
        }
        if (m_windows.isEmpty() && QCoreApplication::instance())
            QCoreApplication::instance()->removeNativeEventFilter(this);
    }

    void setOwner(HWND window, const HostWindow *view)
    {
        const auto it = m_windows.find(window);
        if (it != m_windows.end())
            it->owner = view;
    }

    // From the page of the view, or from any page.
    void take(HWND window, const HostWindow *view = nullptr)
    {
        const auto it = m_windows.find(window);
        if (it == m_windows.end() || (view && it->owner != view))
            return;
        it->page = nullptr;
        if (IsChild(window, GetFocus()))
            SetFocus(window);
    }

    bool nativeEventFilter(const QByteArray &, void *message, qintptr *) override
    {
        const MSG *event = static_cast<const MSG *>(message);
        const auto it = m_windows.find(event->hwnd);
        if (it == m_windows.end())
            return false;

        switch (event->message) {
        case WM_KILLFOCUS:
            if (!IsChild(event->hwnd, HWND(event->wParam)))
                return false;
            it->page = HWND(event->wParam);
            it->left = false;
            return true;
        case WM_ACTIVATE:
            if (LOWORD(event->wParam) == WA_INACTIVE && it->page && !it->left) {
                it->left = true;
                // It may have gone from page to page.
                if (const HWND last = GetFocus(); IsChild(event->hwnd, last) && qEnvironmentVariable("MWV_VARIANT") != QLatin1String("firstpage"))
                    it->page = last;
                SendMessageW(event->hwnd, WM_KILLFOCUS, 0, 0);
            }
            return false;
        case WM_SETFOCUS:
            if (it->left) {
                QMetaObject::invokeMethod(QCoreApplication::instance(), [this, host = event->hwnd]() { giveBack(host); },
                                          Qt::QueuedConnection);
            } else {
                it->page = nullptr;
            }
            it->left = false;
            return false;
        default:
            return false;
        }
    }

private:
    struct Window
    {
        int views = 0;
        const HostWindow *owner = nullptr; // whose page got the keyboard last
        HWND page = nullptr; // has the keyboard, or had it when the user left
        bool left = false;
    };

    // Back in the program: the page goes on with the keyboard, unless it was
    // taken meanwhile.
    void giveBack(HWND window)
    {
        const auto it = m_windows.find(window);
        const HWND page = it == m_windows.end() ? nullptr : std::exchange(it->page, nullptr);
        if (GetFocus() == window && IsChild(window, page) && IsWindowVisible(page))
            SetFocus(page);
    }

    QHash<HWND, Window> m_windows;
};

} // namespace

HostWindow::HostWindow(QQuickWindow *window, std::function<void()> changed, std::function<void()> moved)
    : m_window(window)
    , m_changed(std::move(changed))
{
    setHandle(HWND(window->winId()));
    window->installEventFilter(this);
    connect(window, &QWindow::visibilityChanged, this, m_changed);
    connect(window, &QWindow::xChanged, this, moved);
    connect(window, &QWindow::yChanged, this, moved);
}

HostWindow::~HostWindow()
{
    takeKeyboard();
    setHandle(nullptr);
}

void HostWindow::setHandle(HWND handle)
{
    // The offscreen platform of Qt has only numbers for windows.
    if (!IsWindow(handle))
        handle = nullptr;
    if (m_handle == handle)
        return;
    if (m_handle)
        KeyboardFilter::instance().remove(m_handle, this);
    m_handle = handle;
    if (m_handle)
        KeyboardFilter::instance().add(m_handle);
}

bool HostWindow::isShown() const
{
    return m_handle && m_window && m_window->visibility() != QWindow::Hidden
        && m_window->visibility() != QWindow::Minimized;
}

void HostWindow::pageGotKeyboard()
{
    KeyboardFilter::instance().setOwner(m_handle, this);
}

void HostWindow::takeKeyboard()
{
    KeyboardFilter::instance().take(m_handle, this);
}

bool HostWindow::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::PlatformSurface:
        if (static_cast<QPlatformSurfaceEvent *>(event)->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated)
            setHandle(HWND(m_window->winId()));
        else
            setHandle(nullptr);
        m_changed();
        break;
    case QEvent::MouseButtonPress:
    case QEvent::TouchBegin:
    case QEvent::TabletPress:
        // Windows leaves the keyboard with the page when the scene is clicked.
        KeyboardFilter::instance().take(m_handle);
        break;
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}
