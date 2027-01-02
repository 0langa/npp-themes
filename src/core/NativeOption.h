#pragma once

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>

namespace nppthemes {

/// A look setting of Notepad++ itself that the theme window offers.
struct NativeOption {
    enum class Kind : std::uint8_t {
        Toggle, // a check box
        Choice, // radio buttons, one per entry of `choices`
        List,   // a combo box whose entries are described by `choices`
        Number, // a slider
        Text,   // a text field
    };
    enum class Group : std::uint8_t {
        Window,
        Toolbar,
        Tabs,
        TabButtons,
        Caret,
        CurrentLine,
        Margins,
        Marks,
        Text,
        Overrides,
        Dialogs,
    };
    struct Choice {
        int control{};
        std::wstring_view label;
    };

    std::string_view id;
    Group group{};
    Kind kind{};
    int control{};
    std::wstring_view label;
    std::wstring_view hint;
    /// Notepad++ words it the other way round ("Hide" instead of "Show").
    bool inverted{};
    std::span<const Choice> choices{};
    int minimum{};
    int maximum{};
    int step{1};
    std::wstring_view unit{};
    bool needsRestart{};
    /// Notepad++ keeps one value for light and one for dark mode.
    bool perMode{};
};

[[nodiscard]] std::span<const NativeOption> nativeOptions();
[[nodiscard]] const NativeOption* findNativeOption(std::string_view id);
/// Whether an option is about what Notepad++ does rather than how it looks. Layouts and presets leave those alone.
[[nodiscard]] bool isHabit(std::string_view id);

/// The name of an option in a captured look: "option.tabs.compact", or "dark.option.toolbar.icons" if there is a value
/// for each mode.
[[nodiscard]] std::string capturedName(const NativeOption& option, bool dark);
/// Whether a name in a captured look stands for an option. The others belong to the colors.
[[nodiscard]] bool namesOption(std::string_view capturedName);
/// All options of a freshly installed Notepad++, by their names in a captured look.
[[nodiscard]] const std::map<std::string, std::string>& freshOptions();

} // namespace nppthemes
