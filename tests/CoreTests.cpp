#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <utility>

#include "Check.h"
#include "Silence.h"
#include "core/BuiltInThemes.h"
#include "core/CodeThemeImport.h"
#include "core/Files.h"
#include "core/NativeOption.h"
#include "core/Settings.h"
#include "core/StyleFile.h"
#include "core/StyleMap.h"
#include "core/ThemeLibrary.h"

namespace nppthemes {
namespace {

const std::string& styleModel() {
    static const std::string text = [] {
        // The tests may run on another machine than the one they were built on.
        wchar_t folder[1024]{};
        const bool given = ::GetEnvironmentVariableW(L"NPPTHEMES_FIXTURES", folder, 1024) > 0;
        const std::filesystem::path path = given ? folder : fromUtf8(NPPTHEMES_FIXTURES);
        return readFile(path / "stylers.model.xml").value_or("");
    }();
    return text;
}

[[nodiscard]] std::string styleFileFor(const Theme& theme, const TextOptions& text = {},
                                       const std::string& previous = {}, const std::string& base = {}) {
    const Palette palette = resolve(theme);
    StyleFileRequest request;
    request.theme = &theme;
    request.palette = &palette;
    request.text = text;
    request.modelXml = styleModel();
    request.previousXml = {previous};
    request.baseXml = base;
    return buildStyleFile(request);
}

[[nodiscard]] std::size_t count(std::string_view text, std::string_view part) {
    std::size_t found = 0;
    for (auto at = text.find(part); at != std::string_view::npos; at = text.find(part, at + part.size())) {
        ++found;
    }
    return found;
}

// ---- Colors

TEST(colors_are_read_and_written) {
    CHECK(parseColor("#1e2f3a") == rgb(0x1e2f3a));
    CHECK(parseColor("1E2F3A") == rgb(0x1e2f3a));
    CHECK(parseColor("#fff") == rgb(0xffffff));
    CHECK(parseColor("#00000080", rgb(0xffffff)) == rgb(0x7f7f7f));
    CHECK(!parseColor("#12345"));
    CHECK(!parseColor("#gggggg"));
    CHECK(!parseColor(""));
    CHECK(toHex(rgb(0x0a0b0c)) == "#0a0b0c");
    CHECK(toStyleHex(rgb(0x0a0b0c)) == "0A0B0C");
    CHECK(fromColorRef(toColorRef(rgb(0x123456))) == rgb(0x123456));
}

TEST(contrast_follows_wcag) {
    CHECK(std::fabs(contrast(rgb(0x000000), rgb(0xffffff)) - 21.0) < 0.01);
    CHECK(std::fabs(contrast(rgb(0x777777), rgb(0xffffff)) - 4.48) < 0.01);
    for (const std::uint32_t background : {0x000000u, 0x1e1e2eu, 0x404040u, 0xf5f5f5u, 0xffffffu}) {
        for (const std::uint32_t text : {0x102030u, 0x7f7f7fu, 0xffd000u}) {
            CHECK(contrast(ensureContrast(rgb(text), rgb(background), 4.5), rgb(background)) >= 4.49);
        }
    }
    // Nothing light reaches 4.5 on a medium gray. White comes closest.
    CHECK(contrast(ensureContrast(rgb(0xffd000), rgb(0x808080), 4.5), rgb(0x808080)) > 3.9);
}

TEST(color_spaces_survive_the_round_trip) {
    for (std::uint32_t value = 0; value <= 0xffffff; value += 0x0a1b2d) {
        const Color color = rgb(value);
        const Color back = fromOklch(toOklch(color));
        CHECK(std::abs(back.r - color.r) <= 1 && std::abs(back.g - color.g) <= 1 && std::abs(back.b - color.b) <= 1);
        const Color hsv = fromHsv(toHsv(color));
        CHECK(std::abs(hsv.r - color.r) <= 1 && std::abs(hsv.g - color.g) <= 1 && std::abs(hsv.b - color.b) <= 1);
    }
}

// ---- Themes

TEST(built_in_themes_are_complete) {
    std::set<std::string> ids;
    int light = 0;
    for (const auto text : builtInThemes()) {
        const Theme theme = parseTheme(text);
        CHECK(ids.insert(theme.id).second);
        CHECK(!theme.author.empty());
        CHECK(!theme.license.empty());
        CHECK(theme[Slot::Background] && isDark(*theme[Slot::Background]) == theme.dark);
        CHECK(checkContrast(resolve(theme)).empty());
        CHECK(parseTheme(serializeTheme(theme)).colors == theme.colors);
        CHECK(parseTheme(serializeTheme(theme)).syntax == theme.syntax);
        light += theme.dark ? 0 : 1;
    }
    CHECK(ids.size() >= 40);
    CHECK(light >= 10);
    CHECK(ids.contains("modern-dark") && ids.contains("modern-light")); // the program falls back to these
}

TEST(broken_themes_are_refused) {
    CHECK_THROWS(parseTheme(""));
    CHECK_THROWS(parseTheme("[]"));
    CHECK_THROWS(parseTheme(R"({"name": "x"})"));
    CHECK_THROWS(parseTheme(R"({"name": "x", "type": "blue", "colors": {}})"));
    CHECK_THROWS(parseTheme(R"({"name": "", "type": "dark", "colors": {}})"));
    CHECK_THROWS(parseTheme(R"({"name": "x", "type": "dark", "colors": {"background": "red"}})"));
    CHECK_THROWS(parseTheme(R"({"name": "x", "type": "dark", "colors": {"background": 5}})"));
    const Theme lenient = parseTheme(R"({"name": "Só", "type": "light", "colors": {"unknown": "#123456"}})");
    CHECK(!lenient.dark);
}

TEST(theme_ids_are_safe_file_names) {
    CHECK(makeThemeId("Ros\xC3\xA9 Pine Moon") == "rose-pine-moon");
    CHECK(makeThemeId("  ../..\\evil: name?  ") == "evil-name");
    CHECK(makeThemeId("\xE4\xBD\xA0") == "theme");
}

TEST(tuning_changes_only_what_it_should) {
    const Theme theme = parseTheme(builtInThemes().front());
    const Palette before = resolve(theme);
    const auto saturation = [](const Palette& palette) {
        double sum = 0;
        for (const auto& style : palette.syntax) {
            sum += toOklch(style.color).c;
        }
        return sum;
    };
    CHECK(saturation(resolve(tune(theme, {.saturation = -100}))) < 0.05);
    CHECK(saturation(resolve(tune(theme, {.saturation = 50}))) > saturation(before));
    const Palette stronger = resolve(tune(theme, {.contrast = 60}));
    CHECK(contrast(stronger[Slot::Foreground], stronger[Slot::Background]) >
          contrast(before[Slot::Foreground], before[Slot::Background]));
}

TEST(unreadable_themes_can_be_repaired) {
    Theme theme = parseTheme(builtInThemes().front());
    theme[Slot::Foreground] = *theme[Slot::Background];
    theme[Role::Keyword].color = *theme[Slot::Background];
    CHECK(!checkContrast(resolve(theme)).empty());
    CHECK(checkContrast(resolve(makeReadable(theme))).empty());
}

// ---- Style files

TEST(styles_get_sensible_roles) {
    CHECK(roleForStyle("cpp", "COMMENT LINE") == Role::Comment);
    CHECK(roleForStyle("cpp", "INSTRUCTION WORD") == Role::Keyword);
    CHECK(roleForStyle("python", "TRIPLE") != Role::Text);
    CHECK(roleForStyle("html", "TAG") == Role::Tag);
    CHECK(roleForStyle("json", "PROPERTY NAME") == Role::Property);
    CHECK(roleForStyle("a language of the future", "NUMBER") == Role::Number);
}

TEST(style_files_cover_every_style) {
    CHECK(!styleModel().empty());
    for (const auto text : builtInThemes()) {
        const Theme theme = parseTheme(text);
        const std::string file = styleFileFor(theme);
        CHECK(count(file, "<WordsStyle") == count(styleModel(), "<WordsStyle"));
        CHECK(count(file, "<WidgetStyle") == count(styleModel(), "<WidgetStyle"));
        CHECK(styleModelDate(file) == styleModelDate(styleModel()));
        const Theme back = importStyleFile(file, "Test");
        CHECK(back.dark == theme.dark);
        CHECK(back[Slot::Background] == theme[Slot::Background]);
        CHECK(back[Slot::Selection] == resolve(theme)[Slot::Selection]);
    }
}

TEST(style_files_keep_what_belongs_to_the_user) {
    const Theme theme = parseTheme(builtInThemes().front());
    std::string previous = styleFileFor(theme, {.fontFamily = "Cascadia Mono", .fontSize = 13});
    const auto extension = previous.find("ext=\"\"");
    previous.replace(extension, 6, "ext=\"mine\"");
    const auto style = previous.find("name=\"INSTRUCTION WORD\"");
    const auto end = previous.find("/>", style);
    previous.replace(end, 2, ">my own words</WordsStyle>");

    const std::string next = styleFileFor(theme, {}, previous);
    CHECK(next.find("fontName=\"Cascadia Mono\"") != std::string::npos);
    CHECK(next.find("fontSize=\"13\"") != std::string::npos);
    CHECK(next.find("ext=\"mine\"") != std::string::npos);
    CHECK(next.find("my own words") != std::string::npos);
    // A damaged previous file does no harm.
    CHECK(styleFileFor(theme, {}, "<NotepadPlus>") == styleFileFor(theme));
}

TEST(words_come_from_several_style_files_and_the_font_from_the_last) {
    const auto withWords = [](std::string xml, std::string_view style, const std::string& words) {
        const auto end = xml.find("/>", xml.find(style));
        return xml.replace(end, 2, ">" + words + "</WordsStyle>");
    };
    const Theme theme = parseTheme(builtInThemes().front());
    const Palette palette = resolve(theme);
    StyleFileRequest request;
    request.theme = &theme;
    request.palette = &palette;
    request.modelXml = styleModel();
    request.previousXml = {
        withWords(styleFileFor(theme, {.fontFamily = "Arial"}), "name=\"INSTRUCTION WORD\"", "of the theme"),
        withWords(styleFileFor(theme, {.fontFamily = "Consolas", .fontSize = 13}), "name=\"TYPE WORD\"",
                  "of the user")};
    const std::string next = buildStyleFile(request);
    CHECK(next.find(">of the theme</WordsStyle>") != std::string::npos);
    CHECK(next.find(">of the user</WordsStyle>") != std::string::npos);
    CHECK(next.find("Arial") == std::string::npos);
    // For the options that take away formatting, Notepad++ needs the same font a second time.
    CHECK(count(next, "fontName=\"Consolas\"") == 2 && count(next, "fontSize=\"13\"") == 2);
}

TEST(the_look_of_a_fresh_installation_can_be_told_apart) {
    const std::string& model = styleModel();
    CHECK(looksTheSame(model, model));
    const auto changed = [&model](std::string_view from, std::string_view to) {
        std::string xml = model;
        return xml.replace(xml.find(from), from.size(), to);
    };
    CHECK(!looksTheSame(changed("fgColor=\"804000\"", "fgColor=\"804001\""), model));
    CHECK(!looksTheSame(changed("fontName=\"Courier New\"", "fontName=\"Consolas\""), model));
    // Words, languages of the user and styles from a newer version are not a matter of looks.
    CHECK(looksTheSame(changed("ext=\"\"", "ext=\"mine\""), model));
    CHECK(looksTheSame(changed("<LexerType name=\"cpp\"", "<LexerType name=\"mine\""), model));
    CHECK_THROWS(looksTheSame("<NotepadPlus>", model));

    // Such a file can be made without touching the user's own one, and has their words.
    const std::string own = changed("fgColor=\"804000\"", "fgColor=\"804001\"");
    const std::array previous{std::string("damaged"), changed("ext=\"\"", "ext=\"mine\""), own};
    const std::string fresh = buildFreshStyleFile(model, previous);
    CHECK(looksTheSame(fresh, model) && !looksTheSame(fresh, own));
    CHECK(count(fresh, "ext=\"mine\"") == 1);
}

TEST(imported_style_files_keep_their_own_colors) {
    std::string xml = styleModel();
    const Theme imported = importStyleFile(xml, "Base");
    CHECK(imported.base == "Base");
    const std::string same = styleFileFor(imported, {}, {}, xml);
    const auto colorOfFirstWord = [](const std::string& text) {
        const auto style = text.find("name=\"INSTRUCTION WORD\"");
        const auto color = text.find("fgColor=\"", style) + 9;
        return text.substr(color, 6);
    };
    CHECK(colorOfFirstWord(same) == colorOfFirstWord(xml));
    Theme edited = imported;
    edited[Role::Keyword].color = rgb(0x123456);
    CHECK(colorOfFirstWord(styleFileFor(edited, {}, {}, xml)) == "123456");
    CHECK_THROWS(importStyleFile("no xml", "x"));
    CHECK_THROWS(importStyleFile("<NotepadPlus><LexerStyles/><GlobalStyles/></NotepadPlus>", "x"));
}

TEST(code_themes_can_be_imported) {
    const Theme theme = importCodeTheme(R"({
        // comments and trailing commas are common in these files
        "name": "Sea", "type": "dark",
        "colors": {"editor.background": "#101820", "editor.foreground": "#d0e0f0", "focusBorder": "#33aaff",},
        "tokenColors": [
            {"scope": ["comment", "punctuation.definition.comment"], "settings": {"foreground": "#607080", "fontStyle": "italic"}},
            {"scope": "keyword, storage.type", "settings": {"foreground": "#ff7088", "fontStyle": "bold"}},
        ],
    })",
                                        "fallback", [](const std::string&) { return std::nullopt; });
    CHECK(theme.name == "Sea");
    CHECK(theme.dark);
    CHECK(theme[Slot::Background] == rgb(0x101820));
    CHECK(theme[Role::Comment].color == rgb(0x607080) && theme[Role::Comment].italic);
    CHECK(theme[Role::Keyword].color == rgb(0xff7088) && theme[Role::Keyword].bold);
    CHECK_THROWS(importCodeTheme("{}", "x", [](const std::string&) { return std::nullopt; }));
}

// ---- Settings

TEST(settings_survive_the_round_trip) {
    Settings settings;
    settings.theme = "own-blue";
    settings.automation = {Automation::Mode::ByTime, "a", "b", "Work", "Night", 8 * 60 + 30, 21 * 60};
    settings.accent = {AccentChoice::Source::Own, rgb(0x123456)};
    settings.toolbarIcons = ToolbarIcons::Whole;
    settings.frame = {.titleBar = FrameOptions::TitleBar::Merged,
                      .border = FrameOptions::Border::Accent,
                      .corners = FrameOptions::Corners::Square,
                      .opacity = 85,
                      .menus = false,
                      .scrollBars = false,
                      .scrollMarks = false,
                      .rowHeight = 40,
                      .icon = false,
                      .titleText = FrameOptions::TitleText::FullPath};
    settings.text = {"Cascadia Mono", 12, TextOptions::Choice::On, TextOptions::Choice::Off};
    settings.lineSpacing = 4;
    settings.adaptOwnLanguages = false;
    settings.favorites = {"dracula", "nord"};
    settings.layouts = {{"Mine", {.rowHeight = 30}, {{"toolbar.visible", "0"}}}};
    settings.original = {{"mode", "2"}};
    settings.freshLook = true;
    settings.setAside = {{"option.tabs.compact", "0"}};
    settings.broughtBack = {{"mode", "1"}};
    settings.welcomed = true;
    Preset preset;
    static_cast<Appearance&>(preset) = settings;
    preset.name = "Work \u201Cquoted\u201D";
    preset.options = {{"toolbar.visible", "0"}};
    preset.dialogFont = "Verdana";
    settings.presets = {preset, {}};
    settings.presets[1].name = "Night";
    settings.preset = "Night";
    settings.before = preset;
    CHECK(parseSettings(serializeSettings(settings)) == settings);
    CHECK(parsePreset(serializePreset({preset, {}}))->preset == preset);
    CHECK(!parsePreset(serializeSettings(settings)) && !parsePreset("nonsense") && !parsePreset("[1]"));
    const Settings moved = parseBackup(serializeBackup({settings, {}, "Arial", {}}))->settings;
    CHECK(moved.favorites == settings.favorites && moved.original.empty() && !moved.freshLook &&
          moved.setAside.empty() && moved.broughtBack.empty());
    CHECK(moved.presets == settings.presets && moved.preset.empty() && !moved.before);
}

TEST(odd_settings_fall_back_to_defaults) {
    CHECK_THROWS(parseSettings("not json"));
    CHECK(parseSettings("{}") == Settings{});
    const Settings settings = parseSettings(R"({"theme": 5, "window": {"opacity": 3, "rowHeight": 9999,
        "titleBar": "sideways"}, "automation": {"dayStart": "99:99", "nightStart": "x"}, "favorites": [1, "a"],
        "layouts": [{"options": {}}, 7], "text": [], "before": "x",
        "presets": [{"name": "A", "theme": "nord"}, {"theme": "no name"}, {"name": "A"}, 7]})");
    CHECK(settings.theme.empty());
    CHECK(settings.frame.opacity == 40);
    CHECK(settings.frame.rowHeight == 56);
    CHECK(settings.frame.titleBar == FrameOptions{}.titleBar);
    CHECK(settings.automation.dayStart < 24 * 60);
    CHECK(settings.automation.nightStart == Automation{}.nightStart);
    CHECK(settings.favorites == std::vector<std::string>{"a"});
    CHECK(settings.layouts.empty());
    CHECK(settings.presets.size() == 1 && settings.presets[0].theme == "nord" && !settings.before);
}

TEST(day_and_night_are_told_apart) {
    Automation automation;
    automation.mode = Automation::Mode::FollowWindows;
    CHECK(automation.wantsDark(true, 12 * 60));
    CHECK(!automation.wantsDark(false, 0));
    automation.mode = Automation::Mode::ByTime; // 7:00 to 19:00
    CHECK(automation.wantsDark(false, 6 * 60 + 59));
    CHECK(!automation.wantsDark(true, 7 * 60));
    CHECK(!automation.wantsDark(true, 18 * 60 + 59));
    CHECK(automation.wantsDark(false, 19 * 60));
    automation.dayStart = 20 * 60; // for people who work at night
    automation.nightStart = 4 * 60;
    CHECK(!automation.wantsDark(true, 23 * 60));
    CHECK(!automation.wantsDark(true, 60));
    CHECK(automation.wantsDark(false, 12 * 60));
}

TEST(option_table_is_consistent) {
    std::set<std::string_view> ids;
    std::set<int> controls;
    for (const auto& option : nativeOptions()) {
        CHECK(ids.insert(option.id).second);
        CHECK(!option.label.empty());
        CHECK(findNativeOption(option.id) == &option);
        if (option.kind == NativeOption::Kind::Choice) {
            CHECK(option.choices.size() >= 2);
            CHECK(option.control == option.choices.front().control);
            for (const auto& choice : option.choices) {
                CHECK(controls.insert(choice.control).second);
            }
        } else {
            CHECK(controls.insert(option.control).second);
        }
        CHECK(option.kind != NativeOption::Kind::List || !option.choices.empty());
        CHECK(option.kind != NativeOption::Kind::Number || (option.minimum < option.maximum && option.step > 0));
    }
    CHECK(findNativeOption("nothing") == nullptr);
    CHECK(std::count_if(nativeOptions().begin(), nativeOptions().end(),
                        [](const auto& option) { return isHabit(option.id); }) == 5);
}

TEST(every_option_has_the_value_of_a_fresh_installation) {
    std::set<std::string> names{"dialogFont"};
    for (const auto& option : nativeOptions()) {
        for (const bool dark : {false, true}) {
            const std::string name = capturedName(option, dark);
            CHECK(namesOption(name) && freshOptions().contains(name));
            names.insert(name);
            if (option.kind != NativeOption::Kind::Text) {
                const int value = std::stoi(freshOptions().at(name));
                const int last = option.kind == NativeOption::Kind::Number ? option.maximum
                                 : option.kind == NativeOption::Kind::Toggle
                                     ? 1
                                     : static_cast<int>(option.choices.size()) - 1;
                CHECK(value >= option.minimum && value <= last);
            }
        }
    }
    CHECK(freshOptions().size() == names.size());
    CHECK(!namesOption("mode") && !namesOption("light.styles") && !namesOption("dark.colors"));
}

// ---- Library

TEST(own_themes_are_kept_as_files) {
    const testing::TemporaryFolder folder;
    std::string id;
    {
        ThemeLibrary library(builtInThemes(), folder.path());
        Theme theme = *library.find("dracula");
        id = library.save(theme);
        CHECK(id == "own-dracula");
        CHECK(library.find(id)->origin == Theme::Origin::User);
        CHECK(library.save(theme) == "own-dracula-2"); // the name is taken now
        Theme changed = *library.find(id);
        changed[Slot::Accent] = rgb(0x00ff00);
        CHECK(library.save(changed) == id);
        std::string renamed;
        CHECK(library.rename("own-dracula-2", "My Blue", renamed));
        CHECK(renamed == "own-my-blue");
        CHECK(!library.rename("dracula", "Not mine", renamed));
        CHECK(!library.remove("dracula"));
        CHECK(library.save(theme) == "own-dracula-2");
        CHECK(library.freeName("Dracula 2") == "Dracula 3" && library.freeName("Dracula 4") == "Dracula 4");
        theme.name = "Classic 1984";
        CHECK(!library.save(theme).empty() && library.freeName("Classic 1984") == "Classic 1984 2");
        theme.name = "Dracula";
        // A name that is too long for a theme file gets shorter, between two letters.
        for (int i = 0; i < 50; ++i) {
            theme.name += "\u00E4";
        }
        const Theme* saved = library.find(library.save(theme));
        CHECK(saved != nullptr && saved->name.size() == 75);
    }
    CHECK(writeFile(folder.path() / "broken.json", "{"));
    ThemeLibrary library(builtInThemes(), folder.path());
    CHECK(library.find(id) != nullptr && (*library.find(id))[Slot::Accent] == rgb(0x00ff00));
    CHECK(library.find("own-my-blue") != nullptr);
    CHECK(library.problems().size() == 1); // only the broken one
    CHECK(library.remove("own-my-blue"));
    CHECK(!std::filesystem::exists(folder.path() / "my-blue.json"));
    CHECK(library.themes().front().origin == Theme::Origin::User);
}

TEST(installed_notepad_themes_are_found) {
    const testing::TemporaryFolder folder;
    CHECK(writeFile(folder.path() / "Installed.xml", styleModel()));
    CHECK(writeFile(folder.path() / "NppThemes.xml", styleModel()));
    CHECK(writeFile(folder.path() / "Other.xml", "<html/>"));
    ThemeLibrary library(builtInThemes(), folder.path() / "own");
    CHECK(writeFile(folder.path() / "Default (as installed).xml", styleModel()));
    constexpr std::string_view own[] = {"NppThemes", "Default (as installed)"};
    library.addNotepadThemes({folder.path()}, own);
    CHECK(library.find("npp-installed") != nullptr);
    CHECK(std::count_if(library.themes().begin(), library.themes().end(),
                        [](const Theme& theme) { return theme.origin == Theme::Origin::NotepadPlusPlus; }) == 1);
    CHECK(library.find("npp-other") == nullptr);
    CHECK(library.baseStyleFile("Installed") == styleModel());
    CHECK(library.baseStyleFile("Missing").empty());
}

TEST(files_are_replaced_completely) {
    const testing::TemporaryFolder folder;
    const auto file = folder.path() / "deep" / "er" / "file.txt";
    CHECK(!readFile(file));
    CHECK(writeFile(file, "one"));
    CHECK(writeFile(file, "\xEF\xBB\xBFtwo"));
    CHECK(readFile(file) == "two");
    CHECK(fromUtf8(toUtf8(L"R\u00e9sum\u00e9 \u4f60")) == L"R\u00e9sum\u00e9 \u4f60");
}

} // namespace
} // namespace nppthemes

static int sounds = 0;

TEST(tests_are_silent_but_notice_a_sound) {
    ::MessageBeep(MB_OK);
    CHECK(sounds == 1);
    sounds = 0;
}

/// Runs all tests, those with a word in their name (`unit-tests slider`) or every fourth one (`unit-tests 1/4`), so
/// that four processes can share the work.
int main(int count, char** arguments) {
    using namespace nppthemes::testing;
    const Silence silence([](UINT) { ++sounds; });
    ::SetConsoleOutputCP(CP_UTF8);
    const std::string wanted = count > 1 ? arguments[1] : "";
    std::size_t part = 1;
    std::size_t parts = 1;
    const bool shared = ::sscanf_s(wanted.c_str(), "%zu/%zu", &part, &parts) == 2 && parts > 0;
    std::size_t index = 0;
    std::size_t done = 0;
    for (const auto& test : tests()) {
        const bool chosen =
            shared ? index % parts == part - 1 : std::string(test.name).find(wanted) != std::string::npos;
        ++index;
        if (!chosen) {
            continue;
        }
        ++done;
        const int before = failures;
        const auto started = std::chrono::steady_clock::now();
        try {
            test.run();
        } catch (const std::exception& error) {
            std::cout << test.name << " threw: " << error.what() << '\n';
            ++failures;
        }
        if (std::exchange(sounds, 0) != 0) {
            std::cout << test.name << " made Windows beep\n";
            ++failures;
        }
        const std::chrono::duration<double> time = std::chrono::steady_clock::now() - started;
        std::cout << (failures == before ? "ok      " : "FAILED  ") << test.name;
        if (time.count() > 1) {
            std::cout << " (" << static_cast<int>(time.count()) << " s)";
        }
        std::cout << '\n';
    }
    std::cout << done << " tests, " << failures << " failures\n";
    return failures == 0 && done > 0 ? 0 : 1;
}
