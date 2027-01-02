#include <windows.h>

#include <algorithm>
#include <memory>

#include "Check.h"
#include "StandIn.h"
#include "app/Controller.h"
#include "core/BuiltInThemes.h"
#include "core/Files.h"
#include "plugin/StartGuard.h"

namespace nppthemes {
namespace {

/// A controller with everything around it.
struct Desk {
    testing::TemporaryFolder folder;
    testing::StandIn editor;
    Controller controller{editor, folder.path(), builtInThemes()};

    void settle() {
        while (controller.tick(1000.0 + ++seconds, false)) {
        }
    }
    double seconds{};
};

TEST(nothing_changes_until_a_theme_is_picked) {
    Desk desk;
    desk.controller.start();
    desk.settle();
    CHECK(desk.editor.applied == 0);
    CHECK(desk.editor.captured == 0);
    CHECK(desk.controller.active() == nullptr);
}

TEST(a_theme_is_applied_and_remembered) {
    Desk desk;
    desk.controller.use("dracula");
    desk.settle();
    CHECK(desk.editor.captured == 1);
    CHECK(desk.editor.lastTheme == "Dracula");
    CHECK(desk.controller.settings().automation.darkTheme == "dracula");
    CHECK(desk.controller.settings().original.contains("option.toolbar.visible"));

    testing::StandIn next;
    Controller again(next, desk.folder.path(), builtInThemes());
    again.start();
    CHECK(next.lastTheme == "Dracula");
    CHECK(next.captured == 0); // the way back leads to the look before the plugin, not to Dracula
    again.use("nothing of that name");
    CHECK(again.settings().theme == "dracula");
}

TEST(settings_from_another_computer_get_a_way_back) {
    const testing::TemporaryFolder folder;
    CHECK(writeFile(folder.path() / "settings.json", R"({"theme": "nord"})"));
    testing::StandIn editor;
    Controller controller(editor, folder.path(), builtInThemes());
    controller.start();
    CHECK(editor.captured == 1);
    CHECK(editor.lastTheme == "Nord");
    CHECK(!controller.settings().original.empty());
}

TEST(the_way_back_restores_the_first_look) {
    Desk desk;
    const auto* toolbar = findNativeOption("toolbar.visible");
    CHECK(desk.editor.option(*toolbar) == 1);
    desk.controller.useLayout(Controller::builtInLayouts()[3]);
    CHECK(desk.editor.option(*toolbar) == 0);
    desk.controller.use("nord");
    desk.settle();
    desk.controller.useOriginal(false);
    CHECK(desk.controller.active() == nullptr);
    CHECK(desk.editor.option(*toolbar) == 0); // only the colors went back
    desk.controller.useOriginal(true);
    CHECK(desk.editor.option(*toolbar) == 1);
    CHECK(desk.controller.settings().original.empty());
}

TEST(the_own_look_is_that_of_a_fresh_installation) {
    Desk desk;
    auto& editor = desk.editor;
    editor.setStyles("mine", "mine too");
    editor.setOption(*findNativeOption("toolbar.icons"), 2);
    editor.dark = true;
    editor.font = L"Arial";
    editor.setOption(*findNativeOption("toolbar.icons"), 3);
    const auto before = editor.everything();

    desk.controller.use("nord");
    desk.settle();
    desk.controller.setOption(*findNativeOption("margins.lineNumbers"), 0);
    desk.controller.setDialogFont(L"Verdana");
    const auto layout = editor.captureOptions();
    desk.controller.useFreshLook();
    CHECK(editor.everything() == testing::StandIn::freshLook());
    CHECK(desk.controller.active() == nullptr && desk.controller.freshLookInUse());
    CHECK(desk.controller.takeMessage()->text.find(L"next theme") != std::wstring::npos);
    const int applied = editor.applied;
    desk.settle();
    CHECK(editor.applied == applied);

    // It survives a restart, and another click on the card changes nothing.
    desk.controller.useFreshLook();
    desk.controller.flush();
    Controller again(editor, desk.folder.path(), builtInThemes());
    again.start();
    CHECK(again.freshLookInUse() && editor.everything() == testing::StandIn::freshLook());

    // The next theme has the same layout as the last one.
    again.use("dracula");
    CHECK(!again.freshLookInUse());
    CHECK(editor.captureOptions() == layout);
    const Backend::Values stillAside{{"light.option.toolbar.icons", "2"}}; // until light mode is in use again
    CHECK(again.settings().setAside == stillAside);

    // From here, too, everything can be undone.
    again.useFreshLook();
    again.useOriginal(true);
    CHECK(editor.everything() == before);
    CHECK(!again.freshLookInUse() && !again.colorsReplaced() && again.settings().setAside.empty());
}

/// Notepad++ saves its settings when it ends, the plugin right away.
TEST(an_unexpected_end_brings_no_theme_back) {
    Desk desk;
    auto& editor = desk.editor;
    const auto before = editor.everything();
    desk.controller.use("nord");
    desk.controller.setOption(*findNativeOption("margins.lineNumbers"), 0);
    editor.setStyles("the plugin's", "the plugin's too");
    desk.settle();
    const auto themed = editor.everything();
    const auto startAfterTheEnd = [&] {
        desk.controller.flush();
        editor.restore(themed);
        editor.themed = true;
        auto next = std::make_unique<Controller>(editor, desk.folder.path(), builtInThemes());
        next->start();
        next->flush();
        return next;
    };
    desk.controller.useFreshLook();
    auto next = startAfterTheEnd();
    CHECK(editor.everything() == testing::StandIn::freshLook() && next->freshLookInUse());
    next->use("nord");
    next->useOriginal(true); // still leads to the look from before the plugin
    next->flush();
    CHECK(editor.everything() == before);

    editor.restore(themed);
    Controller again(editor, desk.folder.path(), builtInThemes());
    again.start();
    CHECK(editor.everything() == before && !again.settings().broughtBack.empty());
    again.flush();
    editor.themed = false;
    Controller last(editor, desk.folder.path(), builtInThemes());
    last.start();
    CHECK(editor.everything() == before && last.settings().broughtBack.empty());

    // The user's own choice in dark mode stays, even if the style file is still the plugin's.
    last.use("nord");
    last.leave();
    last.flush();
    editor.themed = true;
    const int restored = editor.restored;
    Controller after(editor, desk.folder.path(), builtInThemes());
    after.start();
    CHECK(editor.restored == restored && after.active() == nullptr);
}

TEST(the_own_look_works_without_a_theme) {
    Desk desk;
    desk.editor.setStyles("mine", "mine too");
    desk.editor.setOption(*findNativeOption("tabs.compact"), 0);
    const auto before = desk.editor.everything();
    desk.controller.useFreshLook();
    CHECK(desk.editor.everything() == testing::StandIn::freshLook());
    desk.controller.useOriginal(false); // the user's colors, and with them the options that the card has replaced
    CHECK(desk.editor.everything() == before);
    CHECK(desk.controller.settings().setAside.empty() && !desk.controller.settings().original.empty());
}

TEST(what_is_chosen_in_the_own_look_stays) {
    const auto* compact = findNativeOption("tabs.compact");
    const auto* fold = findNativeOption("margins.fold");
    const auto* statusBar = findNativeOption("window.statusBar");
    const auto* icons = findNativeOption("toolbar.icons");
    Desk desk;
    desk.controller.use("nord");
    for (const auto* option : {compact, fold, statusBar}) {
        desk.controller.setOption(*option, 0);
    }
    desk.controller.setOption(*icons, 2);
    desk.controller.useFreshLook();
    desk.controller.setOption(*compact, 1); // here, even though it is this already
    desk.editor.setOption(*fold, 4);        // in Notepad++
    desk.controller.use("nord");
    CHECK(desk.editor.option(*compact) == 1);
    CHECK(desk.editor.option(*fold) == 4);
    CHECK(desk.editor.option(*statusBar) == 0);
    CHECK(desk.editor.option(*icons) == 2);

    // A layout replaces what was set aside, and so do settings from a file.
    desk.controller.useFreshLook();
    desk.controller.useLayout(Controller::builtInLayouts()[0]);
    desk.controller.use("nord");
    CHECK(desk.editor.option(*statusBar) == 1);
    CHECK(desk.editor.option(*icons) == 2);
    desk.controller.setOption(*icons, 3);
    const auto file = desk.folder.path() / "moved.json";
    CHECK(desk.controller.exportSettings(file));
    desk.controller.setOption(*icons, 1);
    desk.controller.useFreshLook();
    desk.controller.importFile(file);
    CHECK(desk.controller.settings().theme == "nord" && desk.editor.dark);
    CHECK(desk.editor.option(*icons) == 3); // in dark mode, where the theme needs it
}

TEST(colors_chosen_in_the_editor_win) {
    Desk desk;
    desk.controller.use("nord");
    desk.settle();
    desk.controller.leave();
    desk.settle();
    CHECK(desk.controller.active() == nullptr);
    CHECK(desk.editor.restored == 0); // the user has chosen them, so nothing is put back
    const int applied = desk.editor.applied;
    desk.controller.change([](Settings& s) { s.lineSpacing = 3; });
    desk.settle();
    CHECK(desk.editor.applied == applied);
    desk.controller.use("nord");
    desk.settle();
    CHECK(desk.editor.captured == 2); // what the user chose is now the way back
}

TEST(editing_makes_an_own_copy) {
    Desk desk;
    desk.controller.use("nord");
    desk.controller.edit("color.accent", [](Theme& theme) { theme[Slot::Accent] = rgb(0xff0000); });
    desk.settle();
    CHECK(desk.controller.settings().theme == "own-nord-mine");
    CHECK(desk.controller.palette()[Slot::Accent] == rgb(0xff0000));
    CHECK(desk.editor.lastPalette[Slot::Accent] == rgb(0xff0000));
    CHECK((*desk.controller.library().find("nord"))[Slot::Accent] != rgb(0xff0000));
    CHECK(std::filesystem::exists(desk.folder.path() / "themes" / "nord-mine.json"));

    // Dragging in the color picker is one step, however many colors it passes.
    desk.controller.edit("color.caret", [](Theme& theme) { theme[Slot::Caret] = rgb(0x000001); });
    desk.controller.edit("color.caret", [](Theme& theme) { theme[Slot::Caret] = rgb(0x000002); });
    desk.controller.undo();
    CHECK(desk.controller.palette()[Slot::Caret] != rgb(0x000001));
    CHECK(desk.controller.palette()[Slot::Accent] == rgb(0xff0000));
    desk.controller.redo();
    CHECK(desk.controller.palette()[Slot::Caret] == rgb(0x000002));
    desk.controller.undo();
    desk.controller.undo();
    CHECK(desk.controller.palette()[Slot::Accent] != rgb(0xff0000));
    CHECK(!desk.controller.canUndo());
}

TEST(tuning_starts_from_the_same_colors_each_time) {
    Desk desk;
    desk.controller.use("nord");
    const Palette before = desk.controller.palette();
    desk.controller.setTuning({.contrast = 80});
    desk.controller.setTuning({.contrast = 20, .warmth = 60});
    CHECK(desk.controller.palette().colors != before.colors);
    desk.controller.setTuning({});
    CHECK(desk.controller.palette().colors == before.colors);
}

TEST(own_themes_can_be_renamed_and_deleted) {
    Desk desk;
    desk.controller.use("nord");
    desk.controller.duplicate("nord");
    desk.controller.toggleFavorite(desk.controller.settings().theme);
    desk.controller.rename("Fjord");
    CHECK(desk.controller.settings().theme == "own-fjord");
    CHECK(desk.controller.isFavorite("own-fjord"));
    CHECK(desk.controller.settings().automation.darkTheme == "own-fjord");
    desk.controller.remove("own-fjord");
    CHECK(desk.controller.settings().theme == "modern-dark");
    CHECK(desk.controller.settings().favorites.empty());
    desk.controller.remove("nord"); // a built-in theme stays
    CHECK(desk.controller.library().find("nord") != nullptr);
}

TEST(the_theme_on_display_can_be_saved_under_a_name) {
    Desk desk;
    CHECK(!desk.controller.saveAs("Nothing to save"));
    desk.controller.use("nord");
    desk.controller.change([](Settings& s) { s.accent = {AccentChoice::Source::Own, rgb(0xabcdef)}; });
    const Palette shown = desk.controller.palette();
    CHECK(desk.controller.saveAs("Fjord"));
    CHECK(desk.controller.settings().theme == "own-fjord");
    CHECK(desk.controller.takeMessage()->text.find(L"Fjord") != std::wstring::npos);
    CHECK(desk.controller.saveAs("Fjord")); // never over another theme
    CHECK(desk.controller.active()->name == "Fjord 2");
    CHECK(desk.controller.exportTheme("nord", desk.folder.path() / "out.json"));
    // Both have the colors that were on display, so also the accent color that was chosen for all themes.
    desk.controller.change([](Settings& s) { s.accent = {}; });
    CHECK(desk.controller.palette().colors == shown.colors);
    CHECK(resolve(parseTheme(*readFile(desk.folder.path() / "out.json"))).colors == shown.colors);
    desk.controller.use("nord");
    CHECK(desk.controller.palette().colors != shown.colors);
}

TEST(themes_follow_windows_and_the_clock) {
    Desk desk;
    desk.controller.use("nord");
    desk.controller.use("paper");
    desk.settle();
    desk.editor.windowsDark = true;
    desk.controller.change([](Settings& s) { s.automation.mode = Automation::Mode::FollowWindows; });
    CHECK(desk.controller.settings().theme == "nord");
    desk.editor.windowsDark = false;
    desk.controller.systemColorsChanged();
    CHECK(desk.controller.settings().theme == "paper");
    // A theme picked in between stays until the next change.
    desk.controller.use("dracula");
    desk.controller.systemColorsChanged();
    CHECK(desk.controller.settings().theme == "dracula");
    desk.editor.windowsDark = true;
    desk.controller.systemColorsChanged();
    desk.editor.windowsDark = false;
    desk.controller.systemColorsChanged();
    CHECK(desk.controller.settings().theme == "paper");

    desk.controller.change([](Settings& s) { s.automation.mode = Automation::Mode::ByTime; });
    desk.editor.minutes = 23 * 60;
    (void)desk.controller.tick(5000, false);
    CHECK(desk.controller.settings().theme == "dracula");
}

TEST(neighbors_stay_among_the_favorites) {
    Desk desk;
    desk.controller.useNeighbor(1);
    CHECK(desk.controller.settings().theme == "modern-dark");
    desk.controller.useNeighbor(-1);
    CHECK(desk.controller.settings().theme == "high-contrast-light");
    desk.controller.toggleFavorite("nord");
    desk.controller.toggleFavorite("paper");
    desk.controller.useNeighbor(1);
    const auto first = desk.controller.settings().theme;
    desk.controller.useNeighbor(1);
    const auto second = desk.controller.settings().theme;
    CHECK(first != second && desk.controller.isFavorite(first) && desk.controller.isFavorite(second));
    desk.controller.useNeighbor(1);
    CHECK(desk.controller.settings().theme == first);
}

TEST(the_accent_color_can_be_replaced) {
    Desk desk;
    desk.controller.use("nord");
    desk.controller.change([](Settings& s) { s.accent = {AccentChoice::Source::Own, rgb(0xabcdef)}; });
    CHECK(desk.controller.palette()[Slot::Accent] == rgb(0xabcdef));
    desk.controller.change([](Settings& s) { s.accent.source = AccentChoice::Source::Windows; });
    CHECK(contrast(desk.controller.palette()[Slot::Accent], desk.controller.palette()[Slot::Background]) >= 2.9);
    CHECK((*desk.controller.active())[Slot::Accent] != rgb(0xabcdef)); // the theme itself is not touched
}

TEST(files_of_all_kinds_can_be_imported) {
    Desk desk;
    const auto file = desk.folder.path() / "incoming" / "Sea.json";
    CHECK(writeFile(file, R"({"name": "Sea", "type": "dark", "colors": {"editor.background": "#101820",
        "editor.foreground": "#d0e0f0"}, "tokenColors": []})"));
    desk.controller.importFile(file);
    CHECK(desk.controller.settings().theme == "own-sea");
    CHECK(writeFile(file, "nonsense"));
    desk.controller.importFile(file);
    const auto message = desk.controller.takeMessage();
    CHECK(message && message->problem);
    CHECK(desk.controller.settings().theme == "own-sea");
    desk.controller.importFile(desk.folder.path() / "missing.json");
    CHECK(desk.controller.takeMessage()->problem);

    CHECK(desk.controller.exportTheme("nord", desk.folder.path() / "out.json"));
    CHECK(parseTheme(*readFile(desk.folder.path() / "out.json")).name == "Nord");
}

TEST(settings_can_move_to_another_computer) {
    const auto* tabs = findNativeOption("tabs.compact");
    const auto edge = [](Color color) { return [color](Theme& theme) { theme[Slot::Accent] = color; }; };

    // Two own themes, a favorite, a layout, fonts, options of Notepad++.
    Desk desk;
    desk.controller.use("nord");
    desk.controller.edit("accent", edge(rgb(0x112233)));
    desk.controller.duplicate("own-nord-mine");
    desk.controller.edit("accent", edge(rgb(0x445566)));
    desk.controller.toggleFavorite("own-nord-mine");
    desk.controller.change([](Settings& s) {
        s.text.fontFamily = "Consolas";
        s.frame.titleBar = FrameOptions::TitleBar::Merged;
        s.lineSpacing = 4;
    });
    desk.controller.setOption(*tabs, 1);
    desk.controller.setDialogFont(L"Verdana");
    desk.controller.saveLayout("Work");
    desk.controller.saveLayout("The same");
    desk.settle();
    const Palette shown = desk.controller.palette();
    const auto file = desk.folder.path() / "moved.json";
    CHECK(desk.controller.exportSettings(file));

    // The other computer has a theme and a layout of the same names already.
    Desk other;
    other.controller.use("nord");
    other.controller.edit("accent", edge(rgb(0x778899)));
    other.controller.toggleFavorite("dracula");
    other.controller.saveLayout("Work");
    other.controller.saveLayout("Home");
    other.controller.useOriginal(true);
    other.editor.setOption(*tabs, 0);
    other.settle();
    const auto accentOf = [&other](std::string_view id) {
        const Theme* theme = other.controller.library().find(id);
        return theme == nullptr ? std::optional<Color>{} : (*theme)[Slot::Accent];
    };
    for (int again = 0; again < 2; ++again) {
        other.controller.importFile(file);
        other.settle();
        const auto message = other.controller.takeMessage();
        CHECK(message && !message->problem);
        const Settings& settings = other.controller.settings();
        CHECK(settings.theme == "own-nord-mine-3");
        CHECK(other.controller.palette().colors == shown.colors);
        CHECK(other.editor.lastPalette.colors == shown.colors);
        CHECK(settings.text.fontFamily == "Consolas" && settings.lineSpacing == 4);
        CHECK(settings.frame.titleBar == FrameOptions::TitleBar::Merged);
        CHECK(other.editor.option(*tabs) == 1 && other.editor.font == L"Verdana");
        // Nothing the user had is gone or changed.
        CHECK(accentOf("own-nord-mine") == rgb(0x778899) && accentOf("own-nord-mine-2") == rgb(0x112233));
        CHECK(settings.layouts.size() == 4 && settings.layouts[2].name == "Work 2");
        CHECK(settings.favorites.size() == 2);
        CHECK(other.controller.isFavorite("own-nord-mine-2") && other.controller.isFavorite("dracula"));
        // The way back leads to the look of this computer.
        const auto original = settings.original.find("option.tabs.compact");
        CHECK(original != settings.original.end() && original->second == "0");
    }
    CHECK(other.controller.library().find("own-nord-mine-4") == nullptr);
}

TEST(settings_can_come_without_their_theme) {
    Desk desk;
    const auto file = desk.folder.path() / "moved.json";
    desk.controller.use("nord");
    CHECK(desk.controller.exportSettings(file));
    std::string text = *readFile(file);
    text.replace(text.find("\"nord\""), 6, "\"npp-gone\"");
    CHECK(writeFile(file, text));
    desk.controller.use("dracula");
    desk.controller.change([](Settings& s) { s.lineSpacing = 9; });
    desk.controller.importFile(file);
    CHECK(desk.controller.settings().theme == "dracula" && desk.controller.settings().lineSpacing == 0);
    CHECK(desk.controller.takeMessage()->problem);

    // Settings that were saved while no theme was in use change nothing about that.
    Desk plain;
    plain.controller.change([](Settings& s) { s.lineSpacing = 3; });
    CHECK(plain.controller.exportSettings(file));
    plain.controller.change([](Settings& s) { s.lineSpacing = 0; });
    plain.controller.importFile(file);
    plain.settle();
    CHECK(plain.controller.active() == nullptr && plain.controller.settings().lineSpacing == 3);
    CHECK(plain.editor.applied == 0 && !plain.controller.takeMessage()->problem);
}

TEST(damaged_settings_are_set_aside) {
    const testing::TemporaryFolder folder;
    CHECK(writeFile(folder.path() / "settings.json", "{ oh no"));
    testing::StandIn editor;
    Controller controller(editor, folder.path(), builtInThemes());
    CHECK(controller.settings() == Settings{});
    CHECK(readFile(folder.path() / "settings.damaged.json") == "{ oh no");
}

TEST(layouts_name_real_options) {
    for (const auto& layout : Controller::builtInLayouts()) {
        CHECK(layout.options.size() == Controller::builtInLayouts().front().options.size());
        for (const auto& [id, value] : layout.options) {
            const auto* option = findNativeOption(id);
            CHECK(option != nullptr && !option->needsRestart);
        }
    }
    Desk desk;
    desk.controller.saveLayout("Mine");
    desk.controller.saveLayout("Mine");
    CHECK(desk.controller.settings().layouts.size() == 1);
    CHECK(desk.controller.settings().layouts[0].options.size() > 30);
    desk.controller.removeLayout("Mine");
    CHECK(desk.controller.settings().layouts.empty());
}

// ---- Presets

/// Two presets that differ in everything a preset can hold.
void saveWorkAndNight(Desk& desk) {
    desk.controller.use("github-light");
    desk.controller.useLayout(Controller::builtInLayouts()[0]);
    desk.controller.change([](Settings& s) { s.text.fontFamily = "Consolas"; });
    desk.controller.setDialogFont(L"Segoe UI");
    desk.controller.savePreset("Work");
    desk.controller.use("dracula");
    desk.controller.useLayout(Controller::builtInLayouts()[3]);
    desk.controller.change([](Settings& s) {
        s.accent = {AccentChoice::Source::Own, rgb(0xabcdef)};
        s.toolbarIcons = ToolbarIcons::Whole;
        s.frame.opacity = 90;
        s.text = {"Cascadia Mono", 14, TextOptions::Choice::On, TextOptions::Choice::Off};
        s.lineSpacing = 5;
        s.adaptOwnLanguages = false;
    });
    desk.controller.setOption(*findNativeOption("toolbar.icons"), 3);
    desk.controller.setDialogFont(L"Verdana");
    desk.controller.savePreset("  Night ");
    desk.settle();
}

TEST(a_preset_keeps_the_whole_look) {
    Desk desk;
    saveWorkAndNight(desk);
    const auto& settings = desk.controller.settings();
    CHECK(settings.presets.size() == 2 && settings.preset == "Night" && !settings.before);
    const auto night = desk.editor.captureOptions();
    const Appearance look = settings;

    desk.controller.usePreset("Work");
    desk.settle();
    CHECK(settings.theme == "github-light" && settings.preset == "Work" && settings.accent == AccentChoice{});
    CHECK(settings.text.fontFamily == "Consolas" && settings.lineSpacing == 0 && settings.frame.opacity == 100);
    CHECK(desk.editor.lastTheme == "GitHub Light" && desk.editor.font == L"Segoe UI");
    CHECK(desk.editor.option(*findNativeOption("toolbar.visible")) == 1);
    CHECK(sameLook(desk.controller.present(), *desk.controller.findPreset("Work")));
    CHECK(!settings.before); // the other look is a preset too

    desk.controller.useNextPreset();
    desk.settle();
    CHECK(static_cast<const Appearance&>(settings) == look && desk.editor.captureOptions() == night);
    CHECK(desk.editor.lastPalette[Slot::Accent] == rgb(0xabcdef));
    CHECK(desk.controller.paletteOf(*desk.controller.findPreset("Night")).colors == desk.editor.lastPalette.colors);

    // All of it is still there after a restart.
    Controller again(desk.editor, desk.folder.path(), builtInThemes());
    again.start();
    CHECK(again.settings() == settings);
    again.usePreset("nothing of that name");
    CHECK(again.settings() == settings);
}

TEST(a_preset_leaves_habits_alone) {
    Desk desk;
    saveWorkAndNight(desk);
    const auto* doubleClick = findNativeOption("tabs.doubleClickCloses");
    desk.controller.setOption(*doubleClick, 1);
    CHECK(sameLook(desk.controller.present(), *desk.controller.findPreset("Night")));
    desk.controller.usePreset("Work");
    CHECK(desk.editor.option(*doubleClick) == 1);
}

TEST(a_changed_preset_can_be_saved_or_used_again) {
    Desk desk;
    saveWorkAndNight(desk);
    const auto& presets = desk.controller.settings().presets;
    desk.controller.change([](Settings& s) { s.lineSpacing = 9; });
    CHECK(!sameLook(desk.controller.present(), presets[1]));
    desk.controller.usePreset("Night");
    CHECK(desk.controller.settings().lineSpacing == 5);
    desk.controller.change([](Settings& s) { s.lineSpacing = 7; });
    desk.controller.savePreset("Night");
    CHECK(presets.size() == 2 && presets[1].name == "Night" && presets[1].lineSpacing == 7);
    desk.controller.savePreset("   ");
    CHECK(presets.size() == 2);
}

TEST(the_look_before_a_preset_can_come_back) {
    Desk desk;
    saveWorkAndNight(desk);
    const auto& settings = desk.controller.settings();
    desk.controller.use("nord");
    desk.controller.setOption(*findNativeOption("margins.fold"), 4);
    const Preset mine = desk.controller.present();
    desk.controller.usePreset("Work");
    CHECK(settings.before && sameLook(*settings.before, mine) && settings.before->name == "Night");
    desk.controller.usePreset("Night"); // replaces a look that is a preset, so nothing gets lost
    CHECK(settings.before && sameLook(*settings.before, mine));

    desk.controller.useLookBefore();
    CHECK(sameLook(desk.controller.present(), mine) && settings.theme == "nord" && settings.preset == "Night");
    CHECK(!settings.before);
    desk.controller.useLookBefore();
    CHECK(sameLook(desk.controller.present(), mine));

    // From a look that no preset has, it goes back and forth.
    desk.controller.usePreset("Work");
    desk.controller.change([](Settings& s) { s.lineSpacing = 2; });
    desk.controller.useLookBefore();
    CHECK(settings.theme == "nord" && settings.before && settings.before->lineSpacing == 2);
    desk.controller.useLookBefore();
    CHECK(settings.theme == "github-light" && settings.lineSpacing == 2 && settings.preset == "Work");
}

TEST(presets_work_without_a_theme) {
    Desk desk;
    const auto* compact = findNativeOption("tabs.compact");
    desk.editor.setStyles("mine", "mine too");
    desk.editor.setOption(*compact, 0);
    const auto first = desk.editor.everything();
    desk.controller.savePreset("Mine");
    desk.controller.useFreshLook();
    desk.controller.setOption(*findNativeOption("caret.shape"), 3);
    desk.controller.savePreset("Plain");
    const auto plain = desk.editor.everything();
    desk.controller.use("nord");
    desk.controller.savePreset("Nord");

    desk.controller.usePreset("Plain");
    CHECK(desk.controller.freshLookInUse() && desk.editor.everything() == plain);
    desk.controller.usePreset("Nord");
    CHECK(desk.controller.settings().theme == "nord" && desk.editor.dark);
    CHECK(sameLook(desk.controller.present(), *desk.controller.findPreset("Nord")));
    desk.controller.usePreset("Mine");
    CHECK(!desk.controller.colorsReplaced() && desk.editor.everything() == first);
    CHECK(sameLook(desk.controller.present(), *desk.controller.findPreset("Mine")));
    for (const char* name : {"Plain", "Mine", "Plain", "Nord"}) {
        desk.controller.usePreset(name);
        CHECK(sameLook(desk.controller.present(), *desk.controller.findPreset(name)));
    }
}

TEST(presets_take_turns_by_day_and_at_night) {
    Desk desk;
    saveWorkAndNight(desk);
    const auto& settings = desk.controller.settings();
    desk.controller.change([](Settings& s) {
        s.automation.mode = Automation::Mode::FollowWindows;
        s.automation.lightPreset = "Work";
        s.automation.darkPreset = "Night";
    });
    CHECK(settings.preset == "Work" && settings.text.fontFamily == "Consolas");
    desk.editor.windowsDark = true;
    desk.controller.systemColorsChanged();
    CHECK(settings.preset == "Night" && settings.lineSpacing == 5);

    // What is changed in between stays until the next turn, over a restart too.
    desk.controller.change([](Settings& s) { s.lineSpacing = 1; });
    desk.controller.flush();
    Controller again(desk.editor, desk.folder.path(), builtInThemes());
    again.start();
    CHECK(again.settings().preset == "Night" && again.settings().lineSpacing == 1);
    desk.editor.windowsDark = false;
    again.systemColorsChanged();
    CHECK(again.settings().preset == "Work" && again.settings().lineSpacing == 0);
    CHECK(again.settings().before && again.settings().before->lineSpacing == 1);
    again.switchBrightness();
    CHECK(again.settings().preset == "Night" && again.settings().lineSpacing == 5);

    // Before Notepad++ is ready, its options cannot change.
    again.flush();
    Controller early(desk.editor, desk.folder.path(), builtInThemes());
    const auto options = desk.editor.captureOptions();
    early.start(true);
    CHECK(early.settings().preset == "Night" && desk.editor.captureOptions() == options);
    (void)early.tick(5000, false);
    CHECK(early.settings().preset == "Work" && desk.editor.captureOptions() != options);
}

TEST(a_look_without_a_theme_has_its_turn_too) {
    Desk desk;
    desk.controller.useFreshLook();
    desk.controller.savePreset("Plain");
    desk.controller.use("nord");
    desk.controller.savePreset("Night");
    desk.controller.change([](Settings& s) {
        s.automation = {.mode = Automation::Mode::FollowWindows, .lightPreset = "Plain", .darkPreset = "Night"};
    });
    CHECK(desk.controller.freshLookInUse());
    desk.editor.windowsDark = true;
    desk.controller.flush();
    Controller again(desk.editor, desk.folder.path(), builtInThemes());
    again.start();
    CHECK(again.settings().theme == "nord");

    // Who goes back to a look of their own is left alone.
    again.useOriginal(false);
    desk.editor.windowsDark = false;
    again.systemColorsChanged();
    CHECK(!again.colorsReplaced());
    // And what they pick next stays until the next turn.
    again.use("dracula");
    (void)again.tick(5000, false);
    (void)again.tick(6000, false);
    CHECK(again.settings().theme == "dracula");
    desk.editor.windowsDark = true;
    again.systemColorsChanged();
    CHECK(again.settings().theme == "nord");
}

TEST(presets_follow_names) {
    Desk desk;
    saveWorkAndNight(desk);
    const auto& settings = desk.controller.settings();
    desk.controller.change([](Settings& s) { s.automation.darkPreset = "Night"; });
    CHECK(desk.controller.renamePreset("Night", " Evening "));
    CHECK(settings.preset == "Evening" && settings.automation.darkPreset == "Evening");
    CHECK(!desk.controller.renamePreset("Evening", "Work") && desk.controller.takeMessage()->problem);
    CHECK(desk.controller.findPreset("Evening") != nullptr && desk.controller.renamePreset("Evening", "  "));
    CHECK(desk.controller.freePresetName("Work") == "Work 2" && desk.controller.freePresetName("Play") == "Play");
    desk.controller.movePresetToFront("Evening");
    CHECK(settings.presets[0].name == "Evening" && settings.presets[1].name == "Work");

    // Themes can be renamed and deleted as well.
    desk.controller.duplicate("nord");
    desk.controller.savePreset("Own");
    desk.controller.rename("Fjord");
    CHECK(desk.controller.findPreset("Own")->theme == "own-fjord");
    desk.controller.remove("own-fjord");
    CHECK(desk.controller.findPreset("Own")->theme == "modern-dark");

    desk.controller.removePreset("Evening");
    CHECK(settings.presets.size() == 2 && settings.automation.darkPreset.empty() && settings.preset == "Own");
    desk.controller.removePreset("Own");
    CHECK(settings.preset.empty() && settings.theme == "modern-dark"); // the look itself stays
    desk.controller.useNextPreset();
    CHECK(settings.preset == "Work");
}

TEST(a_preset_survives_the_loss_of_its_theme) {
    Desk desk;
    desk.controller.use("nord");
    desk.controller.change([](Settings& s) { s.lineSpacing = 3; });
    desk.controller.savePreset("Work");
    desk.controller.use("dracula");
    desk.controller.change([](Settings& s) { s.lineSpacing = 0; });
    desk.controller.flush();
    const auto file = desk.folder.path() / "settings.json";
    std::string text = *readFile(file);
    for (auto at = text.find("\"nord\""); at != std::string::npos; at = text.find("\"nord\"")) {
        text.replace(at, 6, "\"npp-gone\"");
    }
    CHECK(writeFile(file, text));
    Controller again(desk.editor, desk.folder.path(), builtInThemes());
    again.start();
    again.usePreset("Work");
    CHECK(again.takeMessage()->problem);
    CHECK(again.settings().theme == "dracula" && again.settings().lineSpacing == 3);
}

TEST(a_preset_can_be_given_to_someone_else) {
    Desk desk;
    saveWorkAndNight(desk);
    desk.controller.edit("accent", [](Theme& theme) { theme[Slot::CurrentLine] = rgb(0x112233); });
    desk.controller.change([](Settings& s) { s.accent = {}; });
    desk.controller.savePreset("Night");
    desk.settle();
    const auto file = desk.folder.path() / "night.json";
    CHECK(desk.controller.exportPreset("Night", file) && !desk.controller.exportPreset("None", file));

    Desk other;
    other.controller.use("paper");
    other.controller.savePreset("Night");
    other.controller.change([](Settings& s) { s.lineSpacing = 8; });
    for (int again = 0; again < 2; ++again) {
        other.controller.importFile(file);
        other.settle();
        const auto& settings = other.controller.settings();
        const auto message = other.controller.takeMessage();
        CHECK(!message->problem && message->text.find(L"Night 2") != std::wstring::npos);
        CHECK(settings.presets.size() == 2 && settings.preset == "Night 2" && settings.theme == "own-dracula-mine");
        CHECK(other.editor.lastPalette.colors == desk.editor.lastPalette.colors && other.editor.font == L"Verdana");
        CHECK(settings.before && settings.before->theme == "paper" && settings.before->lineSpacing == 8);
    }
}

TEST(presets_move_along_with_the_settings) {
    Desk desk;
    saveWorkAndNight(desk);
    desk.controller.change([](Settings& s) { s.automation.darkPreset = "Night"; });
    const auto file = desk.folder.path() / "moved.json";
    CHECK(desk.controller.exportSettings(file));
    CHECK(!parseBackup(*readFile(file))->settings.before);

    Desk other;
    other.controller.use("paper");
    other.controller.savePreset("Night");
    other.controller.importFile(file);
    other.controller.importFile(file);
    const auto& settings = other.controller.settings();
    CHECK(settings.presets.size() == 3 && settings.presets[2].name == "Night 2");
    CHECK(settings.presets[0].theme == "paper" && settings.automation.darkPreset == "Night 2");
    other.settle();
    CHECK(sameLook(other.controller.present(), settings.presets[2]));
}

TEST(problems_reach_the_user) {
    Desk desk;
    desk.editor.problem = "It did not work.";
    desk.controller.use("nord");
    desk.settle();
    const auto message = desk.controller.takeMessage();
    CHECK(message && message->problem && message->text == L"It did not work.");
    CHECK(!desk.controller.takeMessage());
    desk.controller.say(L"Old news");
    desk.controller.forgetNews();
    CHECK(!desk.controller.takeMessage());
    desk.controller.say(L"A problem", true);
    desk.controller.forgetNews();
    CHECK(desk.controller.takeMessage());
}

TEST(two_failed_starts_in_a_row_are_noticed) {
    const testing::TemporaryFolder folder;
    const auto file = folder.path() / "starting";
    StartGuard first(file);
    CHECK(first.begin());
    CHECK(std::filesystem::exists(file));
    first.passed();
    CHECK(!std::filesystem::exists(file));

    // Process 4 belongs to Windows and cannot be asked, just like one that has ended.
    CHECK(writeFile(file, "4294967292 0"));
    CHECK(StartGuard(file).begin());
    CHECK(writeFile(file, "4294967292 1"));
    CHECK(!StartGuard(file).begin());
}

} // namespace
} // namespace nppthemes
