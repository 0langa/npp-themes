#include "ui/Accessibility.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

#include <ole2.h>

#include <initguid.h> // PROPID_ACC_NAME is in no library

#include <oleacc.h>
#include <uiautomation.h>
#include <wrl/client.h>
#include <wrl/implements.h>

namespace nppthemes {

using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;

/// What the window shows, shared with the objects handed out to screen readers. They may outlive the window.
struct Accessibility::State {
    HWND window{};
    std::function<void(const Ui::Action&)> perform;
    std::vector<WidgetInfo> widgets;
    WidgetId focused{};
    float scale{1.0f};

    [[nodiscard]] const WidgetInfo* find(WidgetId id) const {
        const auto found =
            std::find_if(widgets.begin(), widgets.end(), [id](const WidgetInfo& widget) { return widget.id == id; });
        return found == widgets.end() ? nullptr : &*found;
    }
    /// Not while a dialog is open, which would not notice what changes behind it.
    [[nodiscard]] bool usable() const {
        return ::IsWindowEnabled(::GetAncestor(window, GA_ROOT)) != FALSE;
    }
};

namespace {

using State = Accessibility::State;

[[nodiscard]] BSTR toBstr(const std::wstring& text) {
    return ::SysAllocStringLen(text.data(), static_cast<UINT>(text.size()));
}

[[nodiscard]] VARIANT variantOf(const std::wstring& text) {
    VARIANT result{};
    result.vt = VT_BSTR;
    result.bstrVal = toBstr(text);
    return result;
}

[[nodiscard]] VARIANT variantOf(bool value) {
    VARIANT result{};
    result.vt = VT_BOOL;
    result.boolVal = value ? VARIANT_TRUE : VARIANT_FALSE;
    return result;
}

[[nodiscard]] VARIANT variantOf(long value) {
    VARIANT result{};
    result.vt = VT_I4;
    result.lVal = value;
    return result;
}

[[nodiscard]] long controlType(WidgetRole role) {
    switch (role) {
    case WidgetRole::Button:
        return UIA_ButtonControlTypeId;
    case WidgetRole::Toggle:
        return UIA_CheckBoxControlTypeId;
    case WidgetRole::Choice:
        return UIA_RadioButtonControlTypeId;
    case WidgetRole::List:
        return UIA_ComboBoxControlTypeId;
    case WidgetRole::Slider:
        return UIA_SliderControlTypeId;
    case WidgetRole::TextField:
        return UIA_EditControlTypeId;
    case WidgetRole::Color:
        return UIA_ButtonControlTypeId;
    case WidgetRole::Tab:
        return UIA_TabItemControlTypeId;
    case WidgetRole::Card:
        return UIA_ListItemControlTypeId;
    case WidgetRole::Text:
    case WidgetRole::Heading:
        break;
    }
    return UIA_TextControlTypeId;
}

[[nodiscard]] bool isSelectable(WidgetRole role) {
    return role == WidgetRole::Choice || role == WidgetRole::Tab || role == WidgetRole::Card;
}

[[nodiscard]] bool hasText(WidgetRole role) {
    return role == WidgetRole::List || role == WidgetRole::TextField || role == WidgetRole::Color;
}

class Root;

/// One widget.
class Element : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IRawElementProviderSimple,
                                    IRawElementProviderFragment, IInvokeProvider, IToggleProvider, IRangeValueProvider,
                                    IValueProvider, ISelectionItemProvider> {
  public:
    Element(std::shared_ptr<State> state, WidgetId id) : state_(std::move(state)), id_(id) {}

    // IRawElementProviderSimple
    IFACEMETHODIMP get_ProviderOptions(ProviderOptions* options) override {
        *options = static_cast<ProviderOptions>(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);
        return S_OK;
    }
    IFACEMETHODIMP GetPatternProvider(PATTERNID pattern, IUnknown** provider) override {
        *provider = nullptr;
        const auto* widget = info();
        if (widget == nullptr) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        const WidgetRole role = widget->role;
        const bool invokes = role == WidgetRole::Button || role == WidgetRole::Color || role == WidgetRole::List ||
                             role == WidgetRole::Card || role == WidgetRole::Tab;
        if (pattern == UIA_InvokePatternId && invokes) {
            *provider = static_cast<IInvokeProvider*>(this);
        } else if (pattern == UIA_TogglePatternId && role == WidgetRole::Toggle) {
            *provider = static_cast<IToggleProvider*>(this);
        } else if (pattern == UIA_RangeValuePatternId && role == WidgetRole::Slider) {
            *provider = static_cast<IRangeValueProvider*>(this);
        } else if (pattern == UIA_ValuePatternId && hasText(role)) {
            *provider = static_cast<IValueProvider*>(this);
        } else if (pattern == UIA_SelectionItemPatternId && isSelectable(role)) {
            *provider = static_cast<ISelectionItemProvider*>(this);
        }
        if (*provider != nullptr) {
            (*provider)->AddRef();
        }
        return S_OK;
    }
    IFACEMETHODIMP GetPropertyValue(PROPERTYID property, VARIANT* result) override {
        result->vt = VT_EMPTY;
        const auto* widget = info();
        if (widget == nullptr) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        switch (property) {
        case UIA_ControlTypePropertyId:
            *result = variantOf(controlType(widget->role));
            break;
        case UIA_NamePropertyId:
            *result = variantOf(widget->name);
            break;
        case UIA_HelpTextPropertyId:
            *result = variantOf(widget->help);
            break;
        case UIA_AutomationIdPropertyId:
            *result = variantOf(std::to_wstring(widget->id));
            break;
        case UIA_IsEnabledPropertyId:
            *result = variantOf(widget->enabled && state_->usable());
            break;
        case UIA_IsOffscreenPropertyId:
            *result = variantOf(widget->shown.empty());
            break;
        case UIA_IsKeyboardFocusablePropertyId:
            *result = variantOf(widget->focusable && widget->enabled);
            break;
        case UIA_HasKeyboardFocusPropertyId:
            *result = variantOf(state_->focused == id_);
            break;
        case UIA_IsControlElementPropertyId:
        case UIA_IsContentElementPropertyId:
            *result = variantOf(true);
            break;
        case UIA_HeadingLevelPropertyId:
            if (widget->role == WidgetRole::Heading) {
                *result = variantOf(static_cast<long>(HeadingLevel1));
            }
            break;
        default:
            break;
        }
        return S_OK;
    }
    IFACEMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple** provider) override {
        *provider = nullptr;
        return S_OK;
    }

    // IRawElementProviderFragment
    IFACEMETHODIMP Navigate(NavigateDirection direction, IRawElementProviderFragment** fragment) override;
    IFACEMETHODIMP GetRuntimeId(SAFEARRAY** id) override {
        int parts[] = {UiaAppendRuntimeId, static_cast<int>(id_)};
        *id = ::SafeArrayCreateVector(VT_I4, 0, 2);
        if (*id == nullptr) {
            return E_OUTOFMEMORY;
        }
        for (LONG i = 0; i < 2; ++i) {
            ::SafeArrayPutElement(*id, &i, &parts[i]);
        }
        return S_OK;
    }
    IFACEMETHODIMP get_BoundingRectangle(UiaRect* area) override {
        const auto* widget = info();
        if (widget == nullptr) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        POINT origin{};
        ::ClientToScreen(state_->window, &origin);
        const double scale = state_->scale;
        *area = {origin.x + widget->area.x * scale, origin.y + widget->area.y * scale, widget->area.w * scale,
                 widget->area.h * scale};
        return S_OK;
    }
    IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY** roots) override {
        *roots = nullptr;
        return S_OK;
    }
    IFACEMETHODIMP SetFocus() override {
        const auto* widget = info();
        if (widget != nullptr && !widget->focusable) {
            return UIA_E_INVALIDOPERATION;
        }
        return perform({.id = id_, .onlyFocus = true});
    }
    IFACEMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot** root) override;

    // Patterns
    IFACEMETHODIMP Invoke() override {
        return perform({.id = id_});
    }
    IFACEMETHODIMP Toggle() override {
        return perform({.id = id_});
    }
    IFACEMETHODIMP get_ToggleState(ToggleState* toggle) override {
        const auto* widget = info();
        *toggle = widget != nullptr && widget->on ? ToggleState_On : ToggleState_Off;
        return S_OK;
    }
    IFACEMETHODIMP Select() override {
        return perform({.id = id_});
    }
    IFACEMETHODIMP AddToSelection() override {
        return perform({.id = id_});
    }
    IFACEMETHODIMP RemoveFromSelection() override {
        return UIA_E_INVALIDOPERATION;
    }
    IFACEMETHODIMP get_IsSelected(BOOL* selected) override {
        const auto* widget = info();
        *selected = widget != nullptr && widget->on;
        return S_OK;
    }
    IFACEMETHODIMP get_SelectionContainer(IRawElementProviderSimple** container) override {
        *container = nullptr;
        return S_OK;
    }
    IFACEMETHODIMP SetValue(double wanted) override {
        return perform({.id = id_, .number = static_cast<float>(wanted)});
    }
    IFACEMETHODIMP get_Value(double* result) override {
        return number(result, &WidgetInfo::number);
    }
    IFACEMETHODIMP get_Minimum(double* result) override {
        return number(result, &WidgetInfo::minimum);
    }
    IFACEMETHODIMP get_Maximum(double* result) override {
        return number(result, &WidgetInfo::maximum);
    }
    IFACEMETHODIMP get_SmallChange(double* result) override {
        return number(result, &WidgetInfo::step);
    }
    IFACEMETHODIMP get_LargeChange(double* result) override {
        return number(result, &WidgetInfo::step);
    }
    IFACEMETHODIMP SetValue(LPCWSTR wanted) override {
        const auto* widget = info();
        if (widget != nullptr && widget->role != WidgetRole::TextField) {
            return UIA_E_INVALIDOPERATION;
        }
        return perform({.id = id_, .text = wanted != nullptr ? wanted : L""});
    }
    IFACEMETHODIMP get_Value(BSTR* result) override {
        const auto* widget = info();
        *result = widget != nullptr ? toBstr(widget->value) : nullptr;
        return S_OK;
    }
    IFACEMETHODIMP get_IsReadOnly(BOOL* readOnly) override {
        const auto* widget = info();
        *readOnly = widget == nullptr || (widget->role != WidgetRole::Slider && widget->role != WidgetRole::TextField);
        return S_OK;
    }

  private:
    [[nodiscard]] const WidgetInfo* info() const {
        return state_->window != nullptr ? state_->find(id_) : nullptr;
    }
    HRESULT perform(const Ui::Action& action) {
        const auto* widget = info();
        if (widget == nullptr) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        if (!widget->enabled || !state_->usable()) {
            return UIA_E_ELEMENTNOTENABLED;
        }
        state_->perform(action);
        return S_OK;
    }
    HRESULT number(double* result, float WidgetInfo::* member) const {
        const auto* widget = info();
        *result = widget != nullptr ? widget->*member : 0.0;
        return S_OK;
    }

    std::shared_ptr<State> state_;
    WidgetId id_;
};

/// The window itself.
class Root : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IRawElementProviderSimple, IRawElementProviderFragment,
                                 IRawElementProviderFragmentRoot> {
  public:
    explicit Root(std::shared_ptr<State> state) : state_(std::move(state)) {}

    IFACEMETHODIMP get_ProviderOptions(ProviderOptions* options) override {
        *options = static_cast<ProviderOptions>(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);
        return S_OK;
    }
    IFACEMETHODIMP GetPatternProvider(PATTERNID, IUnknown** provider) override {
        *provider = nullptr;
        return S_OK;
    }
    IFACEMETHODIMP GetPropertyValue(PROPERTYID property, VARIANT* result) override {
        result->vt = VT_EMPTY;
        if (property == UIA_ControlTypePropertyId) {
            *result = variantOf(static_cast<long>(UIA_WindowControlTypeId));
        }
        return S_OK;
    }
    IFACEMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple** provider) override {
        return state_->window != nullptr ? ::UiaHostProviderFromHwnd(state_->window, provider)
                                         : UIA_E_ELEMENTNOTAVAILABLE;
    }
    IFACEMETHODIMP Navigate(NavigateDirection direction, IRawElementProviderFragment** fragment) override {
        *fragment = nullptr;
        if (!state_->widgets.empty()) {
            if (direction == NavigateDirection_FirstChild) {
                *fragment = Make<Element>(state_, state_->widgets.front().id).Detach();
            } else if (direction == NavigateDirection_LastChild) {
                *fragment = Make<Element>(state_, state_->widgets.back().id).Detach();
            }
        }
        return S_OK;
    }
    IFACEMETHODIMP GetRuntimeId(SAFEARRAY** id) override {
        *id = nullptr; // Windows knows the window
        return S_OK;
    }
    IFACEMETHODIMP get_BoundingRectangle(UiaRect* area) override {
        RECT client{};
        POINT origin{};
        ::GetClientRect(state_->window, &client);
        ::ClientToScreen(state_->window, &origin);
        *area = {static_cast<double>(origin.x), static_cast<double>(origin.y), static_cast<double>(client.right),
                 static_cast<double>(client.bottom)};
        return S_OK;
    }
    IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY** roots) override {
        *roots = nullptr;
        return S_OK;
    }
    IFACEMETHODIMP SetFocus() override {
        return S_OK;
    }
    IFACEMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot** root) override {
        return QueryInterface(IID_PPV_ARGS(root));
    }
    IFACEMETHODIMP ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** fragment) override {
        *fragment = nullptr;
        POINT origin{};
        ::ClientToScreen(state_->window, &origin);
        const Point point{static_cast<float>(x - origin.x) / state_->scale,
                          static_cast<float>(y - origin.y) / state_->scale};
        // The last ones are drawn on top.
        for (auto widget = state_->widgets.rbegin(); widget != state_->widgets.rend(); ++widget) {
            if (widget->shown.contains(point)) {
                *fragment = Make<Element>(state_, widget->id).Detach();
                break;
            }
        }
        return S_OK;
    }
    IFACEMETHODIMP GetFocus(IRawElementProviderFragment** fragment) override {
        *fragment =
            state_->find(state_->focused) != nullptr ? Make<Element>(state_, state_->focused).Detach() : nullptr;
        return S_OK;
    }

  private:
    std::shared_ptr<State> state_;
};

IFACEMETHODIMP Element::Navigate(NavigateDirection direction, IRawElementProviderFragment** fragment) {
    *fragment = nullptr;
    const auto* widget = info();
    if (widget == nullptr) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    const auto index = widget - state_->widgets.data();
    const auto count = static_cast<std::ptrdiff_t>(state_->widgets.size());
    if (direction == NavigateDirection_Parent) {
        return Make<Root>(state_).CopyTo(fragment);
    }
    const auto next = direction == NavigateDirection_NextSibling       ? index + 1
                      : direction == NavigateDirection_PreviousSibling ? index - 1
                                                                       : -1;
    if (next >= 0 && next < count) {
        *fragment = Make<Element>(state_, state_->widgets[static_cast<std::size_t>(next)].id).Detach();
    }
    return S_OK;
}

IFACEMETHODIMP Element::get_FragmentRoot(IRawElementProviderFragmentRoot** root) {
    return Make<Root>(state_).CopyTo(root);
}

} // namespace

Accessibility::Accessibility(HWND window, std::function<void(const Ui::Action&)> perform)
    : state_(std::make_shared<State>()) {
    state_->window = window;
    state_->perform = std::move(perform);
}

Accessibility::~Accessibility() {
    // Objects that are still held by a screen reader report from now on that they are gone.
    ::UiaReturnRawElementProvider(state_->window, 0, 0, nullptr);
    state_->window = nullptr;
    state_->perform = nullptr;
    state_->widgets.clear();
}

void Accessibility::setName(HWND control, const std::wstring& name) {
    ComPtr<IAccPropServices> services;
    if (SUCCEEDED(::CoCreateInstance(CLSID_AccPropServices, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&services)))) {
        services->SetHwndPropStr(control, static_cast<DWORD>(OBJID_CLIENT), CHILDID_SELF, PROPID_ACC_NAME,
                                 name.c_str());
    }
}

void Accessibility::clearName(HWND control) {
    ComPtr<IAccPropServices> services;
    if (SUCCEEDED(::CoCreateInstance(CLSID_AccPropServices, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&services)))) {
        services->ClearHwndProps(control, static_cast<DWORD>(OBJID_CLIENT), CHILDID_SELF, &PROPID_ACC_NAME, 1);
    }
}

ComPtr<IRawElementProviderSimple> Accessibility::root() const {
    return Make<Root>(state_);
}

LRESULT Accessibility::answer(WPARAM wParam, LPARAM lParam) {
    return ::UiaReturnRawElementProvider(state_->window, wParam, lParam, root().Get());
}

void Accessibility::update(const std::vector<WidgetInfo>& widgets, WidgetId focused, float scale) {
    const auto before = std::exchange(state_->widgets, widgets);
    const WidgetId focusBefore = std::exchange(state_->focused, focused);
    state_->scale = scale;
    if (::UiaClientsAreListening() == FALSE) {
        return;
    }
    const bool sameWidgets = std::equal(before.begin(), before.end(), widgets.begin(), widgets.end(),
                                        [](const WidgetInfo& a, const WidgetInfo& b) { return a.id == b.id; });
    if (!sameWidgets) {
        const auto root = Make<Root>(state_);
        int id[] = {UiaAppendRuntimeId, 0};
        ::UiaRaiseStructureChangedEvent(root.Get(), StructureChangeType_ChildrenInvalidated, id, 2);
    } else {
        for (std::size_t i = 0; i < widgets.size(); ++i) {
            const auto& old = before[i];
            const auto& now = widgets[i];
            if (old.on == now.on && old.number == now.number && old.value == now.value) {
                continue;
            }
            const auto element = Make<Element>(state_, now.id);
            VARIANT from{};
            VARIANT to{};
            if (hasText(now.role)) {
                from = variantOf(old.value);
                to = variantOf(now.value);
                ::UiaRaiseAutomationPropertyChangedEvent(element.Get(), UIA_ValueValuePropertyId, from, to);
                ::VariantClear(&from);
                ::VariantClear(&to);
            } else if (now.role == WidgetRole::Slider) {
                from.vt = to.vt = VT_R8;
                from.dblVal = old.number;
                to.dblVal = now.number;
                ::UiaRaiseAutomationPropertyChangedEvent(element.Get(), UIA_RangeValueValuePropertyId, from, to);
            } else if (now.role == WidgetRole::Toggle) {
                from = variantOf(static_cast<long>(old.on ? ToggleState_On : ToggleState_Off));
                to = variantOf(static_cast<long>(now.on ? ToggleState_On : ToggleState_Off));
                ::UiaRaiseAutomationPropertyChangedEvent(element.Get(), UIA_ToggleToggleStatePropertyId, from, to);
            } else if (now.on && isSelectable(now.role)) {
                ::UiaRaiseAutomationEvent(element.Get(), UIA_SelectionItem_ElementSelectedEventId);
            }
        }
    }
    if (focused != focusBefore && state_->find(focused) != nullptr) {
        const auto element = Make<Element>(state_, focused);
        ::UiaRaiseAutomationEvent(element.Get(), UIA_AutomationFocusChangedEventId);
    }
}

} // namespace nppthemes
