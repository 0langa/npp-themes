#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/Theme.h"

namespace nppthemes {

/// How code is written, on top of what the theme says.
struct TextOptions {
    enum class Choice : std::uint8_t { FromTheme, On, Off };

    std::string fontFamily; // empty keeps the font in use
    int fontSize{};         // points, 0 keeps the size in use
    Choice boldKeywords{Choice::FromTheme};
    Choice italicComments{Choice::FromTheme};

    friend bool operator==(const TextOptions&, const TextOptions&) = default;
};

/// Everything needed to write a Notepad++ style file (the XML files in its "themes" folder).
struct StyleFileRequest {
    const Theme* theme{};
    const Palette* palette{};
    TextOptions text;
    /// Notepad++'s stylers.model.xml. It lists every language and style of the installed version.
    std::string_view modelXml;
    /// The Notepad++ theme named by `theme->base`, or empty.
    std::string_view baseXml;
    /// The style files in use until now, the latest one last. Their file extensions and own keywords are carried over,
    /// and the font of the last one.
    std::vector<std::string> previousXml;
};

/// Throws std::runtime_error when the model cannot be read.
[[nodiscard]] std::string buildStyleFile(const StyleFileRequest& request);

/// Notepad++'s own styles, as in `modelXml`, with the file extensions and own keywords of the previous style files.
/// Throws std::runtime_error when the model cannot be read.
[[nodiscard]] std::string buildFreshStyleFile(std::string_view modelXml, std::span<const std::string> previousXml);

/// Whether code looks the same with both style files. A style that only one of them knows does not count. Throws
/// std::runtime_error when one of them cannot be read.
[[nodiscard]] bool looksTheSame(std::string_view xml, std::string_view otherXml);

/// Reads the colors of a Notepad++ theme. The result keeps the theme's own per-language colors through
/// `Theme::base`. Throws std::runtime_error when the text is not a style file.
[[nodiscard]] Theme importStyleFile(std::string_view xml, std::string_view name);

/// The "modelDate" Notepad++ stamps on its style model, or an empty string.
[[nodiscard]] std::string styleModelDate(std::string_view xml);

} // namespace nppthemes
