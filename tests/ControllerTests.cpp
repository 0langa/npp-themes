#include <windows.h>

#include <algorithm>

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
    desk.controller.useLayout(Controller::layoutPresets()[3]);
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

TEST(damaged_settings_are_set_aside) {
    const testing::TemporaryFolder folder;
    CHECK(writeFile(folder.path() / "settings.json", "{ oh no"));
    testing::StandIn editor;
    Controller controller(editor, folder.path(), builtInThemes());
    CHECK(controller.settings() == Settings{});
    CHECK(readFile(folder.path() / "settings.damaged.json") == "{ oh no");
}

TEST(layouts_name_real_options) {
    for (const auto& layout : Controller::layoutPresets()) {
        CHECK(layout.options.size() == Controller::layoutPresets().front().options.size());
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

TEST(problems_reach_the_user) {
    Desk desk;
    desk.editor.problem = "It did not work.";
    desk.controller.use("nord");
    desk.settle();
    const auto message = desk.controller.takeMessage();
    CHECK(message && message->problem && message->text == L"It did not work.");
    CHECK(!desk.controller.takeMessage());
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
