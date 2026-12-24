#include "app/access.h"
#include <new>
#include "app/flyout.h"

namespace showme {

namespace {

// Ein bedienbares Element. Es merkt sich nur die Kennung und sieht bei jeder Frage neu nach.
class Part final : public IRawElementProviderSimple, public IRawElementProviderFragment, public IInvokeProvider, public IValueProvider, public ISelectionItemProvider, public IToggleProvider {
public:
    Part(Access& root, int id) : root_(root), id_(id) { root_.AddRef(); }

    IFACEMETHODIMP QueryInterface(REFIID id, void** out) override {
        if (id == __uuidof(IUnknown) || id == __uuidof(IRawElementProviderSimple)) *out = static_cast<IRawElementProviderSimple*>(this);
        else if (id == __uuidof(IRawElementProviderFragment)) *out = static_cast<IRawElementProviderFragment*>(this);
        else if (id == __uuidof(IInvokeProvider)) *out = static_cast<IInvokeProvider*>(this);
        else if (id == __uuidof(IValueProvider)) *out = static_cast<IValueProvider*>(this);
        else if (id == __uuidof(ISelectionItemProvider)) *out = static_cast<ISelectionItemProvider*>(this);
        else if (id == __uuidof(IToggleProvider)) *out = static_cast<IToggleProvider*>(this);
        else { *out = nullptr; return E_NOINTERFACE; }
        AddRef();
        return S_OK;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&count_)); }
    IFACEMETHODIMP_(ULONG) Release() override { const long n = InterlockedDecrement(&count_); if (!n) delete this; return static_cast<ULONG>(n); }

    IFACEMETHODIMP get_ProviderOptions(ProviderOptions* out) override { *out = static_cast<ProviderOptions>(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading); return S_OK; }
    IFACEMETHODIMP GetPatternProvider(PATTERNID p, IUnknown** out) override {
        *out = nullptr;
        const Element* e = element();
        if (!e) return UIA_E_ELEMENTNOTAVAILABLE;
        if (id_ >= act::kInfo) { if (p == UIA_ValuePatternId && e->value.size()) { *out = static_cast<IValueProvider*>(this); AddRef(); } return S_OK; }
        if (p == UIA_InvokePatternId) *out = static_cast<IInvokeProvider*>(this);
        else if (p == UIA_ValuePatternId && e->value.size()) *out = static_cast<IValueProvider*>(this);
        else if (p == UIA_SelectionItemPatternId && selectable()) *out = static_cast<ISelectionItemProvider*>(this);
        else if (p == UIA_TogglePatternId && toggles()) *out = static_cast<IToggleProvider*>(this);
        if (*out) AddRef();
        return S_OK;
    }
    IFACEMETHODIMP GetPropertyValue(PROPERTYID p, VARIANT* out) override {
        VariantInit(out);
        const Element* e = element();
        if (!e) return UIA_E_ELEMENTNOTAVAILABLE;
        auto boolean = [&](bool v) { out->vt = VT_BOOL; out->boolVal = v ? VARIANT_TRUE : VARIANT_FALSE; };
        switch (p) {
            case UIA_ControlTypePropertyId: out->vt = VT_I4; out->lVal = id_ >= act::kInfo ? UIA_TextControlTypeId : UIA_ButtonControlTypeId; break;
            case UIA_NamePropertyId: {
                Text t;
                t.add(e->name.c_str());
                if (e->value.size()) t.add(L", ").add(e->value.c_str());
                out->vt = VT_BSTR; out->bstrVal = SysAllocString(t.c_str());
                break;
            }
            case UIA_AutomationIdPropertyId: { Text t; t.number(id_, 0); out->vt = VT_BSTR; out->bstrVal = SysAllocString(t.c_str()); break; }
            case UIA_IsKeyboardFocusablePropertyId: boolean(id_ < act::kInfo); break;
            case UIA_IsEnabledPropertyId: { const Element* q = element(); boolean(q && !q->off); break; }
            case UIA_IsControlElementPropertyId: case UIA_IsContentElementPropertyId: boolean(true); break;
            case UIA_HasKeyboardFocusPropertyId: { IRawElementProviderFragment* f = nullptr; root_.GetFocus(&f); boolean(f && static_cast<Part*>(f)->id_ == id_); if (f) f->Release(); break; }
            default: break;
        }
        return S_OK;
    }
    IFACEMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple** out) override { *out = nullptr; return S_OK; }

    IFACEMETHODIMP Navigate(NavigateDirection d, IRawElementProviderFragment** out) override {
        *out = nullptr;
        const int i = index();
        if (i < 0) return UIA_E_ELEMENTNOTAVAILABLE;
        if (d == NavigateDirection_Parent) { *out = static_cast<IRawElementProviderFragment*>(&root_); root_.AddRef(); }
        else if (d == NavigateDirection_NextSibling) *out = root_.child(i + 1);
        else if (d == NavigateDirection_PreviousSibling) *out = root_.child(i - 1);
        return S_OK;
    }
    IFACEMETHODIMP GetRuntimeId(SAFEARRAY** out) override {
        *out = SafeArrayCreateVector(VT_I4, 0, 2);
        if (!*out) return E_OUTOFMEMORY;
        int v[] = {UiaAppendRuntimeId, id_};
        for (LONG i = 0; i < 2; ++i) SafeArrayPutElement(*out, &i, &v[i]);
        return S_OK;
    }
    IFACEMETHODIMP get_BoundingRectangle(UiaRect* out) override {
        const Element* e = element();
        if (!e) return UIA_E_ELEMENTNOTAVAILABLE;
        POINT at{};
        ClientToScreen(root_.window(), &at);
        const double k = root_.owner()->scale();
        *out = {at.x + e->x * k, at.y + e->y * k, e->w * k, e->h * k};
        return S_OK;
    }
    IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY** out) override { *out = nullptr; return S_OK; }
    IFACEMETHODIMP SetFocus() override { return element() ? S_OK : UIA_E_ELEMENTNOTAVAILABLE; }
    IFACEMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot** out) override { *out = &root_; root_.AddRef(); return S_OK; }

    IFACEMETHODIMP Invoke() override {
        if (!element() || id_ >= act::kInfo) return UIA_E_ELEMENTNOTAVAILABLE;
        if (element()->off) return UIA_E_ELEMENTNOTENABLED;
        root_.owner()->invoke(id_);
        return S_OK;
    }
    IFACEMETHODIMP SetValue(LPCWSTR) override { return UIA_E_NOTSUPPORTED; }
    IFACEMETHODIMP get_Value(BSTR* out) override { const Element* e = element(); *out = SysAllocString(e ? e->value.c_str() : L""); return S_OK; }
    IFACEMETHODIMP get_IsReadOnly(BOOL* out) override { *out = TRUE; return S_OK; }
    IFACEMETHODIMP Toggle() override { return Invoke(); }
    IFACEMETHODIMP get_ToggleState(ToggleState* out) override { const Element* e = element(); *out = e && e->selected ? ToggleState_On : ToggleState_Off; return S_OK; }
    IFACEMETHODIMP Select() override { const Element* e = element(); return e && e->selected ? S_OK : Invoke(); }
    IFACEMETHODIMP AddToSelection() override { return UIA_E_INVALIDOPERATION; }
    IFACEMETHODIMP RemoveFromSelection() override { return UIA_E_INVALIDOPERATION; }
    IFACEMETHODIMP get_IsSelected(BOOL* out) override { const Element* e = element(); *out = e && e->selected; return S_OK; }
    IFACEMETHODIMP get_SelectionContainer(IRawElementProviderSimple** out) override { *out = &root_; root_.AddRef(); return S_OK; }

private:
    ~Part() { root_.Release(); }
    int index() const { return root_.owner() ? root_.owner()->elements().find(id_) : -1; }
    const Element* element() const { const int i = index(); return i < 0 ? nullptr : &root_.owner()->elements().item[i]; }
    bool toggles() const { return id_ == act::kAutostart || id_ == act::kVendor || id_ == act::kNotify || id_ == act::kCpuTemp || (id_ >= act::kExtra && id_ < act::kExtra + kResources); }
    bool selectable() const {
        return id_ == act::kMinute || id_ == act::kTenMinutes || (id_ >= act::kDisk && id_ < act::kDisk + kMaxDisks) ||
               (id_ >= act::kNet && id_ < act::kNet + kMaxNets) || (id_ >= act::kAppIcon && id_ < act::kAppIcon + 4) ||
               (id_ >= act::kLanguage && id_ < act::kLanguage + 3);
    }

    Access& root_;
    const int id_;
    long count_ = 1;
};

} // namespace

Access::Access(Flyout& owner) : owner_(&owner), window_(owner.window()) {}

LRESULT Access::answer(HWND w, WPARAM a, LPARAM b) { return UiaReturnRawElementProvider(w, a, b, this); }

void Access::detach(HWND w) {
    owner_ = nullptr;
    UiaReturnRawElementProvider(w, 0, 0, nullptr);
    UiaDisconnectProvider(this);
    Release();
}

IRawElementProviderFragment* Access::child(int index) {
    if (!owner_ || index < 0 || index >= owner_->elements().count) return nullptr;
    return new (std::nothrow) Part(*this, owner_->elements().item[index].id);
}

void Access::pageChanged() { focus_ = -1; UiaRaiseStructureChangedEvent(this, StructureChangeType_ChildrenInvalidated, nullptr, 0); }

void Access::focused(int id) {
    focus_ = id;
    IRawElementProviderFragment* f = nullptr;
    GetFocus(&f);
    if (!f) return;
    IRawElementProviderSimple* s = nullptr;
    if (SUCCEEDED(f->QueryInterface(&s))) { UiaRaiseAutomationEvent(s, UIA_AutomationFocusChangedEventId); s->Release(); }
    f->Release();
}

void Access::changed(int id) {
    const int i = owner_ ? owner_->elements().find(id) : -1;
    if (i < 0) return;
    if (IRawElementProviderFragment* f = child(i)) {
        IRawElementProviderSimple* s = nullptr;
        if (SUCCEEDED(f->QueryInterface(&s))) { UiaRaiseAutomationEvent(s, UIA_Invoke_InvokedEventId); s->Release(); }
        f->Release();
    }
}

IFACEMETHODIMP Access::QueryInterface(REFIID id, void** out) {
    if (id == __uuidof(IUnknown) || id == __uuidof(IRawElementProviderSimple)) *out = static_cast<IRawElementProviderSimple*>(this);
    else if (id == __uuidof(IRawElementProviderFragment)) *out = static_cast<IRawElementProviderFragment*>(this);
    else if (id == __uuidof(IRawElementProviderFragmentRoot)) *out = static_cast<IRawElementProviderFragmentRoot*>(this);
    else { *out = nullptr; return E_NOINTERFACE; }
    AddRef();
    return S_OK;
}

IFACEMETHODIMP_(ULONG) Access::Release() {
    const long n = InterlockedDecrement(&count_);
    if (!n) delete this;
    return static_cast<ULONG>(n);
}

IFACEMETHODIMP Access::get_ProviderOptions(ProviderOptions* out) {
    *out = static_cast<ProviderOptions>(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);
    return S_OK;
}

IFACEMETHODIMP Access::GetPropertyValue(PROPERTYID id, VARIANT* out) {
    VariantInit(out);
    if (id == UIA_NamePropertyId) { out->vt = VT_BSTR; out->bstrVal = SysAllocString(L"Show Me"); }
    else if (id == UIA_ControlTypePropertyId) { out->vt = VT_I4; out->lVal = UIA_WindowControlTypeId; }
    return S_OK;
}

IFACEMETHODIMP Access::get_HostRawElementProvider(IRawElementProviderSimple** out) {
    if (!owner_) { *out = nullptr; return UIA_E_ELEMENTNOTAVAILABLE; }
    return UiaHostProviderFromHwnd(window_, out);
}

IFACEMETHODIMP Access::Navigate(NavigateDirection d, IRawElementProviderFragment** out) {
    *out = nullptr;
    if (!owner_) return UIA_E_ELEMENTNOTAVAILABLE;
    if (d == NavigateDirection_FirstChild) *out = child(0);
    else if (d == NavigateDirection_LastChild) *out = child(owner_->elements().count - 1);
    return S_OK;
}

IFACEMETHODIMP Access::get_BoundingRectangle(UiaRect* out) {
    RECT r{};
    GetWindowRect(window_, &r);
    *out = {static_cast<double>(r.left), static_cast<double>(r.top), static_cast<double>(r.right - r.left), static_cast<double>(r.bottom - r.top)};
    return S_OK;
}

IFACEMETHODIMP Access::ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** out) {
    *out = nullptr;
    if (!owner_) return UIA_E_ELEMENTNOTAVAILABLE;
    POINT p{static_cast<long>(x), static_cast<long>(y)};
    ScreenToClient(window_, &p);
    *out = child(owner_->elements().hit(static_cast<float>(p.x) / owner_->scale(), static_cast<float>(p.y) / owner_->scale(), true));
    if (!*out) { *out = this; AddRef(); }
    return S_OK;
}

IFACEMETHODIMP Access::GetFocus(IRawElementProviderFragment** out) {
    *out = owner_ && focus_ >= 0 ? child(owner_->elements().find(focus_)) : nullptr;
    return S_OK;
}

} // namespace showme
