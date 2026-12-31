#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/Color.h"

namespace nppthemes {

/// Every color of the window and the text area. A theme sets the ones it cares about, `resolve` derives the rest.
enum class Slot : std::uint8_t {
    Background,
    Foreground,
    Accent,
    Window,
    Bar,
    Input,
    Hover,
    Border,
    BorderHover,
    BorderDisabled,
    WindowText,
    MutedText,
    DisabledText,
    Link,
    ErrorBackground,
    TitleBar,
    TitleText,
    WindowBorder,
    Icons,
    Selection,
    SelectionText,
    CurrentLine,
    Caret,
    Gutter,
    LineNumber,
    FoldLines,
    FoldActive,
    IndentGuide,
    Whitespace,
    Brace,
    BraceBad,
    EdgeLine,
    WordHighlight,
    SearchMatch,
    MarkedText,
    TagMatch,
    TagAttribute,
    ExtraSelection,
    ExtraCaret,
    HistoryModified,
    HistorySaved,
    HistoryReverted,
    HistoryRevertedModified,
    Mark1,
    Mark2,
    Mark3,
    Mark4,
    Mark5,
    Tab1,
    Tab2,
    Tab3,
    Tab4,
    Tab5,
    Count
};

/// What a piece of code means, independent of the language.
enum class Role : std::uint8_t {
    Text,
    Comment,
    DocComment,
    DocTag,
    String,
    Escape,
    Regex,
    Number,
    Constant,
    Keyword,
    Type,
    Function,
    Builtin,
    Variable,
    Property,
    Operator,
    Preprocessor,
    Tag,
    Attribute,
    Heading,
    Link,
    Label,
    Error,
    Added,
    Removed,
    Changed,
    Count
};

inline constexpr std::size_t slotCount = static_cast<std::size_t>(Slot::Count);
inline constexpr std::size_t roleCount = static_cast<std::size_t>(Role::Count);

enum class ColorGroup : std::uint8_t { Main, Window, Editor, Marks, Syntax };

struct ColorInfo {
    std::string_view id;
    std::wstring_view label;
    std::wstring_view hint;
    ColorGroup group{};
};
[[nodiscard]] const ColorInfo& info(Slot slot);
[[nodiscard]] const ColorInfo& info(Role role);

struct TextStyle {
    std::optional<Color> color;
    bool bold{};
    bool italic{};
    bool underline{};

    friend bool operator==(const TextStyle&, const TextStyle&) = default;
};

struct Theme {
    enum class Origin : std::uint8_t { BuiltIn, User, NotepadPlusPlus };

    std::string id;
    std::string name;
    std::string author;
    std::string license;
    std::string source;
    /// Name of a Notepad++ theme whose per-language colors are kept. Empty for themes that style code by role.
    std::string base;
    bool dark{true};
    Origin origin{Origin::User};
    std::filesystem::path file;
    std::array<std::optional<Color>, slotCount> colors{};
    std::array<TextStyle, roleCount> syntax{};

    [[nodiscard]] std::optional<Color>& operator[](Slot slot) {
        return colors[static_cast<std::size_t>(slot)];
    }
    [[nodiscard]] const std::optional<Color>& operator[](Slot slot) const {
        return colors[static_cast<std::size_t>(slot)];
    }
    [[nodiscard]] TextStyle& operator[](Role role) {
        return syntax[static_cast<std::size_t>(role)];
    }
    [[nodiscard]] const TextStyle& operator[](Role role) const {
        return syntax[static_cast<std::size_t>(role)];
    }
};

struct ResolvedStyle {
    Color color{};
    bool bold{};
    bool italic{};
    bool underline{};
};

/// A theme with every color filled in.
struct Palette {
    bool dark{true};
    std::array<Color, slotCount> colors{};
    std::array<ResolvedStyle, roleCount> syntax{};

    [[nodiscard]] Color operator[](Slot slot) const {
        return colors[static_cast<std::size_t>(slot)];
    }
    [[nodiscard]] const ResolvedStyle& operator[](Role role) const {
        return syntax[static_cast<std::size_t>(role)];
    }
};

[[nodiscard]] Palette resolve(const Theme& theme);

/// The palette's color that comes closest to an ANSI color: 0 black, 1 red, 2 green, 3 yellow, 4 blue, 5 magenta,
/// 6 cyan, 7 white.
[[nodiscard]] Color ansiColor(const Palette& palette, int index);

/// Throws std::invalid_argument with a readable message when the text is not a theme.
[[nodiscard]] Theme parseTheme(std::string_view json);
inline constexpr std::size_t longestThemeName = 80; // in bytes
[[nodiscard]] std::string serializeTheme(const Theme& theme);

/// Lower-case letters, digits and dashes, safe as a file name.
[[nodiscard]] std::string makeThemeId(std::string_view name);

/// Overall adjustments from the theme editor, each from -100 to 100.
struct Tuning {
    int contrast{};
    int saturation{};
    int brightness{};
    int warmth{};

    friend bool operator==(const Tuning&, const Tuning&) = default;
};
/// Returns a theme with every color set explicitly and adjusted.
[[nodiscard]] Theme tune(const Theme& theme, const Tuning& tuning);

/// A finding about readability, shown in the theme editor.
struct ContrastIssue {
    std::wstring_view label;
    double ratio{};
    double wanted{};
};
[[nodiscard]] std::vector<ContrastIssue> checkContrast(const Palette& palette);
/// Darkens or lightens the colors `checkContrast` complains about, just enough to be readable.
[[nodiscard]] Theme makeReadable(const Theme& theme);

} // namespace nppthemes
