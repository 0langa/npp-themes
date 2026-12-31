#include "core/ThemeLibrary.h"

#include <algorithm>
#include <exception>
#include <system_error>
#include <utility>

#include "core/Files.h"
#include "core/StyleFile.h"

namespace nppthemes {
namespace {

[[nodiscard]] std::vector<std::filesystem::path> filesIn(const std::filesystem::path& folder, std::wstring_view kind) {
    std::vector<std::filesystem::path> files;
    std::error_code error;
    for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        if (it->is_regular_file(error) && it->path().extension() == kind) {
            files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

/// Own themes have their own space of ids, so that an own "Dracula" can exist beside the built-in one.
[[nodiscard]] std::string ownId(std::string_view name) {
    return "own-" + makeThemeId(name);
}

} // namespace

ThemeLibrary::ThemeLibrary(std::span<const std::string_view> builtIn, std::filesystem::path folder)
    : folder_(std::move(folder)) {
    for (const auto text : builtIn) {
        Theme theme = parseTheme(text);
        theme.origin = Theme::Origin::BuiltIn;
        themes_.push_back(std::move(theme));
    }
    for (const auto& file : filesIn(folder_, L".json")) {
        try {
            Theme theme = parseTheme(readFile(file).value_or(""));
            theme.origin = Theme::Origin::User;
            theme.file = file;
            theme.name = freeName(theme.name, {});
            theme.id = ownId(theme.name);
            themes_.push_back(std::move(theme));
        } catch (const std::exception& error) {
            problems_.push_back(toUtf8(file.filename().wstring()) + ": " + error.what());
        }
    }
    sort();
}

void ThemeLibrary::addNotepadThemes(const std::vector<std::filesystem::path>& folders, std::string_view ownFile) {
    std::erase_if(themes_, [](const Theme& theme) { return theme.origin == Theme::Origin::NotepadPlusPlus; });
    for (const auto& folder : folders) {
        for (const auto& file : filesIn(folder, L".xml")) {
            const std::string name = toUtf8(file.stem().wstring());
            if (name == ownFile) {
                continue;
            }
            try {
                Theme theme = importStyleFile(readFile(file).value_or(""), name);
                theme.file = file;
                std::erase_if(themes_, [&theme](const Theme& other) { return other.id == theme.id; });
                themes_.push_back(std::move(theme));
            } catch (const std::exception&) {
                continue; // not a style file after all
            }
        }
    }
    sort();
}

const Theme* ThemeLibrary::find(std::string_view id) const {
    const auto found =
        std::find_if(themes_.begin(), themes_.end(), [id](const Theme& theme) { return theme.id == id; });
    return found == themes_.end() ? nullptr : &*found;
}

std::string ThemeLibrary::freeName(const std::string& name, std::string_view exceptId) const {
    std::string candidate = name;
    for (int number = 2;; ++number) {
        const auto id = ownId(candidate);
        if (id == exceptId || find(id) == nullptr) {
            return candidate;
        }
        candidate = name + " " + std::to_string(number);
    }
}

std::string ThemeLibrary::save(Theme theme) {
    const Theme* existing = theme.origin == Theme::Origin::User ? find(theme.id) : nullptr;
    theme.origin = Theme::Origin::User;
    if (existing == nullptr) {
        theme.name = freeName(theme.name, {});
        theme.id = ownId(theme.name);
        theme.file = folder_ / (fromUtf8(makeThemeId(theme.name)) + L".json");
    } else {
        theme.file = existing->file;
    }
    if (!writeFile(theme.file, serializeTheme(theme))) {
        return {};
    }
    const std::string id = theme.id;
    if (existing != nullptr) {
        update(theme);
    } else {
        themes_.push_back(std::move(theme));
        sort();
    }
    return id;
}

void ThemeLibrary::update(const Theme& theme) {
    for (auto& entry : themes_) {
        if (entry.id == theme.id && entry.origin == Theme::Origin::User) {
            entry = theme;
        }
    }
}

bool ThemeLibrary::rename(std::string_view id, std::string_view name, std::string& newId) {
    const Theme* existing = find(id);
    if (existing == nullptr || existing->origin != Theme::Origin::User || name.empty() || name.size() > 80) {
        return false;
    }
    Theme renamed = *existing;
    const auto oldFile = renamed.file;
    renamed.name = freeName(std::string(name), id);
    renamed.id = ownId(renamed.name);
    renamed.file = folder_ / (fromUtf8(makeThemeId(renamed.name)) + L".json");
    if (!writeFile(renamed.file, serializeTheme(renamed))) {
        return false;
    }
    std::error_code error;
    if (oldFile != renamed.file) {
        std::filesystem::remove(oldFile, error);
    }
    newId = renamed.id;
    std::erase_if(themes_, [id = std::string(id)](const Theme& theme) { return theme.id == id; });
    themes_.push_back(std::move(renamed));
    sort();
    return true;
}

bool ThemeLibrary::remove(std::string_view id) {
    const Theme* existing = find(id);
    if (existing == nullptr || existing->origin != Theme::Origin::User) {
        return false;
    }
    std::error_code error;
    std::filesystem::remove(existing->file, error);
    if (error) {
        return false;
    }
    std::erase_if(themes_, [id = std::string(id)](const Theme& theme) { return theme.id == id; });
    return true;
}

std::string ThemeLibrary::baseStyleFile(std::string_view name) const {
    for (const auto& theme : themes_) {
        if (theme.origin == Theme::Origin::NotepadPlusPlus && theme.base == name) {
            return readFile(theme.file).value_or("");
        }
    }
    return {};
}

/// The user's own themes first, then the built-in ones in the order they were given, then Notepad++'s.
void ThemeLibrary::sort() {
    const auto rank = [](const Theme& theme) {
        return theme.origin == Theme::Origin::User ? 0 : theme.origin == Theme::Origin::BuiltIn ? 1 : 2;
    };
    std::stable_sort(themes_.begin(), themes_.end(), [&](const Theme& a, const Theme& b) {
        return rank(a) != rank(b) ? rank(a) < rank(b) : rank(a) != 1 && makeThemeId(a.name) < makeThemeId(b.name);
    });
}

} // namespace nppthemes
