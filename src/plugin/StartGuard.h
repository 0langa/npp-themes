#pragma once

#include <filesystem>

namespace nppthemes {

/// Notices when Notepad++ ended right after the plugin changed its window, twice in a row. The plugin then starts
/// without the parts that could be to blame, so nobody is locked out of the editor.
class StartGuard {
  public:
    explicit StartGuard(std::filesystem::path file) : file_(std::move(file)) {}

    /// Returns false when the last two starts did not survive.
    [[nodiscard]] bool begin();
    /// This start has gone well.
    void passed();

  private:
    std::filesystem::path file_;
    bool waiting_{};
};

} // namespace nppthemes
