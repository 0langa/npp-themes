#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/Theme.h"

namespace nppthemes {

/// All themes there are: the built-in ones, the user's own and the ones installed with Notepad++.
class ThemeLibrary {
  public:
    /// `folder` is where the user's own themes are kept.
    ThemeLibrary(std::span<const std::string_view> builtIn, std::filesystem::path folder);

    /// Adds the style files of these folders, except the plugin's own. Later folders win over earlier ones, as in
    /// Notepad++.
    void addNotepadThemes(const std::vector<std::filesystem::path>& folders,
                          std::span<const std::string_view> ownFiles);

    [[nodiscard]] const std::vector<Theme>& themes() const {
        return themes_;
    }
    [[nodiscard]] const Theme* find(std::string_view id) const;

    /// Adds an own theme or replaces the one with the same id, and writes its file. A new theme gets a free name.
    /// Returns its id, or nothing when the file could not be written.
    [[nodiscard]] std::string save(Theme theme);
    /// Replaces an own theme in memory only, for changes that come in quick succession.
    void update(const Theme& theme);
    bool rename(std::string_view id, std::string_view name, std::string& newId);
    bool remove(std::string_view id);

    /// The text of the style file an imported Notepad++ theme was read from, or nothing.
    [[nodiscard]] std::string baseStyleFile(std::string_view name) const;

    /// The name, with a number if an own theme other than `exceptId` already has it.
    [[nodiscard]] std::string freeName(const std::string& name, std::string_view exceptId = {}) const;

    [[nodiscard]] const std::filesystem::path& folder() const {
        return folder_;
    }
    /// Files in the user's folder that could not be read, with the reason.
    [[nodiscard]] const std::vector<std::string>& problems() const {
        return problems_;
    }

  private:
    void sort();

    std::filesystem::path folder_;
    std::vector<Theme> themes_;
    std::vector<std::string> problems_;
};

} // namespace nppthemes
