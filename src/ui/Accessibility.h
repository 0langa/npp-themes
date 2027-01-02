#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <windows.h>

#include <wrl/client.h>

#include "ui/Ui.h"

struct IRawElementProviderSimple;

namespace nppthemes {

/// Tells screen readers and other assistive software what the drawn window shows, through UI Automation.
class Accessibility {
  public:
    /// `perform` presses a widget or sets its value.
    Accessibility(HWND window, std::function<void(const Ui::Action&)> perform);
    ~Accessibility();
    Accessibility(const Accessibility&) = delete;
    Accessibility& operator=(const Accessibility&) = delete;

    /// The answer to WM_GETOBJECT.
    [[nodiscard]] LRESULT answer(WPARAM wParam, LPARAM lParam);
    /// Takes over what the last frame showed and reports the differences.
    void update(const std::vector<WidgetInfo>& widgets, WidgetId focused, float scale);
    /// Names a control of Windows that has no label of its own. The name has to be cleared before the control goes.
    static void setName(HWND control, const std::wstring& name);
    static void clearName(HWND control);
    /// What `answer` hands out: the window with its widgets.
    [[nodiscard]] Microsoft::WRL::ComPtr<IRawElementProviderSimple> root() const;

    struct State;

  private:
    std::shared_ptr<State> state_;
};

} // namespace nppthemes
