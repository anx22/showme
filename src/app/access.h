// UI Automation: macht die gezeichneten Elemente für Bildschirmleser als Schaltflächen mit Name und Wert sichtbar.
// Entsteht erst, wenn ein Hilfsprogramm danach fragt.
#pragma once
#include <windows.h>
#include <ole2.h>
#include <uiautomation.h>
#include "ui/view.h"

namespace showme {

class Flyout;

class Access final : public IRawElementProviderSimple, public IRawElementProviderFragmentRoot, public IRawElementProviderFragment {
public:
    static constexpr long kRootId = UiaRootObjectId;

    explicit Access(Flyout& owner);
    LRESULT answer(HWND w, WPARAM a, LPARAM b);
    void detach(HWND w);                 // Fenster schließt: Verbindung kappen und eigenen Verweis abgeben
    void pageChanged();
    void focused(int id);
    void changed(int id);

    // Nur im Fensterfaden aufgerufen, weil ProviderOptions_UseComThreading gesetzt ist.
    Flyout* owner() const { return owner_; }
    HWND window() const { return window_; }
    IRawElementProviderFragment* child(int index);

    IFACEMETHODIMP QueryInterface(REFIID id, void** out) override;
    IFACEMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&count_)); }
    IFACEMETHODIMP_(ULONG) Release() override;

    IFACEMETHODIMP get_ProviderOptions(ProviderOptions* out) override;
    IFACEMETHODIMP GetPatternProvider(PATTERNID, IUnknown** out) override { *out = nullptr; return S_OK; }
    IFACEMETHODIMP GetPropertyValue(PROPERTYID id, VARIANT* out) override;
    IFACEMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple** out) override;

    IFACEMETHODIMP Navigate(NavigateDirection d, IRawElementProviderFragment** out) override;
    IFACEMETHODIMP GetRuntimeId(SAFEARRAY** out) override { *out = nullptr; return S_OK; }
    IFACEMETHODIMP get_BoundingRectangle(UiaRect* out) override;
    IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY** out) override { *out = nullptr; return S_OK; }
    IFACEMETHODIMP SetFocus() override { return S_OK; }
    IFACEMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot** out) override { *out = this; AddRef(); return S_OK; }

    IFACEMETHODIMP ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** out) override;
    IFACEMETHODIMP GetFocus(IRawElementProviderFragment** out) override;

private:
    ~Access() = default;
    long count_ = 1;
    Flyout* owner_;
    HWND window_;
    int focus_ = -1;
};

} // namespace showme
