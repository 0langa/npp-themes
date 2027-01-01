#pragma once

#include <span>
#include <string>

#include <windows.h>

#include "core/Settings.h"
#include "host/Host.h"

namespace nppthemes {

/// The submenu of the presets. Notepad++ lists the commands of a plugin in one row and under the names they had at the
/// start, so those of the presets move into a menu of their own, where they are called what the user calls them.
class PresetMenu {
  public:
    /// Commands for the first presets, and the two that are always there.
    struct Commands {
        std::span<const int> presets;
        int next{};
        int manage{};
    };

    /// Moves the commands behind another one in the plugin's menu.
    void create(const Host& host, const Commands& commands, int after);
    /// Fills the menu in again, right before it opens.
    void fill(const Host& host, const Commands& commands, const Settings& settings) const;
    [[nodiscard]] bool is(HMENU menu) const {
        return menu_ != nullptr && menu == menu_;
    }

  private:
    HMENU menu_{};
};

} // namespace nppthemes
