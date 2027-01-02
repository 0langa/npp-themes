#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <windows.h>

#include <oleacc.h>

#include "core/Theme.h"
#include "ui/Canvas.h"

namespace nppthemes {

/// The text of a menu entry as people see it: "&File" is shown as "File", "&&" as "&".
[[nodiscard]] std::wstring withoutAccessKey(std::wstring_view text);

/// Draws popup menus in the theme's colors. A menu is taken over while it is open and given back unchanged when it
/// closes, so Notepad++ and other plugins never notice.
class MenuPainter {
  public:
    /// No palette leaves menus to Windows.
    void setPalette(const Palette* palette);
    [[nodiscard]] bool active() const {
        return palette_ != nullptr;
    }

    /// Handles the menu messages of a window that opens menus. Empty when the message is not about them.
    [[nodiscard]] std::optional<LRESULT> handle(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

    /// Colors the frame of a menu window that has just appeared, and draws its entries if Windows could not.
    void styleMenuWindow(HWND menuWindow) const;

  private:
    struct Item {
        MSAAMENUINFO accessible{}; // has to come first: screen readers read the text from here
        std::wstring text;
        std::wstring label;
        std::wstring shortcut;
        bool separator{};
        bool submenu{};
        bool radio{};
        bool isDefault{};
        HBITMAP picture{};
        UINT originalType{};
        ULONG_PTR originalData{};
    };
    struct OpenMenu {
        std::vector<std::unique_ptr<Item>> items;
        HWND owner{};
        bool drawn{};
    };

    void takeOver(HWND owner, HMENU menu);
    void giveBack(HMENU menu);
    [[nodiscard]] bool measure(HWND window, MEASUREITEMSTRUCT& request);
    [[nodiscard]] bool draw(const DRAWITEMSTRUCT& request);
    [[nodiscard]] bool owns(ULONG_PTR data) const;
    [[nodiscard]] static std::optional<LRESULT> chooseByLetter(HMENU menu, wchar_t letter);

    const Palette* palette_{};
    std::unordered_map<HMENU, OpenMenu> open_;
    HBRUSH background_{};
    Canvas canvas_;
    float scale_{1.0f};
};

} // namespace nppthemes
