#pragma once

#include "webview2headers.h"

#include <QObject>
#include <QPointer>
#include <QQuickWindow>

#include <functional>

/// The Qt window that shows a view.
class HostWindow final : public QObject
{
public:
    /// \a changed: got or lost its native window, was shown, hidden or minimised.
    HostWindow(QQuickWindow *window, std::function<void()> changed, std::function<void()> moved);
    ~HostWindow() override;

    QQuickWindow *window() const { return m_window; }
    /// Null while there is no native window.
    HWND handle() const { return m_handle; }
    bool isShown() const;

    /// The page of this view got the keyboard.
    void pageGotKeyboard();
    /// Gives the keyboard back to the Qt scene when the page of this view has it,
    /// or would get it back with the program.
    void takeKeyboard();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void setHandle(HWND handle);

    QPointer<QQuickWindow> m_window;
    std::function<void()> m_changed;
    HWND m_handle = nullptr;
};
