#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "core/Theme.h"

namespace nppthemes {

/// Reads a Visual Studio Code color theme (JSON with comments). `loadInclude` fetches the files a theme builds on;
/// it may return nothing. Throws std::invalid_argument with a readable message when the text is no such theme.
[[nodiscard]] Theme importCodeTheme(std::string_view json, std::string_view fallbackName,
                                    const std::function<std::optional<std::string>(const std::string&)>& loadInclude);

} // namespace nppthemes
