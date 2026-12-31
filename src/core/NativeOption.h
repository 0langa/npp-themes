#pragma once

#include <cstdint>
#include <span>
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
};

[[nodiscard]] std::span<const NativeOption> nativeOptions();
[[nodiscard]] const NativeOption* findNativeOption(std::string_view id);

} // namespace nppthemes
