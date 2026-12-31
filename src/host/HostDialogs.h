#pragma once

#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include "host/Host.h"

namespace nppthemes {

/// Changes Notepad++'s own settings while it runs, by operating its Preferences dialog and Style Configurator
/// without showing them. Notepad++ applies and saves the changes itself, exactly as if the user had made them.
///
/// The control numbers are the ones Notepad++'s translation files refer to, so they stay the same between versions.
/// Every call checks that the control exists and is of the expected kind, and reports failure otherwise.
class HostDialogs {
  public:
    explicit HostDialogs(const Host& host) : host_(host) {}

    [[nodiscard]] bool has(int control);
    [[nodiscard]] std::optional<bool> checked(int control);
    bool setChecked(int control, bool on);
    /// Selects one of a group of radio buttons.
    bool choose(int control);

    [[nodiscard]] std::optional<int> comboIndex(int control);
    [[nodiscard]] std::optional<std::wstring> comboText(int control);
    bool setComboIndex(int control, int index);
    bool setComboText(int control, const std::wstring& text);

    [[nodiscard]] std::optional<int> sliderValue(int control);
    bool setSliderValue(int control, int value);

    [[nodiscard]] std::optional<std::wstring> text(int control);
    /// `notification` is what makes Notepad++ take over the text: EN_CHANGE or EN_KILLFOCUS.
    bool setText(int control, const std::wstring& value, WORD notification);

    /// Turns on dark mode with its own set of colors and fills them in.
    bool setColors(const HostColors& colors);
    /// Colors the toolbar icons. `whole` colors complete icons instead of their accents.
    bool setToolbarColor(Color color, bool whole);
    /// The color of the toolbar icons if it is not one of Notepad++'s own.
    [[nodiscard]] std::optional<Color> toolbarColor();

    /// Makes a theme file from the themes folder the active one. It is read again if it is active already.
    bool selectTheme(const std::wstring& name);

    /// The theme file in use, as the Style Configurator lists it.
    [[nodiscard]] std::optional<std::wstring> selectedTheme();

    /// True if Notepad++ wanted to tell the user to restart since the last call.
    [[nodiscard]] bool takeRestartRequest();

    /// The main window calls this for NPPM_INTERNAL_REFRESHDARKMODE. While several colors change in a row, only the
    /// last redraw is worth doing.
    [[nodiscard]] bool holdsRedraw(WPARAM kind);

    [[nodiscard]] static UINT redrawMessage();

  private:
    [[nodiscard]] HWND preferences();
    [[nodiscard]] HWND styleConfigurator();
    [[nodiscard]] HWND control(int id);
    [[nodiscard]] HWND control(int id, const wchar_t* className);
    [[nodiscard]] HWND toolbarColorButton();
    void notify(HWND control, WORD code) const;
    void pickColor(HWND button, Color color);

    const Host& host_;
    HWND preferences_{};
    HWND styleConfigurator_{};
    std::unordered_map<int, HWND> controls_;
    std::unordered_set<HWND> popups_; // color buttons whose popup exists
    bool restartRequested_{};
    bool holdRedraw_{};
    bool redrawPending_{};
};

} // namespace nppthemes
