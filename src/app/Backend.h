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

    /// The present colors, and what else Notepad++ keeps separately for light and dark mode. Asked right before a theme
    /// is applied, so this ends in dark mode, which themes need. After `useFreshLook`, the result has only what the
    /// user has changed since.
    [[nodiscard]] virtual Values captureColors(bool afterFreshLook) = 0;
    /// The other options of the present look, named as `capturedName` does it.
    [[nodiscard]] virtual Values captureOptions() = 0;
    /// Brings back what a captured look names. Its "mode" stands for the colors: with it, the plugin's own part of the
    /// look goes as well.
    virtual void restore(const Values& look) = 0;

    /// Whether Notepad++ has started with the look of one of the plugin's themes.
    [[nodiscard]] virtual bool startedWithTheme() = 0;

    struct FreshStart {
        Values light;        // what light mode looked like until then, which only shows on the way
        std::string problem; // in a sentence for the user, or nothing
    };
    /// Gives Notepad++ the look it has right after its installation.
    [[nodiscard]] virtual FreshStart useFreshLook() = 0;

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
