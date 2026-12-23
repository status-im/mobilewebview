#pragma once

#include "webview2headers.h"

#include <QCoreApplication>
#include <QObject>
#include <QString>

#include <cstdio>
#include <functional>
#include <memory>
#include <utility>

inline void trace(const QString &text)
{
    static const bool on = qEnvironmentVariableIsSet("MWV_TRACE");
    if (on) {
        fprintf(stderr, "TRACE %llu %s\n", GetTickCount64() % 1000000, qPrintable(text));
        fflush(stderr);
    }
}

/// The text in the form that Windows calls take. Lives as long as the string.
inline LPCWSTR wide(const QString &text)
{
    return reinterpret_cast<LPCWSTR>(text.utf16());
}

/// Copies a text that WebView2 allocated and frees it.
inline QString takeText(LPWSTR text)
{
    const QString copy = text ? QString::fromWCharArray(text) : QString();
    CoTaskMemFree(text);
    return copy;
}

/// Reads a property: valueOf(args, &ICoreWebView2ContentLoadingEventArgs::get_IsErrorPage).
template <class Object, class Interface, class Value>
Value valueOf(Object *object, HRESULT (STDMETHODCALLTYPE Interface::*get)(Value *))
{
    Value value = {};
    if (object)
        (static_cast<Interface *>(object)->*get)(&value);
    return value;
}

/// The same for a text.
template <class Object, class Interface>
QString textOf(Object *object, HRESULT (STDMETHODCALLTYPE Interface::*get)(LPWSTR *))
{
    return takeText(valueOf(object, get));
}

inline QString errorText(HRESULT code)
{
    return QStringLiteral("0x%1").arg(quint32(code), 8, 16, QLatin1Char('0'));
}

/// Tells the callbacks of WebView2 whether the view, or the backend, that they
/// belong to still lives, and takes their work to the event loop: a host may not
/// run in a callback.
class ViewGuard
{
public:
    ViewGuard() = default;
    explicit ViewGuard(QObject *context)
        : m_state(std::make_shared<State>(State{context, true}))
    {
    }

    bool alive() const { return m_state && m_state->alive; }
    void end()
    {
        if (m_state)
            m_state->alive = false;
    }

    /// Runs the work later, unless the view is gone by then.
    void post(std::function<void()> work) const
    {
        if (!alive())
            return;
        QMetaObject::invokeMethod(m_state->context, [guard = *this, work = std::move(work)]() {
            if (guard.alive())
                work();
        }, Qt::QueuedConnection);
    }

private:
    struct State
    {
        QObject *context;
        bool alive;
    };
    std::shared_ptr<State> m_state;
};

/// Subscribes to an event for as long as the view lives:
/// on(web, &ICoreWebView2::add_NewWindowRequested, guard, [](auto *args) { ... });
template <class Object, class Interface, class Handler, class Function>
void on(Object *object, HRESULT (STDMETHODCALLTYPE Interface::*add)(Handler *, EventRegistrationToken *),
        const ViewGuard &guard, Function function)
{
    EventRegistrationToken token = {};
    (static_cast<Interface *>(object)->*add)(
        Microsoft::WRL::Callback<Handler>([guard, function](auto *, auto *args) -> HRESULT {
            if (guard.alive())
                function(args);
            return S_OK;
        }).Get(), &token);
}

/// Runs the work when the last copy goes: the common end of several calls, also
/// of those that WebView2 drops unanswered.
inline std::shared_ptr<void> atEnd(std::function<void()> work)
{
    return std::shared_ptr<void>(nullptr, [work = std::move(work)](void *) { work(); });
}

/// An answer that is given exactly once. WebView2 drops the handler of a call
/// unused when the view closes first, and then the answer is a failure.
template <class... Values>
class Answer
{
public:
    using Function = std::function<void(HRESULT, Values...)>;

    explicit Answer(Function function)
        : m_function(std::move(function))
    {
    }
    ~Answer() { give(E_ABORT, Values()...); }
    Answer(const Answer &) = delete;
    Answer &operator=(const Answer &) = delete;

    void give(HRESULT code, Values... values)
    {
        if (const Function function = std::exchange(m_function, nullptr))
            function(code, values...);
    }

private:
    Function m_function;
};
