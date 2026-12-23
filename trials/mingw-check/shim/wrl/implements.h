// Just enough of WRL for a syntax check.
#pragma once
#include <wrl/client.h>
#include <utility>
namespace Microsoft { namespace WRL {
enum RuntimeClassType { WinRt = 1, ClassicCom = 2, WinRtClassicComMix = 3, InhibitWeakReference = 4 };
template <unsigned int Flags> struct RuntimeClassFlags { static const unsigned int value = Flags; };
template <typename Flags, typename... I> class Implements : public I... {};
template <typename First> struct ShimBase : public First {};
template <typename Flags, typename... I> class RuntimeClass : public I...
{
    LONG m_refs = 1;
public:
    STDMETHODIMP QueryInterface(REFIID, void **) override { return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return ULONG(++m_refs); }
    STDMETHODIMP_(ULONG) Release() override { const LONG left = --m_refs; if (!left) delete this; return ULONG(left); }
    virtual ~RuntimeClass() = default;
};
template <typename T, typename... A> ComPtr<T> Make(A &&...a) { ComPtr<T> made; made.Attach(new T(std::forward<A>(a)...)); return made; }
} }
