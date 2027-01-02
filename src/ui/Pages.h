#pragma once

#include <optional>
#include <string>
#include <vector>

#include "app/Controller.h"
#include "ui/Preview.h"
#include "ui/Ui.h"

namespace nppthemes {

enum class Page : std::uint8_t { Themes, Presets, Colors, Editor, Window, Toolbar, Automatic, Backup, Count };

/// Things the content asks its window to do, because they need Windows dialogs.
struct Request {
    enum class Kind : std::uint8_t {
        ImportTheme,
        ExportTheme,
        ImportPreset,
        ExportPreset,
        ImportSettings,
        ExportSettings,
        OpenFolder,
        OpenLink,
        Close
    };
    Kind kind{};
    std::string subject; // the id of a theme or the name of a preset
    std::wstring text;
};

/// The content of the theme window: a list of pages on the left and the chosen page beside it.
class Pages {
  public:
    explicit Pages(Controller& controller) : controller_(controller) {}

    void draw(Ui& ui, Size size);

    void show(Page page) {
        page_ = page;
    }
    [[nodiscard]] Page page() const {
        return page_;
    }
    [[nodiscard]] std::optional<Request> takeRequest() {
        return std::exchange(request_, std::nullopt);
    }
    /// Whether a message about a problem has just appeared, which calls for a sound as well.
    [[nodiscard]] bool takeAlert() {
        return std::exchange(alert_, false);
    }
    void search(std::wstring words) {
        search_ = std::move(words);
    }

  private:
    void sidebar(Ui& ui, const Rect& area);
    void themesPage(Ui& ui);
    void presetsPage(Ui& ui);
    void colorsPage(Ui& ui);
    void editorPage(Ui& ui);
    void windowPage(Ui& ui);
    void toolbarPage(Ui& ui);
    void automaticPage(Ui& ui);
    void backupPage(Ui& ui);
    void results(Ui& ui);

    void themeGrid(Ui& ui, const std::vector<const Theme*>& themes, bool withFreshLook);
    void themeCard(Ui& ui, const Rect& area, const Theme& theme);
    void freshCard(Ui& ui, const Rect& area);
    void themeMenu(Ui& ui);
    void saveButton(Ui& ui, const Rect& area);
    void exportButton(Ui& ui, const Rect& area);
    void startSaving();
    void saveRow(Ui& ui);
    void themeFileRows(Ui& ui);
    void presetGrid(Ui& ui, const std::vector<Preset>& presets, const Preset& present);
    void presetCard(Ui& ui, const Rect& area, const Preset& preset, bool shown);
    void presetMenu(Ui& ui);
    void presetNameRow(Ui& ui);
    void presetFileRows(Ui& ui, const Preset& present);
    void lookBeforeRow(Ui& ui, const Preset& present);
    void startNaming(const std::string& preset);
    void useAutomatically(bool dark, const std::string& theme, const std::string& preset);
    void colorHeader(Ui& ui);
    void colorGroup(Ui& ui, ColorGroup group, std::wstring_view title);
    void syntaxGroup(Ui& ui);
    void layoutCards(Ui& ui);

    void nativeRow(Ui& ui, const NativeOption& option);
    void nativeRows(Ui& ui, NativeOption::Group group);
    void nativeRow(Ui& ui, std::string_view id);
    void frameRows(Ui& ui);
    void fontRows(Ui& ui);
    void dialogRows(Ui& ui);
    void toolbarColorRow(Ui& ui);
    void overrideRows(Ui& ui);
    void automaticRows(Ui& ui);
    void goingBackRows(Ui& ui);
    void fileRows(Ui& ui);

    [[nodiscard]] std::wstring lookInUse() const;
    [[nodiscard]] std::wstring contentOf(const Preset& preset) const;
    [[nodiscard]] const std::vector<std::wstring>& fonts();
    const std::vector<std::wstring>& dialogFonts(const std::wstring& current);
    [[nodiscard]] std::vector<Color> suggestions() const;

    /// The theme in use, while it is being saved under a new name.
    struct Saving {
        Page page{};
        std::string theme;
        std::wstring name;
    };

    /// A preset while it is being renamed, or the present look while it becomes a preset.
    struct Naming {
        std::string preset; // empty for a new one
        std::wstring name;
    };

    Controller& controller_;
    Page page_{Page::Themes};
    std::wstring search_;
    int filter_{};
    int sample_{};
    std::string menuTheme_;
    std::string menuPreset_;
    std::optional<Saving> saving_;
    std::optional<Naming> naming_;
    std::vector<std::wstring> fonts_;
    std::vector<std::wstring> dialogFonts_;
    std::optional<Request> request_;
    std::optional<Controller::Message> message_;
    double messageSince_{};
    bool alert_{};
    double time_{};

  public:
    /// The window tells the time, so that messages can fade.
    void setTime(double seconds) {
        time_ = seconds;
    }
};

} // namespace nppthemes
