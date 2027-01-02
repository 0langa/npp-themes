#pragma once

#include <array>
#include <unordered_map>

#include <windows.h>

#include <commctrl.h>

#include "core/Theme.h"
#include "host/Host.h"
#include "ui/Canvas.h"

namespace nppthemes {

/// Light themes run in Notepad++'s dark mode, because only there it lets its window be colored. Its dark-mode icons are
/// made of light lines, though, which disappear on a light background. This turns the lines dark and keeps the colors.
class IconTint {
  public:
    explicit IconTint(const Host& host) : host_(host) {}
    ~IconTint() {
        stop();
    }
    IconTint(const IconTint&) = delete;
    IconTint& operator=(const IconTint&) = delete;

    void start(const Palette& palette);
    void stop();
    /// A toolbar or tab bar may have appeared.
    void consider(HWND window);

  private:
    enum Kind : std::size_t { Normal, Hot, Disabled, Pressed, KindCount };
    struct Toolbar {
        std::array<HIMAGELIST, KindCount> original{};
        std::array<HIMAGELIST, KindCount> tinted{};
    };

    static LRESULT CALLBACK toolbarProcedure(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    static LRESULT CALLBACK tabsProcedure(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    void setLists(HWND toolbar);
    [[nodiscard]] HIMAGELIST tint(HIMAGELIST original) const;
    void paintTabs(HWND tabs);
    void strengthen(const RECT& area, const BackBuffer& picture) const;

    const Host& host_;
    Palette palette_{};
    bool active_{};
    bool passing_{}; // own messages to a toolbar go straight through
    std::unordered_map<HWND, Toolbar> toolbars_;
    BackBuffer buffer_;
};

} // namespace nppthemes
