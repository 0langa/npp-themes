#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cwctype>
#include <random>
#include <set>

#include "Check.h"
#include "StandIn.h"
#include "core/BuiltInThemes.h"
#include "ui/Logo.h"
#include "ui/ThemeWindow.h"

namespace nppthemes {
namespace {

/// The theme window without a window: frames are drawn into memory.
struct Stage {
    testing::TemporaryFolder folder;
    testing::StandIn editor;
    Controller controller{editor, folder.path(), builtInThemes()};
    ThemeWindow window{::GetModuleHandleW(nullptr), controller};
    double seconds{1};

    const BackBuffer& frame(const Ui::Input& input = {}) {
        return window.render(1080, 760, 1.0f, input, seconds += 0.5);
    }
    void rest() {
        for (int i = 0; i < 6; ++i) {
            frame();
        }
    }
    [[nodiscard]] const WidgetInfo* find(std::wstring_view name) {
        const auto& all = window.ui().widgets();
        const auto found = std::find_if(
            all.begin(), all.end(), [name](const auto& w) { return w.name == name && w.role != WidgetRole::Heading; });
        return found == all.end() ? nullptr : &*found;
    }
    bool click(std::wstring_view name) {
        rest();
        const auto* widget = find(name);
        if (widget == nullptr) {
            return false;
        }
        const Point at = widget->area.center();
        frame({.mouse = at, .pressed = true, .down = true});
        frame({.mouse = at, .released = true});
        frame({.mouse = at});
        return true;
    }
    void press(int key) {
        frame({.key = key});
    }
};

TEST(every_page_draws_in_every_kind_of_theme) {
    Stage stage;
    for (const char* theme : {"modern-dark", "modern-light", "high-contrast-dark", "synthwave-84"}) {
        stage.controller.use(theme);
        for (int page = 0; page < static_cast<int>(Page::Count); ++page) {
            stage.window.pages().show(static_cast<Page>(page));
            const auto& picture = stage.frame();
            const std::set<std::uint32_t> colors(picture.pixels(), picture.pixels() + 1080 * 760);
            CHECK(colors.size() > 50);
            std::set<WidgetId> ids;
            for (const auto& widget : stage.window.ui().widgets()) {
                CHECK(!widget.name.empty());
                CHECK(ids.insert(widget.id).second); // two widgets with one id would act as one
            }
        }
    }
}

TEST(things_of_the_same_name_are_told_apart) {
    Stage stage;
    stage.controller.use("nord");
    for (const char* name : {"Nord", "save", "more.Nord", "Nord.remove", "own.Nord"}) {
        stage.controller.saveLayout(name);
        stage.controller.savePreset(name);
    }
    stage.window.pages().search(L"nord");
    for (const Page page : {Page::Presets, Page::Window, Page::Themes}) {
        stage.rest();
        std::set<WidgetId> ids;
        for (const auto& widget : stage.window.ui().widgets()) {
            CHECK(ids.insert(widget.id).second);
        }
        stage.window.pages().search({});
        stage.window.pages().show(page);
    }
}

TEST(small_and_large_windows_are_fine) {
    Stage stage;
    for (const char* name : {"Work", "Night", "A preset with a name that is a good deal longer than its card"}) {
        stage.controller.savePreset(name);
    }
    for (int page = 0; page < static_cast<int>(Page::Count); ++page) {
        stage.window.pages().show(static_cast<Page>(page));
        for (const auto& [width, height, scale] :
             {std::tuple{860, 560, 1.0f}, std::tuple{1720, 1120, 2.0f}, std::tuple{2560, 1400, 1.25f}}) {
            const auto& picture = stage.window.render(width, height, scale, {}, stage.seconds += 0.5);
            CHECK(picture.width() == width && picture.height() == height);
        }
    }
}

TEST(clicking_a_card_uses_the_theme) {
    Stage stage;
    CHECK(stage.click(L"Modern Light"));
    CHECK(stage.controller.settings().theme == "modern-light");
    CHECK(stage.controller.settings().welcomed);
    CHECK(stage.click(L"Add to favorites: Modern Light"));
    CHECK(stage.controller.isFavorite("modern-light"));
    CHECK(stage.controller.settings().theme == "modern-light"); // the star is not the card
    CHECK(stage.click(L"Notepad++\u2019s own look"));
    CHECK(stage.controller.freshLookInUse());
}

TEST(there_are_three_ways_back) {
    Stage stage;
    stage.window.pages().show(Page::Backup);
    stage.rest();
    CHECK(!stage.find(L"Bring back")->enabled && !stage.find(L"Undo all")->enabled);
    stage.controller.use("nord");
    CHECK(stage.click(L"Use it"));
    CHECK(stage.controller.freshLookInUse());
    CHECK(stage.click(L"Bring back"));
    CHECK(!stage.controller.colorsReplaced() && !stage.controller.settings().original.empty());
    CHECK(stage.click(L"Undo all"));
    CHECK(stage.controller.settings().original.empty());
}

TEST(formatting_can_be_taken_away_from_a_theme) {
    Stage stage;
    stage.window.pages().search(L"syntax colors");
    stage.rest();
    CHECK(stage.find(L"No syntax colors") == nullptr); // Notepad++ would show the text in its own yellow
    stage.controller.use("nord");
    CHECK(stage.click(L"No syntax colors"));
    CHECK(stage.editor.option(*findNativeOption("overrides.text")) == 1);
}

TEST(a_click_reaches_what_lies_on_top) {
    Stage stage;
    auto& ui = stage.window.ui();
    const auto pressEverything = [&stage, &ui] {
        stage.rest();
        std::vector<WidgetId> ids;
        for (const auto& widget : ui.widgets()) {
            if (widget.focusable && widget.enabled) {
                ids.push_back(widget.id);
            }
        }
        int pressed = 0;
        for (const WidgetId id : ids) {
            stage.frame();
            const auto& all = ui.widgets();
            const auto widget = std::find_if(all.begin(), all.end(), [id](const auto& w) { return w.id == id; });
            if (widget == all.end()) {
                continue;
            }
            Point at = widget->shown.center();
            if (widget->role == WidgetRole::Slider) {
                at.x = widget->shown.right() - 150; // it only takes up the last part of its row
            }
            const auto top =
                std::find_if(all.rbegin(), all.rend(), [at](const auto& w) { return w.shown.contains(at); });
            if (top == all.rend() || top->id != id) {
                continue;
            }
            stage.frame({.mouse = at, .pressed = true, .down = true});
            CHECK(ui.focused() == id);
            ui.cancelText();
            stage.frame({.mouse = {-1, -1}, .down = true}); // let go elsewhere, so it does nothing
            stage.frame({.mouse = {-1, -1}, .released = true});
            ++pressed;
        }
        return pressed;
    };
    for (int page = 0; page < static_cast<int>(Page::Count); ++page) {
        stage.window.pages().show(static_cast<Page>(page));
        CHECK(pressEverything() > 10);
    }
    stage.window.perform({.id = ui.id("search"), .text = L"tab"});
    CHECK(pressEverything() > 10);
    CHECK(stage.find(L"Clear the search") != nullptr);
}

TEST(rows_change_options) {
    Stage stage;
    CHECK(stage.click(L"Toolbar and tabs"));
    const auto* toolbar = findNativeOption("toolbar.visible");
    CHECK(stage.editor.option(*toolbar) == 1);
    CHECK(stage.click(L"Toolbar"));
    CHECK(stage.editor.option(*toolbar) == 0);
    CHECK(stage.click(L"Window"));
    CHECK(stage.click(L"Merged with the menu"));
    CHECK(stage.controller.settings().frame.titleBar == FrameOptions::TitleBar::Merged);
}

TEST(lists_open_and_close) {
    Stage stage;
    stage.window.pages().show(Page::Window);
    CHECK(stage.click(L"Window corners"));
    CHECK(stage.window.ui().popupOpen());
    CHECK(stage.click(L"Square"));
    CHECK(!stage.window.ui().popupOpen());
    CHECK(stage.controller.settings().frame.corners == FrameOptions::Corners::Square);
    CHECK(stage.click(L"Window corners"));
    stage.press(VK_DOWN);
    stage.press(VK_RETURN);
    stage.rest();
    CHECK(stage.controller.settings().frame.corners == FrameOptions::Corners::Round);
    CHECK(stage.click(L"Window corners"));
    stage.press(VK_ESCAPE);
    CHECK(!stage.window.ui().popupOpen());
}

TEST(lists_open_with_the_keyboard) {
    Stage stage;
    stage.window.pages().show(Page::Window);
    stage.rest();
    const auto corners = stage.controller.settings().frame.corners;
    for (const int key : {VK_RETURN, VK_SPACE, VK_DOWN}) {
        stage.window.ui().focus(stage.find(L"Window corners")->id);
        stage.press(key);
        stage.rest();
        CHECK(stage.window.ui().popupOpen());
        stage.press(VK_ESCAPE);
        CHECK(!stage.window.ui().popupOpen());
        CHECK(stage.controller.settings().frame.corners == corners);
    }
}

TEST(what_a_screen_reader_uses_comes_into_view) {
    Stage stage;
    stage.window.pages().show(Page::Colors);
    stage.rest();
    const auto place = [&stage](std::wstring_view name) {
        const auto* widget = stage.find(name);
        return widget != nullptr ? widget->area : Rect{};
    };
    const float colorsBefore = stage.window.ui().widgets().back().area.y;
    stage.window.pages().show(Page::Window);
    stage.rest();
    CHECK(place(L"Font in dialogs").y > 760);
    stage.window.ui().perform({.id = stage.find(L"Font in dialogs")->id, .onlyFocus = true});
    stage.rest();
    CHECK(place(L"Font in dialogs").y > 0 && place(L"Font in dialogs").bottom() < 760);
    CHECK(stage.window.ui().focused() == stage.find(L"Font in dialogs")->id);
    CHECK(!stage.window.ui().popupOpen());

    stage.window.pages().show(Page::Themes);
    stage.rest();
    stage.window.pages().show(Page::Window);
    stage.press(VK_HOME);
    stage.rest();
    CHECK(place(L"Font in dialogs").y > 760);
    stage.window.ui().perform({.id = stage.find(L"Font in dialogs")->id});
    stage.rest();
    CHECK(stage.window.ui().popupOpen());
    for (const wchar_t letter : std::wstring_view(L" segoe ui")) {
        (void)stage.window.render(1080, 760, 1.0f, {.letter = letter}, stage.seconds += 0.1);
    }
    CHECK(place(L"Segoe UI").h > 0 && place(L"Segoe UI").y > 0 && place(L"Segoe UI").bottom() < 760);
    stage.press(VK_RETURN);
    stage.rest();
    CHECK(stage.editor.font == L"Segoe UI");

    // Only this page has scrolled.
    stage.window.pages().show(Page::Colors);
    stage.rest();
    CHECK(stage.window.ui().widgets().back().area.y == colorsBefore);
}

/// On a slow computer, drawing fonts for the first time takes longer than someone needs to type the next letter.
TEST(letters_for_an_open_list_belong_together_however_long_it_takes_to_draw) {
    BackBuffer buffer;
    Canvas canvas;
    Ui ui;
    const std::vector<std::wstring> texts{L"Arial", L"Ebrima", L"Segoe Print", L"Segoe UI"};
    int selected = 0;
    double seconds = 1;
    const auto frame = [&](const Ui::Input& input, double later) {
        const HDC dc = buffer.prepare(nullptr, 600, 400);
        CHECK(canvas.begin(dc, {0, 0, 600, 400}, 1.0f));
        ui.begin(canvas, {600, 400}, UiColors::from({}), input, seconds += later);
        (void)ui.listRow("list", L"List", L"", texts, selected);
        (void)ui.end();
        canvas.end();
    };
    const auto choose = [&](std::wstring_view letters, double drawing, double pause) {
        ui.perform({.id = ui.id("list")});
        frame({}, 0.1);
        frame({}, 0.1);
        for (const wchar_t letter : letters) {
            frame({.key = static_cast<int>(std::towupper(letter))},
                  pause); // the key comes before the letter it stands for
            frame({.letter = letter}, 0.01);
            frame({}, drawing);
        }
        frame({.key = VK_RETURN}, 0.1);
        frame({}, 0.1);
        return selected;
    };
    CHECK(choose(L"segoe u", 0.01, 0.1) == 3);
    CHECK(choose(L"ebrima", 0.01, 0.1) == 1);
    CHECK(choose(L"segoe u", 1.5, 0.1) == 3); // slow to draw, quick to type
    CHECK(choose(L"se", 0.01, 2.0) == 1);     // after a pause, a letter starts anew
}

TEST(changes_show_without_moving_the_mouse) {
    BackBuffer buffer;
    Canvas canvas;
    Ui ui;
    const std::vector<std::wstring> texts{L"One", L"Two"};
    int selected = 0;
    int amount = 0;
    bool on = false;
    std::wstring told;
    double seconds = 1;
    // Draws only as long as the window would. The text on top is drawn before the rows can change anything.
    const auto draw = [&] {
        const HDC target = buffer.prepare(nullptr, 600, 400);
        for (bool more = true; more;) {
            CHECK(canvas.begin(target, {0, 0, 600, 400}, 1.0f));
            ui.begin(canvas, {600, 400}, UiColors::from({}), {}, seconds += 0.5);
            ui.setColumn({10, 10, 580, 0});
            told = std::to_wstring(selected) + L" " + std::to_wstring(amount) + (on ? L" on" : L" off");
            ui.paragraph(told);
            (void)ui.listRow("list", L"List", L"", texts, selected);
            (void)ui.sliderRow("slider", L"Slider", L"", amount, 0, 10, 1, L"");
            (void)ui.toggleRow("toggle", L"Toggle", L"", on);
            more = ui.end();
            canvas.end();
        }
    };
    const auto shown = [&ui](std::wstring_view name) {
        const auto& all = ui.widgets();
        const auto found = std::find_if(all.begin(), all.end(), [name](const auto& w) { return w.name == name; });
        return found == all.end() ? std::wstring{} : found->value;
    };
    draw();
    ui.perform({.id = ui.id("list")});
    draw();
    ui.perform({.id = ui.id("list") + 1001});
    draw();
    CHECK(selected == 1 && shown(L"List") == L"Two" && told == L"1 0 off");
    ui.perform({.id = ui.id("slider"), .number = 7.0f});
    draw();
    CHECK(told == L"1 7 off");
    ui.perform({.id = ui.id("toggle")});
    draw();
    CHECK(told == L"1 7 on");
}

TEST(the_font_of_dialogs_shows_even_if_windows_does_not_list_it) {
    Stage stage;
    stage.window.pages().show(Page::Window);
    for (const auto* font : {L"MS Shell Dlg", L"A font of another computer"}) {
        stage.editor.font = font;
        stage.rest();
        const auto* list = stage.find(L"Font in dialogs");
        CHECK(list != nullptr && list->value == font);
    }
}

TEST(the_logo_comes_in_every_size) {
    for (const int size : {16, 20, 24, 28, 32, 36, 40, 48, 56, 64, 96, 256}) {
        const HICON icon = loadLogo(size);
        ICONINFO parts{};
        BITMAP picture{};
        CHECK(icon != nullptr && ::GetIconInfo(icon, &parts) != FALSE);
        CHECK(::GetObjectW(parts.hbmColor, sizeof(picture), &picture) != 0);
        CHECK(picture.bmWidth == size && picture.bmHeight == size);
        ::DeleteObject(parts.hbmColor);
        ::DeleteObject(parts.hbmMask);
        ::DestroyIcon(icon);
    }
}

TEST(the_about_section_leads_to_github) {
    Stage stage;
    stage.window.pages().show(Page::Backup);
    const auto opens = [&stage](std::wstring_view button) {
        stage.rest();
        const auto* widget = stage.find(button);
        if (widget == nullptr) {
            return std::wstring{};
        }
        stage.window.ui().perform({.id = widget->id});
        stage.frame();
        const auto request = stage.window.pages().takeRequest();
        return request && request->kind == Request::Kind::OpenLink ? request->text : std::wstring{};
    };
    CHECK(opens(L"Open GitHub") == L"https://github.com/0langa/npp-themes");
    CHECK(opens(L"Report on GitHub") == L"https://github.com/0langa/npp-themes/issues");
}

TEST(the_theme_in_use_can_be_saved_and_exported) {
    for (const Page page : {Page::Themes, Page::Colors}) {
        Stage stage;
        stage.window.pages().show(page);
        stage.rest();
        CHECK(!stage.find(L"Save as\u2026")->enabled && !stage.find(L"Export\u2026")->enabled);
        stage.controller.use("nord");
        CHECK(stage.click(L"Export\u2026"));
        const auto request = stage.window.pages().takeRequest();
        CHECK(request && request->kind == Request::Kind::ExportTheme && request->subject == "nord");

        // The caret is in the field, and Enter saves.
        auto& ui = stage.window.ui();
        CHECK(stage.click(L"Save as\u2026"));
        CHECK(ui.textEdit() && ui.textEdit()->text == L"Nord (mine)");
        ui.textChanged(L" Fjord ", false);
        stage.frame();
        ui.textChanged(L" Fjord ", true, true);
        stage.rest();
        CHECK(stage.controller.settings().theme == "own-fjord");
        CHECK(stage.controller.active()->name == "Fjord");
        CHECK(stage.find(L"Cancel") == nullptr);

        // A click elsewhere is no answer yet, the button is.
        CHECK(stage.click(L"Save as\u2026"));
        CHECK(ui.textEdit()->text == L"Fjord 2");
        ui.textChanged(L"Sound", true);
        stage.rest();
        CHECK(stage.controller.settings().theme == "own-fjord");
        CHECK(stage.click(L"Save"));
        CHECK(stage.controller.settings().theme == "own-sound");

        // Nothing is saved without a name, or after a change of mind.
        const auto count = stage.controller.library().themes().size();
        CHECK(stage.click(L"Save as\u2026"));
        ui.textChanged(L"  ", true, true);
        stage.rest();
        CHECK(stage.find(L"Save") != nullptr && !stage.find(L"Save")->enabled);
        CHECK(stage.click(L"Cancel"));
        CHECK(stage.find(L"Save") == nullptr);
        CHECK(stage.click(L"Save as\u2026"));
        ui.cancelText(); // Escape in the field
        stage.rest();
        CHECK(stage.find(L"Save") == nullptr && !ui.wantsEscape());
        CHECK(stage.click(L"Save as\u2026"));
        ui.textChanged(L"Other", true);
        CHECK(ui.wantsEscape());
        stage.press(VK_ESCAPE); // and outside of it
        stage.rest();
        CHECK(stage.find(L"Save") == nullptr);
        CHECK(stage.click(L"Save as\u2026"));
        stage.controller.use("dracula");
        stage.rest();
        CHECK(stage.find(L"Save") == nullptr);
        CHECK(stage.controller.library().themes().size() == count);
    }
}

TEST(presets_are_saved_and_used_on_their_page) {
    Stage stage;
    auto& ui = stage.window.ui();
    const auto& settings = stage.controller.settings();
    const auto save = [&](std::wstring_view proposed, const std::wstring& name) {
        CHECK(stage.click(L"Save the present look\u2026"));
        CHECK(ui.textEdit() && ui.textEdit()->text == proposed);
        ui.textChanged(name, true, true);
        stage.rest();
        CHECK(stage.find(L"Cancel") == nullptr);
    };
    CHECK(stage.click(L"Presets"));
    save(L"My look", L"Plain");
    stage.controller.use("nord");
    save(L"Nord", L"Nord");
    save(L"Nord 2", L" Work ");
    CHECK(settings.presets.size() == 3 && settings.presets[2].name == "Work");

    // A click on a card brings all of it back. Until then, the changes can be kept.
    CHECK(stage.find(L"Preset Work")->on && stage.find(L"Save the changes") == nullptr);
    stage.controller.use("dracula");
    stage.rest();
    CHECK(!stage.find(L"Preset Work")->on && stage.find(L"Save the changes") != nullptr);
    CHECK(stage.find(L"Save the changes")->help.find(L"You have changed \u201CWork\u201D") != std::wstring::npos);
    CHECK(stage.click(L"Preset Work"));
    CHECK(settings.theme == "nord");
    CHECK(stage.click(L"Bring it back"));
    CHECK(settings.theme == "dracula" && settings.preset == "Work");
    CHECK(stage.click(L"Save the changes"));
    CHECK(settings.presets[2].theme == "dracula" && settings.presets[1].theme == "nord");
    stage.rest();
    CHECK(stage.find(L"Preset Work")->on && stage.find(L"Bring it back") == nullptr);
}

TEST(the_menu_of_a_preset_does_the_rest) {
    Stage stage;
    auto& ui = stage.window.ui();
    const auto& settings = stage.controller.settings();
    const auto choose = [&stage](std::wstring_view preset, std::wstring_view entry) {
        return stage.click(L"More for " + std::wstring(preset)) && stage.click(entry);
    };
    stage.controller.use("nord");
    stage.controller.savePreset("Nord");
    stage.controller.savePreset("Work");
    stage.controller.use("paper");
    stage.window.pages().show(Page::Presets);
    CHECK(choose(L"Nord", L"Save the present look in it"));
    CHECK(settings.presets[0].theme == "paper" && settings.preset == "Nord");
    CHECK(choose(L"Work", L"Move to the front"));
    CHECK(settings.presets[0].name == "Work");

    CHECK(choose(L"Work", L"Rename\u2026"));
    stage.rest();
    CHECK(ui.textEdit() && ui.textEdit()->text == L"Work");
    ui.textChanged(L"Nord", true, true); // there is one of this name
    stage.rest();
    CHECK(settings.presets[0].name == "Work" && stage.find(L"Rename") != nullptr);
    ui.cancelText();
    CHECK(stage.click(L"Cancel"));
    CHECK(choose(L"Work", L"Rename\u2026"));
    stage.rest();
    ui.textChanged(L"Day", true, true);
    stage.rest();
    CHECK(settings.presets[0].name == "Day" && stage.find(L"Rename") == nullptr);

    CHECK(choose(L"Day", L"Export\u2026"));
    const auto request = stage.window.pages().takeRequest();
    CHECK(request && request->kind == Request::Kind::ExportPreset && request->subject == "Day");
    CHECK(choose(L"Day", L"Use during the day") && choose(L"Nord", L"Use at night"));
    CHECK(settings.automation.lightPreset == "Day" && settings.automation.darkPreset == "Nord");
    CHECK(choose(L"Day", L"Delete"));
    CHECK(settings.presets.size() == 1 && settings.automation.lightPreset.empty());

    // The page for that shows the preset, and a theme takes its place again.
    stage.window.pages().show(Page::Automatic);
    stage.rest();
    CHECK(stage.find(L"Dark theme")->value == L"Preset \u201CNord\u201D");
    CHECK(stage.click(L"Dark theme") && stage.click(L"Dracula"));
    CHECK(settings.automation.darkPreset.empty() && settings.automation.darkTheme == "dracula");
    CHECK(stage.click(L"Light theme") && stage.click(L"Preset \u201CNord\u201D"));
    CHECK(settings.automation.lightPreset == "Nord");
    stage.window.pages().show(Page::Themes);
    CHECK(choose(L"Modern Light", L"Use during the day"));
    CHECK(settings.automation.lightPreset.empty() && settings.automation.lightTheme == "modern-light");
}

TEST(colors_can_be_picked) {
    Stage stage;
    stage.controller.use("modern-dark");
    stage.window.pages().show(Page::Colors);
    CHECK(stage.click(L"Accent"));
    CHECK(stage.window.ui().popupOpen());
    // Somewhere in the color field, which lies above the field for the number.
    const auto number = stage.find(L"Color value")->area;
    const Point inside{number.x + 100, number.y - 100};
    stage.frame({.mouse = inside, .pressed = true, .down = true});
    stage.frame({.mouse = inside, .down = true});
    stage.frame({.mouse = inside, .released = true});
    CHECK(stage.controller.settings().theme == "own-modern-dark-mine");
    CHECK(stage.controller.canUndo());
}

TEST(the_keyboard_reaches_everything) {
    Stage stage;
    stage.controller.savePreset("Work");
    stage.controller.use("nord");
    for (const Page page : {Page::Presets, Page::Automatic}) {
        stage.window.pages().show(page);
        stage.rest();
        std::set<WidgetId> reached;
        const auto count = stage.window.ui().widgets().size();
        for (std::size_t i = 0; i < count * 2; ++i) {
            stage.press(VK_TAB);
            reached.insert(stage.window.ui().focused());
        }
        for (const auto& widget : stage.window.ui().widgets()) {
            CHECK(!widget.focusable || !widget.enabled || reached.contains(widget.id));
        }
    }
    stage.window.pages().show(Page::Presets);
    stage.rest();
    stage.window.ui().focus(stage.find(L"Preset Work")->id);
    stage.press(VK_RETURN);
    CHECK(stage.controller.settings().theme.empty());
    stage.window.pages().show(Page::Automatic);
    stage.rest();
    stage.window.ui().focus(stage.find(L"With Windows")->id);
    stage.press(VK_SPACE);
    CHECK(stage.controller.settings().automation.mode == Automation::Mode::FollowWindows);
}

TEST(keys_belong_to_the_focused_slider_before_the_page) {
    Stage stage;
    stage.window.pages().show(Page::Window);
    stage.rest();
    const auto opacity = [&stage] { return stage.controller.settings().frame.opacity; };
    const auto place = [&stage] { return stage.find(L"Opacity")->area.y; };
    stage.window.ui().perform({.id = stage.find(L"Opacity")->id, .onlyFocus = true});
    stage.rest();
    const float before = place();
    for (const auto& [key, value] : {std::pair{VK_HOME, 40}, std::pair{VK_RIGHT, 45}, std::pair{VK_UP, 50},
                                     std::pair{VK_DOWN, 45}, std::pair{VK_LEFT, 40}, std::pair{VK_END, 100}}) {
        stage.press(key);
        CHECK(opacity() == value);
    }
    stage.rest();
    CHECK(place() == before);
    // They move the page when no widget needs them.
    stage.window.ui().focus(0);
    for (const auto& [key, moves] : {std::pair{VK_DOWN, -1}, std::pair{VK_UP, 1}, std::pair{VK_NEXT, -1},
                                     std::pair{VK_PRIOR, 1}, std::pair{VK_END, -1}, std::pair{VK_HOME, 1}}) {
        const float from = place();
        stage.press(key);
        stage.rest();
        CHECK((place() - from) * static_cast<float>(moves) > 0);
    }
    CHECK(opacity() == 100);
}

TEST(a_held_tab_key_ends_where_single_presses_would) {
    const auto place = [](Stage& stage) {
        stage.rest();
        const auto& all = stage.window.ui().widgets();
        const auto focused = std::find_if(
            all.begin(), all.end(), [&stage](const auto& widget) { return widget.id == stage.window.ui().focused(); });
        return focused == all.end() ? Rect{} : focused->area;
    };
    Stage slow;
    slow.window.pages().show(Page::Window);
    slow.rest();
    for (int count = 1; count <= 36; ++count) {
        slow.press(VK_TAB);
        const Rect expected = place(slow);
        if (count % 4 != 0) {
            continue;
        }
        Stage held;
        held.window.pages().show(Page::Window);
        held.rest();
        for (int i = 0; i < count; ++i) { // faster than the page moves
            (void)held.window.render(1080, 760, 1.0f, {.key = VK_TAB}, held.seconds += 0.03);
        }
        CHECK(std::fabs(place(held).y - expected.y) <= 1);
    }
}

TEST(a_letter_opens_a_field_that_is_out_of_view) {
    Stage stage;
    stage.window.pages().show(Page::Window);
    stage.rest();
    auto& ui = stage.window.ui();
    const WidgetId field = ui.id("layout.save");
    const auto place = [&] {
        const auto& all = ui.widgets();
        return std::find_if(all.begin(), all.end(), [field](const auto& widget) { return widget.id == field; })->area;
    };
    ui.perform({.id = field, .onlyFocus = true});
    stage.rest();
    stage.frame({.mouse = {600, 400}, .wheel = -20});
    stage.rest();
    CHECK(place().bottom() < 0);
    (void)stage.window.render(1080, 760, 1.0f, {.letter = L'x'}, stage.seconds += 0.01);
    stage.rest();
    CHECK(ui.textEdit() && ui.textEdit()->id == field);
    CHECK(place().y > 0 && place().bottom() < 760);
}

TEST(random_use_does_no_harm) {
    Stage stage;
    std::mt19937 random(20261231); // the same course every time
    const auto pick = [&random](int below) { return static_cast<int>(random() % static_cast<unsigned>(below)); };
    wchar_t rounds[16]{};
    const int count = ::GetEnvironmentVariableW(L"NPPTHEMES_ROUNDS", rounds, 16) > 0 ? ::_wtoi(rounds) : 200;
    constexpr std::array keys{VK_TAB,   VK_RETURN, VK_SPACE, VK_ESCAPE, VK_LEFT,
                              VK_RIGHT, VK_UP,     VK_DOWN,  VK_NEXT,   VK_HOME};
    for (int i = 0; i < count; ++i) {
        const auto& widgets = stage.window.ui().widgets();
        Point at{static_cast<float>(pick(1080)), static_cast<float>(pick(760))};
        if (!widgets.empty() && pick(3) > 0) {
            at = widgets[static_cast<std::size_t>(pick(static_cast<int>(widgets.size())))].area.center();
        }
        switch (pick(6)) {
        case 0:
            stage.frame({.wheel = static_cast<float>(pick(9) - 4), .key = keys[static_cast<std::size_t>(pick(10))]});
            break;
        case 1: { // drag
            const Point to{at.x + static_cast<float>(pick(200) - 100), at.y + static_cast<float>(pick(200) - 100)};
            stage.frame({.mouse = at, .pressed = true, .down = true});
            stage.frame({.mouse = to, .down = true});
            stage.frame({.mouse = to, .released = true});
            break;
        }
        case 2:
            if (stage.window.ui().textEdit()) {
                stage.window.ui().textChanged(pick(2) == 0 ? L"#12ab34" : L"Something else", pick(3) > 0);
            }
            stage.frame({.mouse = at, .letter = static_cast<wchar_t>(L'a' + pick(26))});
            break;
        default:
            stage.frame({.mouse = at, .pressed = true, .down = true});
            stage.frame({.mouse = at, .released = true});
            break;
        }
        (void)stage.window.pages().takeRequest();
        (void)stage.controller.tick(stage.seconds, false);
    }
    stage.controller.flush();
    const Settings settings = stage.controller.settings();
    CHECK(settings.theme.empty() || stage.controller.active() != nullptr);
    CHECK(parseSettings(serializeSettings(settings)) == settings);
}

TEST(search_finds_options_colors_and_themes) {
    Stage stage;
    stage.window.pages().search(L"caret");
    stage.rest();
    CHECK(stage.find(L"Caret") != nullptr);
    CHECK(stage.find(L"Toolbar") == nullptr);
    stage.window.pages().search(L"dracula");
    stage.rest();
    CHECK(stage.find(L"Dracula") != nullptr);
    stage.controller.use("dracula");
    stage.window.pages().search(L"export the theme");
    CHECK(stage.click(L"Export\u2026"));
    CHECK(stage.window.pages().takeRequest()->kind == Request::Kind::ExportTheme);
    stage.controller.savePreset("Evening at home");
    stage.window.pages().search(L"evening");
    CHECK(stage.click(L"Preset Evening at home"));
    stage.window.pages().search(L"import a preset");
    CHECK(stage.click(L"Import\u2026"));
    CHECK(stage.window.pages().takeRequest()->kind == Request::Kind::ImportPreset);
    stage.window.pages().search(L"save the present look as a preset");
    CHECK(stage.click(L"Save\u2026"));
    stage.rest();
    CHECK(stage.window.pages().page() == Page::Presets && stage.window.ui().textEdit());
    stage.window.pages().show(Page::Themes);
    stage.window.pages().search(L"load settings");
    CHECK(stage.click(L"Load\u2026"));
    CHECK(stage.window.pages().takeRequest()->kind == Request::Kind::ImportSettings);
    // The name is asked for where it can be seen, even if the page was scrolled down.
    stage.window.pages().search(L"");
    stage.rest();
    stage.press(VK_END);
    stage.rest();
    CHECK(stage.find(L"Save as\u2026")->area.y < 0);
    stage.window.pages().search(L"save the theme");
    CHECK(stage.click(L"Save as\u2026"));
    stage.rest();
    CHECK(stage.window.pages().page() == Page::Themes && stage.window.ui().textEdit());
    CHECK(stage.find(L"Save") != nullptr && stage.find(L"Save")->area.y > 0);
    stage.window.pages().search(L"qqqq");
    stage.rest();
    CHECK(stage.find(L"Dracula") == nullptr);
}

} // namespace
} // namespace nppthemes
