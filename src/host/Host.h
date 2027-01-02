#pragma once

#include <array>
#include <filesystem>
#include <optional>
#include <string>

#include <windows.h>

#include "PluginInterface.h"
#include "core/Color.h"

namespace nppthemes {

/// The twelve window colors Notepad++ itself has, in the order of NppDarkMode::Colors.
enum class HostColor : std::uint8_t {
    Content,
    Control,
    Hover,
    Dialog,
    Error,
    Text,
    DarkerText,
    DisabledText,
    Link,
    Edge,
    HoverEdge,
    DisabledEdge,
    Count
};
using HostColors = std::array<Color, static_cast<std::size_t>(HostColor::Count)>;

/// Asks Notepad++ about itself. Everything here is part of its public plugin interface.
class Host {
  public:
    void attach(const NppData& data) {
        data_ = data;
    }

    [[nodiscard]] HWND window() const {
        return data_._nppHandle;
    }
    [[nodiscard]] HWND editor(int view) const {
        return view == 0 ? data_._scintillaMainHandle : data_._scintillaSecondHandle;
    }
    [[nodiscard]] HWND currentEditor() const;

    /// 8.9.9.1 becomes 8991, 8.6 becomes 8600.
    [[nodiscard]] int version() const;
    [[nodiscard]] std::filesystem::path programFolder() const;
    /// Where config.xml and the user's themes are.
    [[nodiscard]] std::filesystem::path settingsFolder() const;
    [[nodiscard]] std::filesystem::path pluginSettingsFolder() const;

    [[nodiscard]] bool darkMode() const;
    [[nodiscard]] std::optional<HostColors> colors() const;
    [[nodiscard]] HMENU mainMenu() const;

    LRESULT send(UINT message, WPARAM wParam = 0, LPARAM lParam = 0) const {
        return ::SendMessageW(window(), message, wParam, lParam);
    }

  private:
    [[nodiscard]] std::filesystem::path folder(UINT message) const;

    NppData data_{};
};

} // namespace nppthemes
