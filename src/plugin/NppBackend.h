#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "app/Backend.h"
#include "host/Host.h"
#include "host/HostDialogs.h"
#include "host/NativeOptions.h"
#include "host/WindowStyle.h"

namespace nppthemes {

/// Gives the running Notepad++ its look.
class NppBackend : public Backend {
  public:
    explicit NppBackend(const Host& host);

    void start(HINSTANCE module);
    void stop();
    /// Makes sure that Notepad++ lists the plugin's style files. Has to be called while Notepad++ loads its plugins.
    void prepareStyleFiles() const;
    /// While `on`, only the frame of the window is styled, which is quick. For the moment before it appears.
    void frameOnly(bool on) {
        frameOnly_ = on;
    }
    /// Whether everything about the look is in place.
    [[nodiscard]] bool complete() const {
        return complete_;
    }
    /// Opens the hidden dialogs now, so that the first change does not have to wait for them.
    void warmUp();
    /// A document came to the front or changed its language.
    void documentChanged();
    /// Notepad++ has redrawn itself. Returns false when the user has chosen other colors in its Preferences meanwhile,
    /// then the plugin has taken back its part of the look.
    [[nodiscard]] bool darkModeChanged();

    [[nodiscard]] WindowStyle& windowStyle() {
        return windowStyle_;
    }

    [[nodiscard]] std::string apply(const Look& look) override;
    [[nodiscard]] Values captureColors(bool afterFreshLook) override;
    [[nodiscard]] Values captureOptions() override;
    void restore(const Values& look) override;
    [[nodiscard]] bool startedWithTheme() override;
    [[nodiscard]] FreshStart useFreshLook() override;

    [[nodiscard]] std::optional<int> option(const NativeOption& option) override;
    bool setOption(const NativeOption& option, int value) override;
    [[nodiscard]] std::optional<std::wstring> optionText(const NativeOption& option) override;
    bool setOptionText(const NativeOption& option, const std::wstring& value) override;
    [[nodiscard]] Values options() override;
    void setOptions(const Values& values) override;
    [[nodiscard]] std::optional<std::wstring> dialogFont() override;
    bool setDialogFont(const std::wstring& family) override;

    [[nodiscard]] bool restartNeeded() override;
    [[nodiscard]] bool canColorToolbar() override;
    [[nodiscard]] bool editorIsDark() override;
    [[nodiscard]] bool windowsIsDark() override;
    [[nodiscard]] Color windowsAccent() override;
    [[nodiscard]] int minutesOfDay() override;
    [[nodiscard]] std::vector<std::filesystem::path> installedThemeFolders() override;
    [[nodiscard]] std::wstring versionText() override;

  private:
    [[nodiscard]] std::filesystem::path ownStyleFile(const wchar_t* name) const;
    [[nodiscard]] std::filesystem::path styleModel() const;
    [[nodiscard]] std::filesystem::path styleFileNamed(const std::wstring& name) const;
    [[nodiscard]] std::wstring freshStyles() const;
    [[nodiscard]] bool alreadyApplied(const HostColors& colors, const Palette& palette) const;
    [[nodiscard]] std::string writeStyleFile(const Look& look);
    void applyToolbar(ToolbarIcons icons, Color color);
    void spaceLines() const;
    void adaptOwnLanguage(HWND editor) const;
    void dropOwnPart();
    [[nodiscard]] int mode();
    [[nodiscard]] Values captureMode();
    [[nodiscard]] Values change(const Values& look);
    void changeMode(const Values& look);

    const Host& host_;
    HostDialogs dialogs_;
    NativeOptions natives_;
    WindowStyle windowStyle_;

    Palette palette_{};
    bool active_{};
    bool busy_{}; // the plugin is changing something itself
    bool frameOnly_{};
    bool complete_{};
    int lineSpacing_{};
    bool adaptOwnLanguages_{};
    std::optional<HostColors> ownColors_;              // the last ones the plugin has set
    std::string styles_;                               // what the style file in use was made from
    std::vector<std::filesystem::path> earlierStyles_; // what the next style file carries over from
    std::optional<std::pair<ToolbarIcons, Color>> toolbar_;
    std::map<std::string, int> valuesAtStart_; // of the options that need a restart
    std::optional<std::wstring> dialogFontAtStart_;
};

} // namespace nppthemes
