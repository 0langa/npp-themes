#pragma once

#include <string_view>

#include "core/Theme.h"

namespace nppthemes {

/// Says what a style of a Notepad++ style file stands for. `lexer` is the language's internal name ("cpp") and
/// `style` the style's name ("COMMENT LINE"). Works for any name, so languages added by later Notepad++ versions
/// get sensible colors too.
[[nodiscard]] Role roleForStyle(std::string_view lexer, std::string_view style);

} // namespace nppthemes
