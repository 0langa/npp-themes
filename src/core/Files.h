#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace nppthemes {

[[nodiscard]] std::optional<std::string> readFile(const std::filesystem::path& path);

/// Replaces the file in one step, so a crash or a full disk never leaves half a file. Creates missing folders.
[[nodiscard]] bool writeFile(const std::filesystem::path& path, std::string_view content);

[[nodiscard]] std::string toUtf8(std::wstring_view text);
[[nodiscard]] std::wstring fromUtf8(std::string_view text);

} // namespace nppthemes
