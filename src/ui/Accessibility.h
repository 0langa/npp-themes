#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <windows.h>

#include "ui/Ui.h"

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

    struct State;

  private:
    std::shared_ptr<State> state_;
};

} // namespace nppthemes
