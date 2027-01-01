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
    std::string lightPreset; // takes the place of the theme unless it is empty
    std::string darkPreset;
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

/// The part of a look that the plugin itself is responsible for.
struct Appearance {
    std::string theme; // empty while none is in use
    bool freshLook{};  // instead of a theme, the look of a freshly installed Notepad++
    AccentChoice accent;
    ToolbarIcons toolbarIcons{ToolbarIcons::Accents};
    FrameOptions frame;
    TextOptions text;
    int lineSpacing{}; // extra pixels between lines
    bool adaptOwnLanguages{true};

    friend bool operator==(const Appearance&, const Appearance&) = default;
};

/// A whole look under one name.
struct Preset : Appearance {
    std::string name;
    std::map<std::string, std::string> options; // ids of `NativeOption`s
    std::string dialogFont;

    friend bool operator==(const Preset&, const Preset&) = default;
};

/// Whether two presets look the same, whatever their names are. An option that only one of them has comes from another
/// version of Notepad++ and does not count.
[[nodiscard]] bool sameLook(const Preset& one, const Preset& other);

struct Settings : Appearance {
    Automation automation;
    std::vector<std::string> favorites;
    std::vector<Layout> layouts;
    std::vector<Preset> presets;
    std::string preset;           // the last one used or saved. The look may have changed since
    std::optional<Preset> before; // the look that a preset has replaced, unless another preset has the same
    std::map<std::string, std::string> original;    // how Notepad++ looked before the first change
    std::map<std::string, std::string> setAside;    // what the fresh look has replaced and what has yet to come back
    std::map<std::string, std::string> broughtBack; // the look in the place of the last theme, until that is saved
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

/// A preset for someone else, with the themes that only its owner has.
struct SharedPreset {
    Preset preset;
    std::vector<Theme> themes;
};

/// Nothing when the text holds something else.
[[nodiscard]] std::optional<SharedPreset> parsePreset(std::string_view json);
[[nodiscard]] std::string serializePreset(const SharedPreset& shared);

} // namespace nppthemes
