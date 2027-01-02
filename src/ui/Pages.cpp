#include "ui/Pages.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "core/Files.h"
#include "core/Name.h"

namespace nppthemes {
namespace {

using Texts = std::span<const std::wstring_view>;

constexpr float sidebarWidth = 216;
constexpr float pagePadding = 28;
constexpr float cardGap = 16;

enum Filter : int { all, dark, light, favorites, own, fromNotepad };

struct PageInfo {
    std::string_view key;
    std::wstring_view title;
    wchar_t symbol;
};
constexpr std::array<PageInfo, static_cast<std::size_t>(Page::Count)> pageInfo{{
    {"page.themes", L"Themes", symbol::gallery},
    {"page.presets", L"Presets", symbol::layers},
    {"page.colors", L"Colors", symbol::palette},
    {"page.editor", L"Text area", symbol::font},
    {"page.window", L"Window", symbol::window},
    {"page.toolbar", L"Toolbar and tabs", symbol::tabs},
    {"page.automatic", L"Automatic", symbol::clock},
    {"page.backup", L"Backup and about", symbol::info},
}};

[[nodiscard]] std::wstring shownName(const Theme& theme) {
    std::wstring name = fromUtf8(theme.name);
    if (theme.origin != Theme::Origin::NotepadPlusPlus) {
        return name;
    }
    // Notepad++ names its themes after their files, such as "Deep Black" or "DarkModeDefault".
    if (name == L"DarkModeDefault") {
        return L"Notepad++ dark";
    }
    if (name == L"stylers.model" || name == L"stylers") {
        return L"Notepad++ light";
    }
    return name;
}

[[nodiscard]] std::wstring originText(const Theme& theme) {
    switch (theme.origin) {
    case Theme::Origin::User:
        return L"Your own";
    case Theme::Origin::NotepadPlusPlus:
        return L"Installed with Notepad++";
    case Theme::Origin::BuiltIn:
        break;
    }
    return theme.author.empty() ? L"" : L"by " + fromUtf8(theme.author);
}

constexpr std::wstring_view freshName = L"Notepad++\u2019s own look";

/// What Notepad++ looks like right after the installation, for the picture on its card.
[[nodiscard]] const Palette& freshPalette() {
    static const Palette palette = [] {
        Theme theme;
        theme.dark = false;
        for (const auto& [slot, color] :
             {std::pair{Slot::Background, 0xFFFFFFu}, std::pair{Slot::Foreground, 0x000000u},
              std::pair{Slot::Accent, 0xFAAA3Cu}, std::pair{Slot::Window, 0xF0F0F0u}, std::pair{Slot::Bar, 0xF0F0F0u},
              std::pair{Slot::Input, 0xFFFFFFu}, std::pair{Slot::WindowText, 0x000000u},
              std::pair{Slot::Icons, 0x4A7EBBu}, std::pair{Slot::CurrentLine, 0xE8E8FFu},
              std::pair{Slot::Caret, 0x8000FFu}, std::pair{Slot::Gutter, 0xE4E4E4u},
              std::pair{Slot::LineNumber, 0x808080u}}) {
            theme[slot] = rgb(color);
        }
        for (const auto& [role, color] : {std::pair{Role::Comment, 0x008000u}, std::pair{Role::Keyword, 0x0000FFu},
                                          std::pair{Role::Type, 0x8000FFu}, std::pair{Role::Number, 0xFF8000u},
                                          std::pair{Role::String, 0x808080u}, std::pair{Role::Operator, 0x000080u},
                                          std::pair{Role::Function, 0x000000u}, std::pair{Role::Variable, 0x000000u},
                                          std::pair{Role::Property, 0x000000u}, std::pair{Role::Constant, 0x0000FFu}}) {
            theme[role].color = rgb(color);
        }
        return resolve(theme);
    }();
    return palette;
}

/// The cards of themes and presets: a picture with a name and a line about it.
struct CardFace {
    std::wstring_view name;
    std::wstring_view about;
    const Palette& palette;
    PreviewParts parts;
    bool active{};
    float reserved{}; // at the end of the two lines
};

[[nodiscard]] Rect pictureOn(const Rect& card) {
    return {card.x + 6, card.y + 6, card.w - 12, card.h - 52};
}

void drawCard(Ui& ui, const Rect& area, const CardFace& face, float hover) {
    auto& canvas = ui.canvas();
    const auto& colors = ui.colors();
    const Rect picture = pictureOn(area);
    canvas.fillRounded(area, 8, mix(colors.surface, colors.surfaceHover, hover));
    drawWindowPreview(canvas, picture, face.palette, face.parts);
    canvas.outline(area, 8, face.active ? colors.accent : mix(colors.border, colors.muted, hover),
                   face.active ? 2.0f : 1.0f);
    const Rect lines{area.x + 14, picture.bottom() + 6, area.w - 28 - face.reserved, 40};
    canvas.text(face.name, {lines.x, lines.y, lines.w, 20}, {.size = 13.5f, .weight = Weight::Semibold}, colors.text);
    canvas.text(face.about, {lines.x, lines.y + 19, lines.w, 16}, {.size = 11.5f}, colors.muted);
    if (face.active) {
        const Point center{picture.right() - 12, picture.y + 12};
        canvas.fillCircle(center, 10, colors.accent);
        canvas.icon(symbol::check, {center.x - 10, center.y - 10, 20, 20}, 11, colors.onAccent);
    }
}

/// The small buttons on a card.
void drawCardButton(Ui& ui, const Rect& area, wchar_t symbol, Color color, const Ui::Contact& state) {
    if (state.hover > 0) {
        ui.canvas().fillRounded(area, 5, mix(ui.colors().surfaceHover, ui.colors().text, 0.12), state.hover);
    }
    ui.canvas().icon(symbol, area, 14, color);
}

/// What a saved arrangement shows of the window.
[[nodiscard]] PreviewParts partsOf(const FrameOptions& frame, const std::map<std::string, std::string>& options) {
    const auto shows = [&options](const char* id, bool standard) {
        const auto found = options.find(id);
        return found == options.end() ? standard : found->second != "0";
    };
    return {.titleBar = frame.titleBar,
            .toolbar = shows("toolbar.visible", true),
            .tabs = shows("tabs.visible", true),
            .compactTabs = shows("tabs.compact", false),
            .statusBar = shows("window.statusBar", true)};
}

} // namespace

void Pages::draw(Ui& ui, Size size) {
    auto& canvas = ui.canvas();
    const auto& colors = ui.colors();
    canvas.fill({0, 0, size.w, size.h}, colors.background);
    const Rect side{0, 0, sidebarWidth, size.h};
    canvas.fill(side, colors.sidebar);
    canvas.fill({sidebarWidth - 1, 0, 1, size.h}, colors.border);
    sidebar(ui, side);

    Rect content{sidebarWidth, 0, size.w - sidebarWidth, size.h};
    const bool restart = controller_.backend().restartNeeded();
    if (restart) {
        const Rect bar{content.x, content.bottom() - 40, content.w, 40};
        content.h -= 40;
        canvas.fill(bar, mix(colors.background, colors.accent, 0.18));
        canvas.icon(symbol::info, {bar.x + 20, bar.y, 20, bar.h}, 14, colors.text);
        canvas.text(L"Some of your changes appear the next time Notepad++ starts.",
                    {bar.x + 50, bar.y, bar.w - 60, bar.h}, {.size = 13}, colors.text);
    }

    if (saving_ && (saving_->page != page_ || saving_->theme != controller_.settings().theme || !search_.empty())) {
        saving_.reset(); // the user has turned to something else
    }
    if (page_ != Page::Presets || !search_.empty()) {
        naming_.reset();
    }
    ui.setSearch(search_);
    const std::string scrollKey = "scroll." + std::to_string(search_.empty() ? static_cast<int>(page_) : 99);
    ui.beginScroll(ui.id(scrollKey), content, pagePadding);
    if (!search_.empty()) {
        results(ui);
    } else {
        switch (page_) {
        case Page::Themes:
            themesPage(ui);
            break;
        case Page::Presets:
            presetsPage(ui);
            break;
        case Page::Colors:
            colorsPage(ui);
            break;
        case Page::Editor:
            editorPage(ui);
            break;
        case Page::Window:
            windowPage(ui);
            break;
        case Page::Toolbar:
            toolbarPage(ui);
            break;
        case Page::Automatic:
            automaticPage(ui);
            break;
        case Page::Backup:
        case Page::Count:
            backupPage(ui);
            break;
        }
    }
    ui.endScroll();
    ui.setSearch({});
    themeMenu(ui);
    presetMenu(ui);

    if (auto complaint = ui.takeComplaint()) {
        controller_.say(std::move(*complaint), true);
    }
    if (auto message = controller_.takeMessage()) {
        alert_ = message->problem;
        message_ = std::move(message);
        messageSince_ = time_;
    }
    if (message_) {
        const double age = time_ - messageSince_;
        const double shown = message_->problem ? 8.0 : 4.0;
        if (age > shown) {
            message_.reset();
        } else {
            const TextLook look{.size = 13, .weight = Weight::Medium};
            const float width = std::min(canvas.measure(message_->text, look).w + 56, content.w - 40);
            const Rect toast{content.center().x - width / 2, content.bottom() - 60, width, 40};
            const auto alpha = static_cast<float>(std::clamp(std::min(age * 6, (shown - age) * 3), 0.0, 1.0));
            const Color fill = mix(colors.background, colors.text, 0.92);
            if (alpha >= 1) {
                canvas.shadow(toast, 20);
            }
            canvas.fillRounded(toast, 20, fill, alpha);
            canvas.icon(message_->problem ? symbol::warning : symbol::check, {toast.x + 14, toast.y, 20, toast.h}, 14,
                        message_->problem ? ensureContrast(colors.danger, fill, 4)
                                          : ensureContrast(colors.accent, fill, 4),
                        alpha);
            canvas.text(message_->text, {toast.x + 40, toast.y, toast.w - 52, toast.h}, look, colors.background, alpha);
            (void)ui.animate(ui.id("toast"), 1);
        }
    }
}

// ---- Sidebar -------------------------------------------------------------------------------------------------------

void Pages::sidebar(Ui& ui, const Rect& area) {
    auto& canvas = ui.canvas();
    const auto& colors = ui.colors();
    const Rect field{area.x + 14, area.y + 18, area.w - 28, 34};
    constexpr std::wstring_view searchName = L"Search everything";
    const float clear = search_.empty() ? 0.0f : 30.0f;
    if (ui.textField("search", field, searchName, searchName, search_, true, symbol::search, clear)) {
        // Results appear while typing.
    }
    if (clear > 0 &&
        ui.iconButton("search.clear", field.rightPart(clear).inset(2, 4), symbol::cancel, L"Clear the search")) {
        search_.clear();
        ui.focus(ui.id("search")); // typing starts a new search
    }
    float y = field.bottom() + 16;
    for (std::size_t i = 0; i < pageInfo.size(); ++i) {
        const auto& entry = pageInfo[i];
        const bool selected = search_.empty() && page_ == static_cast<Page>(i);
        if (ui.navigation(entry.key, {area.x + 10, y, area.w - 20, 38}, entry.title, entry.symbol, selected)) {
            page_ = static_cast<Page>(i);
            search_.clear();
            ui.cancelText();
        }
        y += 42;
    }

    // What is in use, always in view, with the quickest switches.
    const Rect box{area.x + 12, area.bottom() - 92, area.w - 24, 80};
    if (box.y < y) {
        return;
    }
    canvas.fillRounded(box, 8, mix(colors.sidebar, colors.text, 0.06));
    const Color ink = ensureContrast(colors.text, colors.sidebar, 7);
    canvas.text(lookInUse(), {box.x + 14, box.y + 10, box.w - 24, 20}, {.size = 13, .weight = Weight::Semibold}, ink);
    const bool dark = controller_.palette().dark;
    const Rect row{box.x + 8, box.y + 38, box.w - 16, 32};
    const float part = (row.w - 16) / 3;
    if (ui.iconButton("quick.previous", {row.x, row.y, part, row.h}, L'\uE76B', L"Previous theme")) {
        controller_.useNeighbor(-1);
    }
    if (ui.iconButton("quick.brightness", {row.x + part + 8, row.y, part, row.h}, dark ? symbol::sun : symbol::moon,
                      dark ? L"Switch to the light theme" : L"Switch to the dark theme")) {
        controller_.switchBrightness();
    }
    if (ui.iconButton("quick.next", {row.x + 2 * part + 16, row.y, part, row.h}, symbol::chevronRight, L"Next theme")) {
        controller_.useNeighbor(1);
    }
}

std::wstring Pages::lookInUse() const {
    if (const Theme* theme = controller_.active()) {
        return shownName(*theme);
    }
    return controller_.freshLookInUse() ? std::wstring(freshName) : L"No theme in use";
}

// ---- Themes --------------------------------------------------------------------------------------------------------

void Pages::themesPage(Ui& ui) {
    controller_.loadNotepadThemes();
    const Rect top = ui.column();
    ui.heading(L"Themes");
    constexpr float toolWidth = 104;
    const auto tool = [&top](int fromRight, float width) {
        return Rect{top.right() - width - static_cast<float>(fromRight) * (toolWidth + 8), top.y, width, 34};
    };
    if (ui.button("themes.random", tool(3, 124), L"Surprise me", ButtonLook::Normal, L'\uE8B1')) {
        controller_.useRandom();
    }
    saveButton(ui, tool(2, toolWidth));
    if (ui.button("themes.import", tool(1, toolWidth), L"Import\u2026", ButtonLook::Normal, symbol::import)) {
        request_ = Request{Request::Kind::ImportTheme, {}, {}};
    }
    exportButton(ui, tool(0, toolWidth));
    saveRow(ui);
    if (!controller_.settings().welcomed) {
        ui.paragraph(L"Pick a theme and the whole window follows at once, menus, tabs and dialogs included. The way "
                     L"back to your present look is on the page Backup and about.");
    }

    constexpr std::array<std::wstring_view, 6> filters{L"All",       L"Dark",   L"Light",
                                                       L"Favorites", L"My own", L"Notepad++"};
    const Rect row = ui.take(34, 16);
    ui.segments("themes.filter", row.leftPart(ui.segmentsWidth(filters)), filters, filter_);

    std::vector<const Theme*> shown;
    for (const auto& theme : controller_.library().themes()) {
        const bool fits = filter_ == Filter::all         ? theme.origin != Theme::Origin::NotepadPlusPlus
                          : filter_ == Filter::dark      ? theme.dark && theme.origin != Theme::Origin::NotepadPlusPlus
                          : filter_ == Filter::light     ? !theme.dark && theme.origin != Theme::Origin::NotepadPlusPlus
                          : filter_ == Filter::favorites ? controller_.isFavorite(theme.id)
                          : filter_ == Filter::own       ? theme.origin == Theme::Origin::User
                                                         : theme.origin == Theme::Origin::NotepadPlusPlus;
        if (fits) {
            shown.push_back(&theme);
        }
    }
    if (shown.empty()) {
        ui.space(24);
        ui.paragraph(filter_ == Filter::favorites
                         ? L"No favorites yet. Point at a theme and click its star."
                         : L"No themes of your own yet. Change a color on the Colors page, save the theme in use under "
                           L"a new name, or import one for Visual Studio Code or Notepad++.");
        return;
    }
    themeGrid(ui, shown, filter_ == Filter::all || filter_ == Filter::fromNotepad);
}

void Pages::saveButton(Ui& ui, const Rect& area) {
    if (ui.button("themes.save", area, L"Save as\u2026", ButtonLook::Normal, symbol::saveAs,
                  controller_.active() != nullptr)) {
        if (saving_) {
            saving_.reset();
        } else {
            startSaving();
        }
    }
}

void Pages::exportButton(Ui& ui, const Rect& area) {
    const Theme* theme = controller_.active();
    if (ui.button("themes.export", area, L"Export\u2026", ButtonLook::Normal, symbol::exportFile, theme != nullptr)) {
        request_ = Request{Request::Kind::ExportTheme, theme->id, {}};
    }
}

void Pages::startSaving() {
    const Theme* theme = controller_.active();
    if (theme == nullptr) {
        return;
    }
    const std::string name = toUtf8(shownName(*theme)) + (theme->origin == Theme::Origin::User ? "" : " (mine)");
    saving_ = Saving{page_, theme->id, fromUtf8(controller_.library().freeName(name))};
}

void Pages::saveRow(Ui& ui) {
    if (!saving_) {
        return;
    }
    const auto answer = ui.nameRow("themes.name", L"Save as a new theme", L"You find it under \u201CMy own\u201D",
                                   saving_->name, L"Save");
    if (answer == Ui::NameAnswer::Accepted && controller_.saveAs(toUtf8(saving_->name))) {
        saving_.reset();
        if (page_ == Page::Themes && (filter_ == Filter::favorites || filter_ == Filter::fromNotepad)) {
            filter_ = Filter::own; // it would not be on display otherwise
        }
    } else if (answer == Ui::NameAnswer::Canceled) {
        saving_.reset();
    }
}

/// The same as rows, for the search.
void Pages::themeFileRows(Ui& ui) {
    const Theme* theme = controller_.active();
    if (ui.buttonRow("find.save", L"Save the theme as your own", L"Under a name of your choice", L"Save as\u2026",
                     ButtonLook::Normal, theme != nullptr)) {
        page_ = Page::Themes;
        search_.clear();
        ui.cancelText();
        startSaving();
    }
    if (ui.buttonRow("find.export", L"Export the theme to a file", L"For another computer or someone else",
                     L"Export\u2026", ButtonLook::Normal, theme != nullptr)) {
        request_ = Request{Request::Kind::ExportTheme, theme->id, {}};
    }
    if (ui.buttonRow("find.import", L"Import a theme from a file", L"For Visual Studio Code, Notepad++ or this plugin",
                     L"Import\u2026")) {
        request_ = Request{Request::Kind::ImportTheme, {}, {}};
    }
}

void Pages::themeGrid(Ui& ui, const std::vector<const Theme*>& themes, bool withFreshLook) {
    const float width = ui.column().w;
    const int columns = std::max(2, static_cast<int>((width + cardGap) / (184 + cardGap)));
    const float cardWidth = (width - cardGap * static_cast<float>(columns - 1)) / static_cast<float>(columns);
    const float cardHeight = cardWidth * 0.56f + 52;
    const int count = static_cast<int>(themes.size()) + (withFreshLook ? 1 : 0);
    Rect row{};
    // Drawing may change the list of themes, so the pointers are not used after a click.
    const auto before = controller_.settings().theme;
    for (int i = 0; i < count; ++i) {
        if (i % columns == 0) {
            row = ui.take(cardHeight, cardGap);
        }
        const Rect card{row.x + static_cast<float>(i % columns) * (cardWidth + cardGap), row.y, cardWidth, cardHeight};
        if (withFreshLook && i == 0) {
            freshCard(ui, card);
        } else {
            themeCard(ui, card, *themes[static_cast<std::size_t>(i - (withFreshLook ? 1 : 0))]);
        }
        if (controller_.settings().theme != before) {
            (void)ui.animate(ui.id("refresh"), static_cast<float>(i));
        }
    }
}

void Pages::freshCard(Ui& ui, const Rect& area) {
    const bool active = controller_.freshLookInUse();
    const auto card = ui.contact("theme.fresh", area, WidgetRole::Card, std::wstring(freshName), active);
    if (ui.visible(area)) {
        drawCard(ui, area,
                 {.name = freshName,
                  .about = L"As freshly installed",
                  .palette = freshPalette(),
                  .parts = {.titleBar = FrameOptions::TitleBar::Windows, .toolbar = true},
                  .active = active},
                 card.hover);
    }
    if (card.clicked) { // also if it is in use already, because the user may have changed something since
        controller_.useFreshLook();
    }
}

void Pages::themeCard(Ui& ui, const Rect& area, const Theme& theme) {
    const std::string id = theme.id;
    const bool active = controller_.settings().theme == id;
    const bool favorite = controller_.isFavorite(id);
    const std::wstring name = shownName(theme);
    // The small buttons come first, so that a click on them is not a click on the card.
    const Rect moreArea{area.right() - 38, pictureOn(area).bottom() + 8, 30, 30};
    const Rect starArea{area.right() - 68, moreArea.y, 30, 30};
    const auto star = ui.contact("star." + id, starArea, WidgetRole::Toggle,
                                 (favorite ? L"Remove from favorites: " : L"Add to favorites: ") + name, favorite);
    const auto more = ui.contact("more." + id, moreArea, WidgetRole::Button, L"More for " + name);
    const auto card = ui.contact("theme." + id, area, WidgetRole::Card, name, active);

    if (ui.visible(area)) {
        const auto& colors = ui.colors();
        const bool pointed = card.hovered || star.hovered || more.hovered || star.focused || more.focused;
        const std::wstring about = originText(theme);
        drawCard(ui, area,
                 {.name = name,
                  .about = about,
                  .palette = controller_.paletteOf(theme),
                  .parts = {.titleBar = controller_.settings().frame.titleBar},
                  .active = active,
                  .reserved = pointed || favorite ? 58.0f : 28.0f},
                 card.hover);
        if (pointed || favorite) {
            drawCardButton(ui, starArea, favorite ? symbol::starFilled : symbol::star,
                           favorite ? colors.accent : colors.muted, star);
        }
        drawCardButton(ui, moreArea, symbol::more, pointed ? colors.muted : mix(colors.surface, colors.muted, 0.6),
                       more);
    }
    if (star.clicked) {
        controller_.toggleFavorite(id);
    } else if (more.clicked) {
        menuTheme_ = id;
        std::vector<std::wstring> entries{L"Use during the day", L"Use at night", L"Make my own copy", L"Export\u2026"};
        if (theme.origin == Theme::Origin::User) {
            entries.emplace_back(L"Delete");
        }
        ui.openMenu("theme.menu", {moreArea.right(), moreArea.bottom()}, std::move(entries));
    } else if (card.clicked) {
        controller_.use(id);
        if (!controller_.settings().welcomed) {
            controller_.change([](Settings& settings) { settings.welcomed = true; });
        }
    }
}

void Pages::themeMenu(Ui& ui) {
    const auto choice = ui.menuResult("theme.menu");
    if (!choice) {
        return;
    }
    const std::string id = menuTheme_;
    switch (*choice) {
    case 0:
    case 1:
        useAutomatically(*choice == 1, id, {});
        break;
    case 2:
        controller_.duplicate(id);
        page_ = Page::Colors;
        break;
    case 3:
        request_ = Request{Request::Kind::ExportTheme, id, {}};
        break;
    case 4:
        controller_.remove(id);
        break;
    default:
        break;
    }
}

/// Gives a theme or a preset its turn by day or at night.
void Pages::useAutomatically(bool dark, const std::string& theme, const std::string& preset) {
    controller_.change([&](Settings& settings) {
        auto& automation = settings.automation;
        if (preset.empty()) {
            (dark ? automation.darkTheme : automation.lightTheme) = theme;
        }
        (dark ? automation.darkPreset : automation.lightPreset) = preset;
    });
    controller_.say(controller_.settings().automation.mode == Automation::Mode::Off
                        ? L"Noted. Turn on switching on the Automatic page."
                        : L"Noted.");
}

// ---- Presets -------------------------------------------------------------------------------------------------------

std::wstring Pages::contentOf(const Preset& preset) const {
    if (preset.theme.empty()) {
        return preset.freshLook ? std::wstring(freshName) : L"Your colors from before the plugin";
    }
    const Theme* theme = controller_.library().find(preset.theme);
    std::wstring text = theme != nullptr ? shownName(*theme) : L"A theme that is gone";
    const std::wstring font = fromUtf8(preset.text.fontFamily);
    const std::wstring size = preset.text.fontSize == 0 ? L"" : std::to_wstring(preset.text.fontSize) + L" pt";
    if (!font.empty() || !size.empty()) {
        text += L" \u00B7 " + font + (font.empty() || size.empty() ? L"" : L", ") + size;
    }
    return text;
}

void Pages::presetsPage(Ui& ui) {
    controller_.loadThemesOfPresets();
    const Rect top = ui.column();
    ui.heading(L"Presets");
    if (ui.button("presets.save", {top.right() - 112 - 192, top.y, 192, 34}, L"Save the present look\u2026",
                  ButtonLook::Primary, symbol::saveAs)) {
        if (naming_) {
            naming_.reset();
        } else {
            startNaming({});
        }
    }
    if (ui.button("presets.import", {top.right() - 104, top.y, 104, 34}, L"Import\u2026", ButtonLook::Normal,
                  symbol::import)) {
        request_ = Request{Request::Kind::ImportPreset, {}, {}};
    }
    presetNameRow(ui);

    const auto presets = controller_.settings().presets; // a click may change the list
    const Preset present = controller_.present();
    if (presets.empty()) {
        ui.paragraph(L"A preset keeps a whole look under one name: theme, accent color, window, toolbar, tabs, margins "
                     L"and fonts. Save one for work and one for the night, and change between them with one click.");
    } else {
        const std::string last = controller_.settings().preset;
        if (const Preset* preset = controller_.findPreset(last); preset != nullptr && !sameLook(*preset, present)) {
            if (ui.buttonRow("presets.update", L"You have changed \u201C" + fromUtf8(last) + L"\u201D",
                             L"Save the changes in it, or click its card to go back", L"Save the changes")) {
                controller_.savePreset(last);
            }
            ui.space(8);
        }
        presetGrid(ui, presets, present);
    }
    lookBeforeRow(ui, present);
    if (!presets.empty()) {
        ui.space(12);
        ui.paragraph(L"Presets are in the Plugins menu too. For keys, go to Settings > Shortcut Mapper > Plugin "
                     L"commands: \u201CPreset 1\u201D to \u201CPreset 9\u201D are the first ones here, in this order.");
    }
}

void Pages::startNaming(const std::string& preset) {
    page_ = Page::Presets;
    search_.clear();
    std::wstring name = fromUtf8(preset);
    if (preset.empty()) {
        const Theme* theme = controller_.active();
        name = fromUtf8(controller_.freePresetName(theme != nullptr ? toUtf8(shownName(*theme)) : "My look"));
    }
    naming_ = Naming{preset, std::move(name)};
}

void Pages::presetNameRow(Ui& ui) {
    if (!naming_) {
        return;
    }
    const std::string preset = naming_->preset;
    const auto answer = preset.empty() ? ui.nameRow("presets.name", L"Save the present look",
                                                    L"For example Work or Night", naming_->name, L"Save")
                                       : ui.nameRow("presets.rename", L"Rename \u201C" + fromUtf8(preset) + L"\u201D",
                                                    L"The preset itself stays as it is", naming_->name, L"Rename");
    if (answer == Ui::NameAnswer::Accepted) {
        const std::string name = toUtf8(naming_->name);
        if (preset.empty()) {
            controller_.savePreset(name);
        } else if (!controller_.renamePreset(preset, name)) {
            return; // the name is taken
        }
        naming_.reset();
    } else if (answer == Ui::NameAnswer::Canceled) {
        naming_.reset();
    }
}

void Pages::presetGrid(Ui& ui, const std::vector<Preset>& presets, const Preset& present) {
    const float width = ui.column().w;
    const int columns = std::max(2, static_cast<int>((width + cardGap) / (216 + cardGap)));
    const float cardWidth = (width - cardGap * static_cast<float>(columns - 1)) / static_cast<float>(columns);
    Rect row{};
    for (int i = 0; i < static_cast<int>(presets.size()); ++i) {
        if (i % columns == 0) {
            row = ui.take(cardWidth * 0.56f + 52, cardGap);
        }
        const Preset& preset = presets[static_cast<std::size_t>(i)];
        presetCard(ui, {row.x + static_cast<float>(i % columns) * (cardWidth + cardGap), row.y, cardWidth, row.h},
                   preset, sameLook(preset, present));
    }
}

void Pages::presetCard(Ui& ui, const Rect& area, const Preset& preset, bool shown) {
    const std::wstring name = fromUtf8(preset.name);
    const Rect moreArea{area.right() - 38, pictureOn(area).bottom() + 8, 30, 30};
    const auto more = ui.contact("more.preset." + preset.name, moreArea, WidgetRole::Button, L"More for " + name);
    const auto card = ui.contact("preset." + preset.name, area, WidgetRole::Card, L"Preset " + name, shown);
    if (ui.visible(area)) {
        const auto& colors = ui.colors();
        const std::wstring about = contentOf(preset);
        const bool own = preset.theme.empty(); // then the plugin does not touch the frame
        const Palette palette = controller_.paletteOf(preset);
        drawCard(ui, area,
                 {.name = name,
                  .about = about,
                  .palette = own && !palette.dark ? freshPalette() : palette,
                  .parts = partsOf(own ? FrameOptions{.titleBar = FrameOptions::TitleBar::Windows} : preset.frame,
                                   preset.options),
                  .active = shown,
                  .reserved = 28},
                 card.hover);
        const bool pointed = card.hovered || more.hovered || more.focused;
        drawCardButton(ui, moreArea, symbol::more, pointed ? colors.muted : mix(colors.surface, colors.muted, 0.6),
                       more);
    }
    if (more.clicked) {
        menuPreset_ = preset.name;
        ui.openMenu("preset.menu", {moreArea.right(), moreArea.bottom()},
                    {L"Save the present look in it", L"Rename\u2026", L"Move to the front", L"Use during the day",
                     L"Use at night", L"Export\u2026", L"Delete"});
    } else if (card.clicked) {
        controller_.usePreset(preset.name);
    }
}

void Pages::presetMenu(Ui& ui) {
    const auto choice = ui.menuResult("preset.menu");
    if (!choice) {
        return;
    }
    const std::string name = menuPreset_;
    switch (*choice) {
    case 0:
        controller_.savePreset(name);
        break;
    case 1:
        startNaming(name);
        break;
    case 2:
        controller_.movePresetToFront(name);
        break;
    case 3:
    case 4:
        useAutomatically(*choice == 4, {}, name);
        break;
    case 5:
        request_ = Request{Request::Kind::ExportPreset, name, {}};
        break;
    case 6:
        controller_.removePreset(name);
        break;
    default:
        break;
    }
}

void Pages::lookBeforeRow(Ui& ui, const Preset& present) {
    const auto& before = controller_.settings().before;
    if (before && !sameLook(*before, present) &&
        ui.buttonRow("presets.before", L"The look from before the last preset", contentOf(*before), L"Bring it back")) {
        controller_.useLookBefore();
    }
}

/// The same as rows, for the search.
void Pages::presetFileRows(Ui& ui, const Preset& present) {
    if (ui.buttonRow("find.preset", L"Save the present look as a preset",
                     L"Theme, colors, window, toolbar, tabs and fonts under one name", L"Save\u2026")) {
        ui.cancelText();
        startNaming({});
    }
    if (ui.buttonRow("find.preset.import", L"Import a preset from a file", L"From another computer or someone else",
                     L"Import\u2026")) {
        request_ = Request{Request::Kind::ImportPreset, {}, {}};
    }
    lookBeforeRow(ui, present);
}

// ---- Colors --------------------------------------------------------------------------------------------------------

std::vector<Color> Pages::suggestions() const {
    const Palette& palette = controller_.palette();
    std::vector<Color> colors;
    const auto add = [&colors](Color color) {
        const bool known = std::any_of(colors.begin(), colors.end(), [color](Color other) {
            return std::abs(color.r - other.r) + std::abs(color.g - other.g) + std::abs(color.b - other.b) < 12;
        });
        if (!known && colors.size() < 20) {
            colors.push_back(color);
        }
    };
    for (const Slot slot : {Slot::Accent, Slot::Background, Slot::Window, Slot::Foreground}) {
        add(palette[slot]);
    }
    for (const auto& style : palette.syntax) {
        add(style.color);
    }
    return colors;
}

void Pages::colorsPage(Ui& ui) {
    const Rect top = ui.column();
    ui.heading(L"Colors");
    const Rect tools{top.x, top.y, top.w, 34};
    if (ui.button("colors.redo", tools.rightPart(84), L"Redo", ButtonLook::Quiet, 0, controller_.canRedo())) {
        controller_.redo();
    }
    if (ui.button("colors.undo", {tools.right() - 84 - 4 - 92, tools.y, 92, tools.h}, L"Undo", ButtonLook::Quiet,
                  symbol::undo, controller_.canUndo())) {
        controller_.undo();
    }
    colorHeader(ui);
    saveRow(ui);

    const Palette& palette = controller_.palette();
    if (const auto issues = checkContrast(palette); !issues.empty()) {
        std::wstring names;
        for (std::size_t i = 0; i < issues.size() && i < 4; ++i) {
            names += (i == 0 ? L"" : L", ") + std::wstring(issues[i].label);
        }
        if (issues.size() > 4) {
            names += L" and " + std::to_wstring(issues.size() - 4) + L" more";
        }
        const std::wstring title = issues.size() == 1 ? L"One color is hard to read"
                                                      : std::to_wstring(issues.size()) + L" colors are hard to read";
        if (ui.buttonRow("colors.readable", title, names, L"Make them readable")) {
            controller_.edit("readable", [](Theme& theme) { theme = makeReadable(theme); });
        }
        ui.space(8);
    }

    constexpr std::array<std::wstring_view, 3> sources{L"From the theme", L"From Windows", L"My own"};
    auto accent = static_cast<int>(controller_.settings().accent.source);
    if (ui.segmentRow("accent.source", L"Accent color", L"For all themes: caret, active tab and highlights", sources,
                      accent)) {
        controller_.change(
            [accent](Settings& settings) { settings.accent.source = static_cast<AccentChoice::Source>(accent); });
    }
    if (controller_.settings().accent.source == AccentChoice::Source::Own) {
        Color own = controller_.settings().accent.own;
        const Rect row = ui.take(44, 8);
        if (ui.colorCell("accent.own", row.leftPart(320), L"My accent color", L"", own, suggestions())) {
            controller_.change([own](Settings& settings) { settings.accent.own = own; });
        }
    }

    colorGroup(ui, ColorGroup::Main, L"Main colors");
    syntaxGroup(ui);
    colorGroup(ui, ColorGroup::Window, L"Window");
    colorGroup(ui, ColorGroup::Editor, L"Text area");
    colorGroup(ui, ColorGroup::Marks, L"Marks and tabs");
}

void Pages::colorHeader(Ui& ui) {
    auto& canvas = ui.canvas();
    const auto& colors = ui.colors();
    const Theme* theme = controller_.active();
    const bool own = theme != nullptr && theme->origin == Theme::Origin::User;
    const Rect area = ui.take(296, 16);
    const float left = std::max(320.0f, area.w * 0.56f);
    const Rect picture = area.leftPart(left);
    drawCodePreview(canvas, {picture.x, picture.y, picture.w, picture.h - 40}, controller_.palette(),
                    static_cast<Sample>(sample_), fromUtf8(controller_.settings().text.fontFamily));
    canvas.outline({picture.x, picture.y, picture.w, picture.h - 40}, 8, colors.border);
    constexpr std::array<std::wstring_view, 4> samples{L"C++", L"Python", L"HTML", L"JSON"};
    const Rect choice{picture.x, picture.bottom() - 32, std::min(picture.w, ui.segmentsWidth(samples)), 32};
    ui.segments("colors.sample", choice, samples, sample_);

    const Rect side{picture.right() + 20, area.y, area.right() - picture.right() - 20, area.h};
    float y = side.y;
    if (own) {
        std::wstring name = fromUtf8(theme->name);
        if (ui.textField("colors.name", {side.x, y, side.w, 34}, L"Name of the theme", L"Name", name, false)) {
            if (name.empty()) {
                controller_.say(L"A theme needs a name.", true);
            } else {
                controller_.rename(toUtf8(name));
            }
        }
        y += 40;
        canvas.text(L"Your own theme. Changes are saved as you make them.", {side.x, y, side.w, 34},
                    {.size = 12, .wrap = true}, colors.muted);
        y += 38;
    } else {
        canvas.text(lookInUse(), {side.x, y, side.w, 26}, {.size = 17, .weight = Weight::Semibold}, colors.text);
        y += 28;
        std::wstring about = theme != nullptr ? originText(*theme) : L"";
        about += about.empty() ? L"" : L". ";
        about += theme != nullptr ? L"The first change makes your own copy, the original stays as it is."
                                  : L"The first change makes a theme of your own.";
        canvas.text(about, {side.x, y, side.w, 52}, {.size = 12, .wrap = true}, colors.muted);
        y += 52;
    }

    Tuning tuning = controller_.tuning();
    bool changed = false;
    const Rect before = ui.column();
    const auto slider = [&](std::string_view key, std::wstring_view label, int& value) {
        // Smaller than the sliders in rows: label, track and value on one line.
        const Rect row{side.x, y, side.w, 34};
        changed = ui.miniSlider(key, row, label, value, -100, 100) || changed;
        y += 36;
    };
    slider("tune.contrast", L"Contrast", tuning.contrast);
    slider("tune.saturation", L"Colorfulness", tuning.saturation);
    slider("tune.brightness", L"Brightness", tuning.brightness);
    slider("tune.warmth", L"Warmth", tuning.warmth);
    const float half = std::min(160.0f, (side.w - 8) / 2);
    saveButton(ui, {side.x, choice.y, half, choice.h});
    exportButton(ui, {side.x + half + 8, choice.y, half, choice.h});
    ui.setColumn(before);
    if (changed) {
        controller_.setTuning(tuning);
    }
}

void Pages::colorGroup(Ui& ui, ColorGroup group, std::wstring_view title) {
    std::vector<Slot> slots;
    for (std::size_t i = 0; i < slotCount; ++i) {
        const auto slot = static_cast<Slot>(i);
        const auto& entry = info(slot);
        if (entry.group == group && ui.matches(entry.label, entry.hint)) {
            slots.push_back(slot);
        }
    }
    if (slots.empty()) {
        return;
    }
    ui.title(title);
    const int columns = ui.column().w > 760 ? 3 : 2;
    const float width = (ui.column().w - 8 * static_cast<float>(columns - 1)) / static_cast<float>(columns);
    const auto offered = suggestions();
    Rect row{};
    for (std::size_t i = 0; i < slots.size(); ++i) {
        const int column = static_cast<int>(i) % columns;
        if (column == 0) {
            row = ui.take(48, 8);
        }
        const Slot slot = slots[i];
        const auto& entry = info(slot);
        const Rect cell{row.x + static_cast<float>(column) * (width + 8), row.y, width, row.h};
        const std::string key = "color." + std::string(entry.id);
        const Theme* theme = controller_.active(); // the first change may have replaced it
        const bool own = theme != nullptr && theme->origin == Theme::Origin::User && (*theme)[slot].has_value() &&
                         slot != Slot::Background && slot != Slot::Foreground;
        Ui::Contact reset{};
        if (own) {
            reset = ui.cellReset(key + ".reset", cell, L"Choose automatically: " + std::wstring(entry.label));
        }
        Color color = controller_.palette()[slot];
        if (ui.colorCell(key, cell, entry.label, entry.hint, color, offered)) {
            controller_.edit(key, [slot, color](Theme& edited) { edited[slot] = color; });
        }
        if (own) {
            ui.drawCellReset(cell, reset);
        }
        if (reset.clicked) {
            controller_.edit(key + ".reset", [slot](Theme& edited) { edited[slot].reset(); });
        }
    }
}

void Pages::syntaxGroup(Ui& ui) {
    std::vector<Role> roles;
    for (std::size_t i = 0; i < roleCount; ++i) {
        const auto role = static_cast<Role>(i);
        if (ui.matches(info(role).label, info(role).hint)) {
            roles.push_back(role);
        }
    }
    if (roles.empty()) {
        return;
    }
    ui.title(L"Code");
    const int columns = 2;
    const float width = (ui.column().w - 8) / 2;
    const auto offered = suggestions();
    Rect row{};
    for (std::size_t i = 0; i < roles.size(); ++i) {
        const int column = static_cast<int>(i) % columns;
        if (column == 0) {
            row = ui.take(48, 8);
        }
        const Role role = roles[i];
        const auto& entry = info(role);
        const Rect cell{row.x + static_cast<float>(column) * (width + 8), row.y, width, row.h};
        const std::string key = "syntax." + std::string(entry.id);
        const auto style = controller_.palette()[role];
        Color color = style.color;
        if (ui.colorCell(key, cell.leftPart(width - 100), entry.label, entry.hint, color, offered)) {
            controller_.edit(key, [role, color](Theme& edited) { edited[role].color = color; });
        }
        const std::array<std::tuple<const char*, const wchar_t*, bool, bool TextStyle::*, TextLook>, 3> flags{{
            {".bold", L"B", style.bold, &TextStyle::bold, {.size = 13, .weight = Weight::Bold, .align = Align::Center}},
            {".italic", L"I", style.italic, &TextStyle::italic, {.size = 13, .align = Align::Center, .italic = true}},
            {".underline",
             L"U",
             style.underline,
             &TextStyle::underline,
             {.size = 13, .align = Align::Center, .underline = true}},
        }};
        float x = cell.right() - 94;
        for (const auto& [suffix, letter, on, member, look] : flags) {
            const Rect place{x, cell.center().y - 15, 30, 30};
            x += 32;
            constexpr std::array<std::wstring_view, 3> words{L"Bold", L"Italic", L"Underlined"};
            const std::wstring name = std::wstring(entry.label) + L": " +
                                      std::wstring(words[letter[0] == L'B'   ? 0u
                                                         : letter[0] == L'I' ? 1u
                                                                             : 2u]);
            if (ui.letterToggle(key + suffix, place, letter, look, name, on)) {
                const auto flag = member;
                const bool wanted = !on;
                controller_.edit(key + suffix, [role, flag, wanted](Theme& edited) { edited[role].*flag = wanted; });
            }
        }
    }
}

// ---- Options of Notepad++ ------------------------------------------------------------------------------------------

void Pages::nativeRow(Ui& ui, const NativeOption& option) {
    auto& backend = controller_.backend();
    const std::string key(option.id);
    std::wstring hint(option.hint);
    if (option.needsRestart) {
        hint += hint.empty() ? L"After a restart" : L" (after a restart)";
    }
    if (option.kind == NativeOption::Kind::Text) {
        auto text = backend.optionText(option);
        if (text && ui.textRow(key, option.label, hint, *text)) {
            if (text->find_first_not_of(L"0123456789 ") == std::wstring::npos) {
                controller_.setOptionText(option, *text);
            } else {
                controller_.say(L"Only numbers are possible here.", true);
            }
        }
        return;
    }
    const auto value = backend.option(option);
    if (!value) {
        return; // this version of Notepad++ does not have it
    }
    int wanted = *value;
    bool changed = false;
    switch (option.kind) {
    case NativeOption::Kind::Toggle: {
        bool on = wanted != 0;
        changed = ui.toggleRow(key, option.label, hint, on);
        wanted = on ? 1 : 0;
        break;
    }
    case NativeOption::Kind::Choice:
        if (option.choices.size() <= 3) {
            std::vector<std::wstring_view> texts;
            for (const auto& choice : option.choices) {
                texts.push_back(choice.label);
            }
            changed = ui.segmentRow(key, option.label, hint, texts, wanted);
            break;
        }
        [[fallthrough]];
    case NativeOption::Kind::List: {
        std::vector<std::wstring> texts;
        for (const auto& choice : option.choices) {
            texts.emplace_back(choice.label);
        }
        changed = ui.listRow(key, option.label, hint, texts, wanted);
        break;
    }
    case NativeOption::Kind::Number:
        changed =
            ui.sliderRow(key, option.label, hint, wanted, option.minimum, option.maximum, option.step, option.unit);
        break;
    case NativeOption::Kind::Text:
        break;
    }
    if (changed) {
        controller_.setOption(option, wanted);
    }
}

void Pages::nativeRow(Ui& ui, std::string_view id) {
    if (const auto* option = findNativeOption(id)) {
        nativeRow(ui, *option);
    }
}

void Pages::nativeRows(Ui& ui, NativeOption::Group group) {
    for (const auto& option : nativeOptions()) {
        if (option.group == group) {
            nativeRow(ui, option);
        }
    }
}

// ---- Text area -----------------------------------------------------------------------------------------------------

const std::vector<std::wstring>& Pages::fonts() {
    if (fonts_.empty()) {
        fonts_ = Canvas::fontFamilies();
        fonts_.insert(fonts_.begin(), L"As set in Notepad++");
    }
    return fonts_;
}

void Pages::fontRows(Ui& ui) {
    const auto& text = controller_.settings().text;
    const auto& families = fonts();
    const auto found = std::find(families.begin(), families.end(), fromUtf8(text.fontFamily));
    int index = text.fontFamily.empty() || found == families.end() ? 0 : static_cast<int>(found - families.begin());
    if (ui.listRow("font.family", L"Font", L"Fixed-width fonts come first", families, index, true)) {
        const std::string family = index == 0 ? "" : toUtf8(families[static_cast<std::size_t>(index)]);
        controller_.change([&family](Settings& settings) { settings.text.fontFamily = family; });
    }
    static const std::vector<std::wstring> sizes = [] {
        std::vector<std::wstring> list{L"As set in Notepad++"};
        for (int size = 6; size <= 32; ++size) {
            list.push_back(std::to_wstring(size) + L" pt");
        }
        return list;
    }();
    int size = text.fontSize == 0 ? 0 : std::clamp(text.fontSize - 5, 1, static_cast<int>(sizes.size()) - 1);
    if (ui.listRow("font.size", L"Size", L"Zooming with Ctrl and the mouse wheel comes on top", sizes, size)) {
        controller_.change([size](Settings& settings) { settings.text.fontSize = size == 0 ? 0 : size + 5; });
    }
    int spacing = controller_.settings().lineSpacing;
    if (ui.sliderRow("font.spacing", L"Extra space between lines", L"", spacing, 0, 20, 1, L"px")) {
        controller_.change([spacing](Settings& settings) { settings.lineSpacing = spacing; });
    }
    constexpr std::array<std::wstring_view, 3> choices{L"As in the theme", L"Always", L"Never"};
    auto bold = static_cast<int>(text.boldKeywords);
    if (ui.segmentRow("font.bold", L"Bold keywords", L"", choices, bold)) {
        controller_.change(
            [bold](Settings& settings) { settings.text.boldKeywords = static_cast<TextOptions::Choice>(bold); });
    }
    auto italic = static_cast<int>(text.italicComments);
    if (ui.segmentRow("font.italic", L"Italic comments", L"", choices, italic)) {
        controller_.change(
            [italic](Settings& settings) { settings.text.italicComments = static_cast<TextOptions::Choice>(italic); });
    }
    bool adapt = controller_.settings().adaptOwnLanguages;
    if (ui.toggleRow("font.adapt", L"Fit the colors of your own languages",
                     L"User-defined languages have fixed colors that often clash with a theme", adapt)) {
        controller_.change([adapt](Settings& settings) { settings.adaptOwnLanguages = adapt; });
    }
}

void Pages::editorPage(Ui& ui) {
    ui.heading(L"Text area");
    ui.section(L"Font");
    fontRows(ui);
    ui.section(L"Caret and current line");
    nativeRows(ui, NativeOption::Group::Caret);
    nativeRows(ui, NativeOption::Group::CurrentLine);
    ui.section(L"Margins");
    nativeRows(ui, NativeOption::Group::Margins);
    ui.section(L"Marks");
    nativeRows(ui, NativeOption::Group::Marks);
    ui.section(L"Text");
    nativeRows(ui, NativeOption::Group::Text);
    overrideRows(ui);
}

/// Without a theme, these would bring up colors that the plugin knows nothing about.
void Pages::overrideRows(Ui& ui) {
    if (controller_.active() != nullptr) {
        ui.section(L"Less formatting");
        nativeRows(ui, NativeOption::Group::Overrides);
    }
}

// ---- Window --------------------------------------------------------------------------------------------------------

void Pages::layoutCards(Ui& ui) {
    std::vector<const Layout*> layouts;
    for (const auto& layout : Controller::builtInLayouts()) {
        layouts.push_back(&layout);
    }
    const std::size_t builtIn = layouts.size();
    const auto own = controller_.settings().layouts;
    for (const auto& layout : own) {
        layouts.push_back(&layout);
    }
    const auto count = static_cast<int>(layouts.size());
    const int columns = std::clamp(static_cast<int>((ui.column().w + 12) / 160), 3, 5);
    const float width = (ui.column().w - 12 * static_cast<float>(columns - 1)) / static_cast<float>(columns);
    Rect row{};
    for (int i = 0; i < count; ++i) {
        if (i % columns == 0) {
            row = ui.take(width * 0.56f + 36, 12);
        }
        const Layout& layout = *layouts[static_cast<std::size_t>(i)];
        const Rect card{row.x + static_cast<float>(i % columns) * (width + 12), row.y, width, row.h};
        const bool mine = static_cast<std::size_t>(i) >= builtIn;
        const std::string key = (mine ? "layout.own." : "layout.") + layout.name;
        const std::wstring name = fromUtf8(layout.name);
        Ui::Contact remove{};
        const Rect removeArea{card.right() - 32, card.bottom() - 32, 28, 28};
        if (mine) {
            remove = ui.contact("layout.remove." + layout.name, removeArea, WidgetRole::Button,
                                L"Delete the layout " + name);
        }
        const auto state = ui.contact(key, card, WidgetRole::Card, L"Layout " + name);
        if (ui.visible(card)) {
            auto& canvas = ui.canvas();
            const auto& colors = ui.colors();
            canvas.fillRounded(card, 8, mix(colors.surface, colors.surfaceHover, state.hover));
            const Rect picture{card.x + 6, card.y + 6, card.w - 12, card.h - 36};
            drawWindowPreview(canvas, picture, controller_.palette(), partsOf(layout.frame, layout.options));
            canvas.outline(picture, 6, colors.border);
            canvas.outline(card, 8, mix(colors.border, colors.muted, state.hover));
            canvas.text(name, {card.x + 12, picture.bottom(), card.w - (mine ? 48 : 24), 30},
                        {.size = 13, .weight = Weight::Medium}, colors.text);
            if (mine) {
                canvas.icon(symbol::trash, removeArea, 13, remove.hovered ? colors.danger : colors.muted);
            }
        }
        if (remove.clicked) {
            controller_.removeLayout(layout.name);
        } else if (state.clicked) {
            controller_.useLayout(layout);
        }
    }
}

void Pages::frameRows(Ui& ui) {
    const FrameOptions frame = controller_.settings().frame;
    const auto set = [this](const auto& change) {
        controller_.change([&change](Settings& settings) { change(settings.frame); });
    };
    constexpr std::array<std::wstring_view, 3> bars{L"Windows", L"In theme colors", L"Merged with the menu"};
    auto bar = static_cast<int>(frame.titleBar);
    if (ui.segmentRow("frame.titleBar", L"Title bar", L"Merged puts title, menu and window buttons into one row", bars,
                      bar)) {
        set([bar](FrameOptions& options) { options.titleBar = static_cast<FrameOptions::TitleBar>(bar); });
    }
    if (frame.titleBar == FrameOptions::TitleBar::Merged || ui.searching()) {
        int height = frame.rowHeight;
        if (ui.sliderRow("frame.rowHeight", L"Height of the merged title bar", L"", height, 28, 56, 2, L"px")) {
            set([height](FrameOptions& options) { options.rowHeight = height; });
        }
        static const std::vector<std::wstring> titles{L"File and folder", L"File only", L"Full path", L"Nothing"};
        auto title = static_cast<int>(frame.titleText);
        if (ui.listRow("frame.titleText", L"Text in the merged title bar", L"", titles, title)) {
            set([title](FrameOptions& options) { options.titleText = static_cast<FrameOptions::TitleText>(title); });
        }
        bool icon = frame.icon;
        if (ui.toggleRow("frame.icon", L"Icon in the merged title bar", L"", icon)) {
            set([icon](FrameOptions& options) { options.icon = icon; });
        }
    }
    constexpr std::array<std::wstring_view, 3> borders{L"In theme colors", L"Accent color", L"Windows"};
    auto border = static_cast<int>(frame.border);
    if (ui.segmentRow("frame.border", L"Window border", L"The thin line around the window, on Windows 11", borders,
                      border)) {
        set([border](FrameOptions& options) { options.border = static_cast<FrameOptions::Border>(border); });
    }
    static const std::vector<std::wstring> corners{L"As Windows likes", L"Square", L"Round", L"Slightly round"};
    auto corner = static_cast<int>(frame.corners);
    if (ui.listRow("frame.corners", L"Window corners", L"On Windows 11", corners, corner)) {
        set([corner](FrameOptions& options) { options.corners = static_cast<FrameOptions::Corners>(corner); });
    }
    int opacity = frame.opacity;
    if (ui.sliderRow("frame.opacity", L"Opacity", L"Lets the windows behind shine through", opacity, 40, 100, 5,
                     L"%")) {
        set([opacity](FrameOptions& options) { options.opacity = opacity; });
    }
    bool menus = frame.menus;
    if (ui.toggleRow("frame.menus", L"Menus in theme colors", L"Otherwise they are plain gray", menus)) {
        set([menus](FrameOptions& options) { options.menus = menus; });
    }
    bool scrollBars = frame.scrollBars;
    if (ui.toggleRow("frame.scrollBars", L"Scroll bars in theme colors", L"In the text areas", scrollBars)) {
        set([scrollBars](FrameOptions& options) { options.scrollBars = scrollBars; });
    }
    bool marks = frame.scrollMarks;
    if (ui.toggleRow("frame.scrollMarks", L"Marks in the scroll bar", L"Where bookmarks, changes and found words are",
                     marks, frame.scrollBars)) {
        set([marks](FrameOptions& options) { options.scrollMarks = marks; });
    }
}

const std::vector<std::wstring>& Pages::dialogFonts(const std::wstring& current) {
    if (dialogFonts_.empty()) {
        dialogFonts_ = Canvas::fontFamilies();
        std::sort(dialogFonts_.begin(), dialogFonts_.end(),
                  [](const std::wstring& a, const std::wstring& b) { return ::lstrcmpiW(a.c_str(), b.c_str()) < 0; });
        // Notepad++'s own choice only stands for a font, so Windows does not list it.
        dialogFonts_.insert(dialogFonts_.begin(), L"MS Shell Dlg");
    }
    if (!current.empty() && std::find(dialogFonts_.begin(), dialogFonts_.end(), current) == dialogFonts_.end()) {
        dialogFonts_.insert(dialogFonts_.begin(), current);
    }
    return dialogFonts_;
}

void Pages::dialogRows(Ui& ui) {
    if (const auto font = controller_.backend().dialogFont()) {
        const auto& families = dialogFonts(*font);
        const auto found = std::find(families.begin(), families.end(), *font);
        int index = found == families.end() ? -1 : static_cast<int>(found - families.begin());
        if (ui.listRow("dialogs.font", L"Font in dialogs", L"After a restart", families, index, true)) {
            controller_.setDialogFont(families[static_cast<std::size_t>(index)]);
        }
    }
    nativeRows(ui, NativeOption::Group::Dialogs);
}

void Pages::windowPage(Ui& ui) {
    ui.heading(L"Window");
    ui.title(L"Layouts");
    layoutCards(ui);
    std::wstring name;
    if (ui.textRow("layout.save", L"Save the present layout", L"Enter a name. For colors and fonts too, save a preset",
                   name, 200) &&
        !name.empty()) {
        controller_.saveLayout(toUtf8(name));
    }
    ui.section(L"Frame");
    frameRows(ui);
    ui.section(L"Bars");
    nativeRows(ui, NativeOption::Group::Window);
    ui.section(L"Dialogs and previews");
    dialogRows(ui);
}

// ---- Toolbar and tabs ----------------------------------------------------------------------------------------------

void Pages::toolbarColorRow(Ui& ui) {
    if (!controller_.backend().canColorToolbar()) {
        return;
    }
    constexpr std::array<std::wstring_view, 3> choices{L"Notepad++", L"Theme accents", L"All in one color"};
    auto icons = static_cast<int>(controller_.settings().toolbarIcons);
    if (ui.segmentRow("toolbar.color", L"Icon colors", L"The color itself is on the Colors page", choices, icons)) {
        controller_.change([icons](Settings& settings) { settings.toolbarIcons = static_cast<ToolbarIcons>(icons); });
    }
}

void Pages::toolbarPage(Ui& ui) {
    ui.heading(L"Toolbar and tabs");
    ui.section(L"Toolbar");
    nativeRows(ui, NativeOption::Group::Toolbar);
    toolbarColorRow(ui);
    ui.section(L"Tabs");
    nativeRows(ui, NativeOption::Group::Tabs);
    ui.section(L"Buttons and behavior");
    nativeRows(ui, NativeOption::Group::TabButtons);
}

// ---- Automatic -----------------------------------------------------------------------------------------------------

void Pages::automaticRows(Ui& ui) {
    const Automation automation = controller_.settings().automation;
    constexpr std::array<std::wstring_view, 3> modes{L"Off", L"With Windows", L"By time"};
    auto mode = static_cast<int>(automation.mode);
    if (ui.segmentRow("auto.mode", L"Switch between a light and a dark theme",
                      L"With Windows follows its light and dark mode", modes, mode)) {
        controller_.change(
            [mode](Settings& settings) { settings.automation.mode = static_cast<Automation::Mode>(mode); });
    }
    const auto presets = controller_.settings().presets;
    const auto themeRow = [&](std::string_view key, std::wstring_view label, bool dark, const std::string& current,
                              const std::string& preset) {
        std::vector<std::wstring> names;
        std::vector<std::string> ids; // those of presets come first
        int index = -1;
        for (const auto& entry : presets) {
            if (entry.name == preset) {
                index = static_cast<int>(ids.size());
            }
            names.push_back(L"Preset \u201C" + fromUtf8(entry.name) + L"\u201D");
            ids.push_back(entry.name);
        }
        for (const auto& theme : controller_.library().themes()) {
            if (theme.dark == dark) {
                if (index < 0 && theme.id == current) {
                    index = static_cast<int>(ids.size());
                }
                names.push_back(shownName(theme));
                ids.push_back(theme.id);
            }
        }
        // A theme of the other kind is fine too, if the user chose it from its menu.
        if (const Theme* other = controller_.library().find(current); index < 0 && other != nullptr) {
            index = static_cast<int>(ids.size());
            names.push_back(shownName(*other));
            ids.push_back(other->id);
        }
        if (ui.listRow(key, label, presets.empty() ? L"" : L"Or a preset, for a whole look", names, index) &&
            index >= 0) {
            const std::string id = ids[static_cast<std::size_t>(index)];
            const bool whole = static_cast<std::size_t>(index) < presets.size();
            controller_.change([&](Settings& settings) {
                auto& next = settings.automation;
                (dark ? next.darkPreset : next.lightPreset) = whole ? id : "";
                if (!whole) {
                    (dark ? next.darkTheme : next.lightTheme) = id;
                }
            });
        }
    };
    themeRow("auto.light", L"Light theme", false, automation.lightTheme, automation.lightPreset);
    themeRow("auto.dark", L"Dark theme", true, automation.darkTheme, automation.darkPreset);
    if (automation.mode == Automation::Mode::ByTime || ui.searching()) {
        const auto clock = [](int minutes) {
            wchar_t text[8]{};
            ::swprintf_s(text, L"%d:%02d", minutes / 60, minutes % 60);
            return std::wstring(text);
        };
        int day = automation.dayStart / 30;
        if (ui.sliderRow("auto.day", L"The light theme starts at", L"", day, 0, 47, 1, L"", clock(day * 30))) {
            controller_.change([day](Settings& settings) { settings.automation.dayStart = day * 30; });
        }
        int night = automation.nightStart / 30;
        if (ui.sliderRow("auto.night", L"The dark theme starts at", L"", night, 0, 47, 1, L"", clock(night * 30))) {
            controller_.change([night](Settings& settings) { settings.automation.nightStart = night * 30; });
        }
    }
}

void Pages::automaticPage(Ui& ui) {
    ui.heading(L"Automatic");
    automaticRows(ui);
    ui.space(16);
    ui.paragraph(
        L"The Plugins menu has commands for the next and previous theme and for switching between light and dark. "
        L"Give them keys under Settings > Shortcut Mapper > Plugin commands. If you have favorites, next and "
        L"previous stay among them. To change fonts and layout along with the colors, save presets and choose them "
        L"here.");
}

// ---- Backup and about ----------------------------------------------------------------------------------------------

void Pages::goingBackRows(Ui& ui) {
    if (ui.buttonRow("backup.fresh", freshName, L"As freshly installed. Your layout comes back with the next theme",
                     L"Use it")) {
        controller_.useFreshLook();
    }
    if (ui.buttonRow("backup.colors", L"Your colors from before the plugin", L"Toolbar, tabs and margins stay",
                     L"Bring back", ButtonLook::Normal, controller_.colorsReplaced())) {
        controller_.useOriginal(false);
    }
    if (ui.buttonRow("backup.everything", L"Undo everything",
                     L"All as it was before the plugin. Do this before you remove it", L"Undo all", ButtonLook::Danger,
                     !controller_.settings().original.empty())) {
        controller_.useOriginal(true);
    }
}

void Pages::fileRows(Ui& ui) {
    if (ui.buttonRow("backup.export", L"Save the settings to a file",
                     L"Everything on these pages, with your own themes, presets and layouts", L"Save\u2026")) {
        request_ = Request{Request::Kind::ExportSettings, {}, {}};
    }
    if (ui.buttonRow("backup.import", L"Load settings from a file",
                     L"Your own themes, presets and layouts stay, the rest is replaced", L"Load\u2026")) {
        request_ = Request{Request::Kind::ImportSettings, {}, {}};
    }
    if (ui.buttonRow("backup.folder", L"Your themes and settings", controller_.folder().wstring(),
                     L"Open the folder")) {
        request_ = Request{Request::Kind::OpenFolder, {}, controller_.folder().wstring()};
    }
}

void Pages::backupPage(Ui& ui) {
    ui.heading(L"Backup and about");
    ui.section(L"Going back");
    goingBackRows(ui);
    ui.section(L"Files");
    fileRows(ui);
    ui.title(L"About");
    ui.logoRow(NPP_THEMES_NAME L" " NPP_THEMES_VERSION, controller_.backend().versionText());
    if (ui.buttonRow("about.site", L"Project page on GitHub",
                     L"User guide, new versions and source code: github.com/0langa/npp-themes", L"Open GitHub")) {
        request_ = Request{Request::Kind::OpenLink, {}, L"https://github.com/0langa/npp-themes"};
    }
    if (ui.buttonRow("about.problem", L"Report a problem or an idea", L"On GitHub too. You need an account there",
                     L"Report on GitHub")) {
        request_ = Request{Request::Kind::OpenLink, {}, L"https://github.com/0langa/npp-themes/issues"};
    }
    ui.space(12);
    ui.paragraph(
        L"Free software under the GNU General Public License. Many built-in themes are the work of others, who "
        L"are named on their cards and in the project\u2019s notices.",
        12);
    for (const auto& problem : controller_.library().problems()) {
        ui.paragraph(L"This theme file could not be read: " + fromUtf8(problem), 12);
    }
}

// ---- Search --------------------------------------------------------------------------------------------------------

void Pages::results(Ui& ui) {
    controller_.loadNotepadThemes();
    ui.heading(L"Results");
    const float start = ui.column().y;
    std::vector<const Theme*> themes;
    for (const auto& theme : controller_.library().themes()) {
        if (ui.matches(shownName(theme), originText(theme))) {
            themes.push_back(&theme);
        }
    }
    std::vector<Preset> presets = controller_.settings().presets;
    std::erase_if(presets, [&](const Preset& preset) {
        return !ui.matches(L"Preset " + fromUtf8(preset.name), contentOf(preset));
    });
    const Preset present = controller_.present();
    ui.section(L"Frame");
    frameRows(ui);
    ui.section(L"Bars");
    nativeRows(ui, NativeOption::Group::Window);
    ui.section(L"Dialogs and previews");
    dialogRows(ui);
    ui.section(L"Toolbar");
    nativeRows(ui, NativeOption::Group::Toolbar);
    toolbarColorRow(ui);
    ui.section(L"Tabs");
    nativeRows(ui, NativeOption::Group::Tabs);
    nativeRows(ui, NativeOption::Group::TabButtons);
    ui.section(L"Font");
    fontRows(ui);
    ui.section(L"Caret and current line");
    nativeRows(ui, NativeOption::Group::Caret);
    nativeRows(ui, NativeOption::Group::CurrentLine);
    ui.section(L"Margins");
    nativeRows(ui, NativeOption::Group::Margins);
    ui.section(L"Marks");
    nativeRows(ui, NativeOption::Group::Marks);
    ui.section(L"Text");
    nativeRows(ui, NativeOption::Group::Text);
    overrideRows(ui);
    ui.section(L"Automatic");
    automaticRows(ui);
    ui.section(L"Files");
    themeFileRows(ui);
    presetFileRows(ui, present);
    fileRows(ui);
    ui.section(L"Going back");
    goingBackRows(ui);
    ui.section(L"");
    colorGroup(ui, ColorGroup::Main, L"Main colors");
    syntaxGroup(ui);
    colorGroup(ui, ColorGroup::Window, L"Window colors");
    colorGroup(ui, ColorGroup::Editor, L"Text area colors");
    colorGroup(ui, ColorGroup::Marks, L"Marks and tab colors");
    if (!presets.empty()) {
        ui.title(L"Presets");
        presetGrid(ui, presets, present);
    }
    if (!themes.empty()) {
        ui.title(L"Themes");
        themeGrid(ui, themes, false);
    }
    if (ui.column().y == start) {
        ui.paragraph(L"Nothing matches \u201C" + search_ + L"\u201D.");
    }
}

} // namespace nppthemes
