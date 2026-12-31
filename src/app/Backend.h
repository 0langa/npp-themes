#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/NativeOption.h"
#include "core/Settings.h"
#include "core/Theme.h"

namespace nppthemes {

/// Everything needed to give Notepad++ a look.
struct Look {
    const Theme* theme{};
    const Palette* palette{};
    std::string baseStyleFile; // of an imported Notepad++ theme
    FrameOptions frame;
    TextOptions text;
    ToolbarIcons toolbarIcons{};
    int lineSpacing{};
    bool adaptOwnLanguages{};
};

/// The editor whose look changes. Notepad++ in the plugin, a stand-in for tests.
class Backend {
  public:
    using Values = std::map<std::string, std::string>;

    virtual ~Backend() = default;

    /// Returns what went wrong in a sentence for the user, or nothing.
    [[nodiscard]] virtual std::string apply(const Look& look) = 0;

    /// The present colors, for `restore`. Asked right before the first theme is applied, so this may already switch to
    /// the mode that themes need.
    [[nodiscard]] virtual Values captureColors() = 0;
    /// The other options of the present look. Their keys start with "option.".
    [[nodiscard]] virtual Values captureOptions() = 0;
    /// Goes back to a captured look: its colors, and with `everything` its other options as well.
    [[nodiscard]] virtual std::string restore(const Values& original, bool everything) = 0;

    [[nodiscard]] virtual std::optional<int> option(const NativeOption& option) = 0;
    virtual bool setOption(const NativeOption& option, int value) = 0;
    [[nodiscard]] virtual std::optional<std::wstring> optionText(const NativeOption& option) = 0;
    virtual bool setOptionText(const NativeOption& option, const std::wstring& value) = 0;
    [[nodiscard]] virtual Values options() = 0;
    virtual void setOptions(const Values& values) = 0;

    /// The font of Notepad++'s own dialogs. Empty when this version cannot change it.
    [[nodiscard]] virtual std::optional<std::wstring> dialogFont() = 0;
    virtual bool setDialogFont(const std::wstring& family) = 0;

    /// Whether Notepad++ needs a restart for something changed since it started.
    [[nodiscard]] virtual bool restartNeeded() = 0;
    [[nodiscard]] virtual bool canColorToolbar() = 0;

    [[nodiscard]] virtual bool editorIsDark() = 0;
    [[nodiscard]] virtual bool windowsIsDark() = 0;
    [[nodiscard]] virtual Color windowsAccent() = 0;
    [[nodiscard]] virtual int minutesOfDay() = 0;

    [[nodiscard]] virtual std::vector<std::filesystem::path> installedThemeFolders() = 0;
    [[nodiscard]] virtual std::wstring versionText() = 0;
};

} // namespace nppthemes
