#pragma once

#include <span>
#include <string_view>

namespace nppthemes {

/// The theme files that come with the plugin, in the order in which they are shown.
[[nodiscard]] std::span<const std::string_view> builtInThemes();

} // namespace nppthemes
