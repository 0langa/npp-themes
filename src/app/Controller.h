#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "app/Backend.h"
#include "core/Settings.h"
#include "core/ThemeLibrary.h"

namespace nppthemes {

/// What the plugin does, without Notepad++ and without a window: which theme is in use, edits, automation, layouts.
class Controller {
  public:
    /// `folder` holds the settings and the user's themes.
    Controller(Backend& backend, std::filesystem::path folder, std::span<const std::string_view> builtInThemes);

    // ---- State
    [[nodiscard]] const Settings& settings() const {
        return settings_;
    }
    [[nodiscard]] Backend& backend() {
        return backend_;
    }
    [[nodiscard]] ThemeLibrary& library() {
        return library_;
    }
    [[nodiscard]] const std::filesystem::path& folder() const {
        return folder_;
    }
    /// The theme in use, if there is one.
    [[nodiscard]] const Theme* active() const;
    /// Whether Notepad++ has the look of a fresh installation, chosen here.
    [[nodiscard]] bool freshLookInUse() const;
    /// Whether the colors are the plugin's doing and `useOriginal` would bring others back.
    [[nodiscard]] bool colorsReplaced() const {
        return !settings_.theme.empty() || settings_.freshLook;
    }
    /// The colors in use, or colors that go with Notepad++'s own look.
    [[nodiscard]] const Palette& palette() const {
        return palette_;
    }
    [[nodiscard]] const Palette& paletteOf(const Theme& theme);

    // ---- Life
    /// Gives Notepad++ the saved look when it starts.
    void start();
    /// Does work that was put off. `busy` while the user is still dragging something. Returns true if something
    /// remains to be done soon.
    bool tick(double seconds, bool busy);
    /// Writes everything that is not written yet.
    void flush();
    void systemColorsChanged();
    /// Reads the themes installed with Notepad++. Takes a moment, so it waits until someone wants to see them.
    void loadNotepadThemes();

    // ---- Choosing
    void use(const std::string& id);
    /// The next or previous favorite, or theme if there are no favorites.
    void useNeighbor(int direction);
    void useRandom();
    /// Changes between the light and the dark theme.
    void switchBrightness();
    [[nodiscard]] bool isFavorite(std::string_view id) const;
    void toggleFavorite(const std::string& id);
    /// The look of a freshly installed Notepad++. The options in use until then come back with the next theme.
    void useFreshLook();
    /// Back to the colors from before the plugin, and with `everything` to the other options as well.
    void useOriginal(bool everything);
    /// The user has given the editor other colors without the plugin. They win.
    void leave();

    // ---- Editing
    /// Changes the active theme. A theme that is not the user's own is copied first. Changes with the same `key` in a
    /// row are undone together.
    void edit(std::string_view key, const std::function<void(Theme&)>& change);
    [[nodiscard]] bool canUndo() const {
        return !undo_.empty();
    }
    [[nodiscard]] bool canRedo() const {
        return !redo_.empty();
    }
    void undo();
    void redo();
    /// A new own theme based on another one.
    void duplicate(const std::string& id);
    /// Keeps the colors on display as a new own theme and uses it.
    bool saveAs(const std::string& name);
    void rename(const std::string& name);
    void remove(const std::string& id);
    /// A theme of any kind, or settings.
    void importFile(const std::filesystem::path& file);
    bool importText(std::string_view text, std::string_view name);
    /// Writes a theme the way it is shown, so with the accent color chosen for all themes.
    [[nodiscard]] bool exportTheme(const std::string& id, const std::filesystem::path& file);
    /// Overall adjustments that are not part of the theme yet.
    [[nodiscard]] const Tuning& tuning() const {
        return tuning_;
    }
    void setTuning(const Tuning& tuning);

    // ---- Options
    /// Changes the plugin's settings and shows the result.
    void change(const std::function<void(Settings&)>& change);
    void setOption(const NativeOption& option, int value);
    void setOptionText(const NativeOption& option, const std::wstring& value);
    void setDialogFont(const std::wstring& family);

    [[nodiscard]] static std::span<const Layout> layoutPresets();
    void useLayout(const Layout& layout);
    void saveLayout(const std::string& name);
    void removeLayout(const std::string& name);

    /// Writes the settings, the options of Notepad++ and the user's own themes into one file. `importFile` reads it.
    [[nodiscard]] bool exportSettings(const std::filesystem::path& file);

    // ---- Messages for the user
    struct Message {
        std::wstring text;
        bool problem{};
    };
    /// The latest message, once.
    [[nodiscard]] std::optional<Message> takeMessage();
    void say(std::wstring text, bool problem = false);

  private:
    void captureOriginal(bool colors);
    void setAside(const Backend::Values& look);
    [[nodiscard]] Backend::Values takeSetAside(bool light);
    void chosen(const Backend::Values& options);
    void forgetEdits();
    void refreshPalette();
    void applySoon() {
        applyPending_ = true;
    }
    void applyNow();
    void saveSettings();
    void writeSettings();
    [[nodiscard]] Theme withAccent(Theme theme) const;
    [[nodiscard]] Theme* editable(bool& copied);
    void replaceActive(const Theme& theme);
    void checkAutomation(bool force);
    bool addTheme(Theme theme);
    void useBackup(Backup backup);

    Backend& backend_;
    std::filesystem::path folder_;
    Settings settings_;
    ThemeLibrary library_;
    Palette palette_{};
    std::unordered_map<std::string, Palette> palettes_;
    bool notepadThemesLoaded_{};

    std::vector<Theme> undo_;
    std::vector<Theme> redo_;
    std::string lastEditKey_;
    Tuning tuning_{};
    std::optional<Theme> beforeTuning_;

    bool applyPending_{};
    bool settingsPending_{};
    bool themePending_{};
    double lastApply_{};
    double applyDuration_{};
    double lastAutomationCheck_{};
    std::optional<bool> lastWantedDark_;
    std::optional<Message> message_;
};

} // namespace nppthemes
