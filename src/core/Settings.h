#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/Color.h"
#include "core/FrameOptions.h"
#include "core/StyleFile.h"
#include "core/Theme.h"

namespace nppthemes {

/// Which theme is used when.
struct Automation {
    enum class Mode : std::uint8_t { Off, FollowWindows, ByTime };

    Mode mode{Mode::Off};
    std::string lightTheme{"modern-light"};
    std::string darkTheme{"modern-dark"};
    int dayStart{7 * 60}; // minutes after midnight
    int nightStart{19 * 60};

    /// Whether the dark theme's turn has come.
    [[nodiscard]] bool wantsDark(bool windowsIsDark, int minutes) const;

    friend bool operator==(const Automation&, const Automation&) = default;
};

/// Replaces the accent color of every theme.
struct AccentChoice {
    enum class Source : std::uint8_t { Theme, Windows, Own };

    Source source{Source::Theme};
    Color own{rgb(0x7BD88F)};

    friend bool operator==(const AccentChoice&, const AccentChoice&) = default;
};

/// Colors of the toolbar icons.
enum class ToolbarIcons : std::uint8_t { NotepadPlusPlus, Accents, Whole };

/// An arrangement of window, toolbar, tabs and margins, without colors.
struct Layout {
    std::string name;
    FrameOptions frame;
    std::map<std::string, std::string> options; // ids of `NativeOption`s

    friend bool operator==(const Layout&, const Layout&) = default;
};

struct Settings {
    std::string theme; // empty while none is in use
    Automation automation;
    AccentChoice accent;
    ToolbarIcons toolbarIcons{ToolbarIcons::Accents};
    FrameOptions frame;
    TextOptions text;
    int lineSpacing{}; // extra pixels between lines
    bool adaptOwnLanguages{true};
    std::vector<std::string> favorites;
    std::vector<Layout> layouts;
    std::map<std::string, std::string> original; // how Notepad++ looked before the first change
    bool freshLook{};                            // instead of a theme, the look of a freshly installed Notepad++
    std::map<std::string, std::string> setAside; // options which that has replaced and which have yet to come back
    bool welcomed{};

    friend bool operator==(const Settings&, const Settings&) = default;
};

/// Values that are missing or make no sense keep their defaults. Throws std::invalid_argument when the text is not
/// JSON at all.
[[nodiscard]] Settings parseSettings(std::string_view json);
[[nodiscard]] std::string serializeSettings(const Settings& settings);

/// The settings together with what is kept elsewhere, for another computer.
struct Backup {
    Settings settings;
    std::map<std::string, std::string> options; // ids of `NativeOption`s
    std::string dialogFont;
    std::vector<Theme> themes; // the user's own
};

/// Nothing when the text holds something else, such as a theme.
[[nodiscard]] std::optional<Backup> parseBackup(std::string_view json);
[[nodiscard]] std::string serializeBackup(const Backup& backup);

} // namespace nppthemes
