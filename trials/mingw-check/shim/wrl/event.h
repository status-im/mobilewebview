// Just enough of WRL for a syntax check.
#pragma once
#include <wrl/client.h>
#include <utility>
namespace Microsoft { namespace WRL {
template <typename I, typename F, typename R, typename... A> struct ShimCallback final : public I
{
    explicit ShimCallback(F f) : m_f(std::move(f)) {}
    virtual ~ShimCallback() = default;
    STDMETHODIMP QueryInterface(REFIID, void **) override { return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return ULONG(++m_refs); }
    STDMETHODIMP_(ULONG) Release() override { const LONG left = --m_refs; if (!left) delete this; return ULONG(left); }
    R STDMETHODCALLTYPE Invoke(A... a) override { return m_f(a...); }
    F m_f;
    LONG m_refs = 1;
};
template <typename I, typename F, typename R, typename... A> ComPtr<I> shimCallback(F f, R (STDMETHODCALLTYPE I::*)(A...))
{
    ComPtr<I> made;
    made.Attach(new ShimCallback<I, F, R, A...>(std::move(f)));
    return made;
}
template <typename I, typename F> ComPtr<I> Callback(F f) { return shimCallback<I>(std::move(f), &I::Invoke); }
} }
