#include "app/Controller.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <exception>
#include <iterator>
#include <map>
#include <random>
#include <system_error>
#include <utility>

#include "core/CodeThemeImport.h"
#include "core/Files.h"

namespace nppthemes {
namespace {

constexpr std::size_t undoLimit = 100;
constexpr std::array<std::string_view, 2> ownStyleFiles{"NppThemes", "Default (as installed)"};

[[nodiscard]] Settings loadSettings(const std::filesystem::path& file) {
    const auto text = readFile(file);
    if (!text) {
        return {};
    }
    try {
        return parseSettings(*text);
    } catch (const std::exception&) {
        // Keep the damaged file, it may still hold something the user wants.
        std::error_code error;
        std::filesystem::rename(file, file.parent_path() / L"settings.damaged.json", error);
        return {};
    }
}

/// Whether one of the themes comes with Notepad++. Those are only read when needed.
[[nodiscard]] bool usesNotepadThemes(const Settings& settings) {
    return settings.theme.starts_with("npp-") || settings.automation.lightTheme.starts_with("npp-") ||
           settings.automation.darkTheme.starts_with("npp-");
}

/// Replaces ids of themes wherever the settings mention them.
void replaceThemeIds(Settings& settings, const std::map<std::string, std::string>& ids) {
    const auto follow = [&ids](std::string& id) {
        if (const auto found = ids.find(id); found != ids.end()) {
            id = found->second;
        }
    };
    follow(settings.theme);
    follow(settings.automation.lightTheme);
    follow(settings.automation.darkTheme);
    std::for_each(settings.favorites.begin(), settings.favorites.end(), follow);
}

[[nodiscard]] double secondsNow() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

} // namespace

Controller::Controller(Backend& backend, std::filesystem::path folder, std::span<const std::string_view> builtInThemes)
    : backend_(backend), folder_(std::move(folder)), settings_(loadSettings(folder_ / L"settings.json")),
      library_(builtInThemes, folder_ / L"themes") {
    if (usesNotepadThemes(settings_)) {
        loadNotepadThemes();
    }
    refreshPalette();
}

const Theme* Controller::active() const {
    return settings_.theme.empty() ? nullptr : library_.find(settings_.theme);
}

bool Controller::freshLookInUse() const {
    // Dark mode is a choice the user has made in Notepad++ since then.
    return settings_.freshLook && settings_.theme.empty() && !backend_.editorIsDark();
}

Theme Controller::withAccent(Theme theme) const {
    switch (settings_.accent.source) {
    case AccentChoice::Source::Theme:
        break;
    case AccentChoice::Source::Windows:
        theme[Slot::Accent] = ensureContrast(backend_.windowsAccent(), resolve(theme)[Slot::Background], 3.0);
        break;
    case AccentChoice::Source::Own:
        theme[Slot::Accent] = settings_.accent.own;
        break;
    }
    return theme;
}

const Palette& Controller::paletteOf(const Theme& theme) {
    const auto found = palettes_.find(theme.id);
    return found != palettes_.end() ? found->second
                                    : palettes_.emplace(theme.id, resolve(withAccent(theme))).first->second;
}

void Controller::refreshPalette() {
    const Theme* theme = active();
    if (theme == nullptr) {
        theme = library_.find(backend_.editorIsDark() ? "modern-dark" : "modern-light");
    }
    palette_ = theme != nullptr ? resolve(withAccent(*theme)) : resolve(Theme{});
}

// ---- Life ----------------------------------------------------------------------------------------------------------

void Controller::start() {
    if (settings_.theme.empty()) {
        return;
    }
    if (settings_.original.empty()) {
        captureOriginal(true); // the settings came from another computer
    }
    checkAutomation(true);
    if (active() == nullptr) {
        say(L"The theme in use is gone. Pick another one.", true);
        return;
    }
    applyNow();
}

bool Controller::tick(double seconds, bool busy) {
    if (applyPending_ && (!busy || seconds - lastApply_ >= std::max(0.12, applyDuration_ * 3))) {
        applyNow();
        lastApply_ = secondsNow();
    }
    if (!busy && !applyPending_) {
        flush();
    }
    if (seconds - lastAutomationCheck_ > 15.0) {
        lastAutomationCheck_ = seconds;
        checkAutomation(false);
    }
    return applyPending_ || settingsPending_ || themePending_;
}

void Controller::flush() {
    if (applyPending_) {
        applyNow();
    }
    if (std::exchange(themePending_, false)) {
        if (const Theme* theme = active(); theme != nullptr && library_.save(*theme).empty()) {
            say(L"The theme could not be saved.", true);
        }
    }
    if (settingsPending_) {
        writeSettings();
        if (std::exchange(settingsPending_, false)) {
            say(L"The settings could not be saved.", true);
        }
    }
}

void Controller::saveSettings() {
    settingsPending_ = true;
}

/// Saves at once. Without knowing how Notepad++ looked before a change, a crash could make the way back impossible.
void Controller::writeSettings() {
    settingsPending_ = !writeFile(folder_ / L"settings.json", serializeSettings(settings_));
}

void Controller::applyNow() {
    applyPending_ = false;
    const Theme* theme = active();
    if (theme == nullptr) {
        return;
    }
    const double started = secondsNow();
    refreshPalette();
    const Theme shown = withAccent(*theme);
    Look look;
    look.theme = &shown;
    look.palette = &palette_;
    look.baseStyleFile = theme->base.empty() ? std::string{} : library_.baseStyleFile(theme->base);
    look.frame = settings_.frame;
    look.text = settings_.text;
    look.toolbarIcons = settings_.toolbarIcons;
    look.lineSpacing = settings_.lineSpacing;
    look.adaptOwnLanguages = settings_.adaptOwnLanguages;
    if (const auto problem = backend_.apply(look); !problem.empty()) {
        say(fromUtf8(problem), true);
    }
    applyDuration_ = secondsNow() - started;
}

/// Remembers how Notepad++ looks, before the plugin changes it.
void Controller::captureOriginal(bool colors) {
    auto original = settings_.original;
    original.merge(backend_.captureOptions()); // what is known already is older
    if (colors) {
        for (auto& [name, value] : backend_.captureColors(settings_.freshLook)) {
            if (namesOption(name)) {
                original.try_emplace(name, value);
            } else {
                original[name] = value; // may have changed since the plugin was last in use
            }
        }
    }
    if (original != settings_.original) {
        settings_.original = std::move(original);
        writeSettings();
    }
}

void Controller::systemColorsChanged() {
    if (settings_.accent.source == AccentChoice::Source::Windows) {
        palettes_.clear();
        refreshPalette();
        applySoon();
    }
    checkAutomation(false);
}

void Controller::checkAutomation(bool force) {
    const auto& automation = settings_.automation;
    if (automation.mode == Automation::Mode::Off || settings_.theme.empty()) {
        lastWantedDark_.reset();
        return;
    }
    const bool dark = automation.wantsDark(backend_.windowsIsDark(), backend_.minutesOfDay());
    if (!force && lastWantedDark_ == dark) {
        return; // a theme the user picked in between stays until the next change
    }
    lastWantedDark_ = dark;
    const std::string id = dark ? automation.darkTheme : automation.lightTheme;
    if (id != settings_.theme && library_.find(id) != nullptr) {
        use(id);
    }
}

void Controller::loadNotepadThemes() {
    if (!std::exchange(notepadThemesLoaded_, true)) {
        library_.addNotepadThemes(backend_.installedThemeFolders(), ownStyleFiles);
    }
}

// ---- Choosing ------------------------------------------------------------------------------------------------------

void Controller::use(const std::string& id) {
    const Theme* theme = library_.find(id);
    if (theme == nullptr || id == settings_.theme) {
        return;
    }
    flush();
    forgetEdits();
    if (settings_.theme.empty()) {
        captureOriginal(true);
        if (const auto options = takeSetAside(false); !options.empty()) {
            backend_.restore(options);
        }
        settings_.freshLook = false;
    }
    settings_.theme = id;
    (theme->dark ? settings_.automation.darkTheme : settings_.automation.lightTheme) = id;
    saveSettings();
    refreshPalette();
    applySoon();
}

void Controller::useNeighbor(int direction) {
    std::vector<std::string> ids;
    for (const auto& theme : library_.themes()) {
        if (settings_.favorites.empty() ? theme.origin != Theme::Origin::NotepadPlusPlus : isFavorite(theme.id)) {
            ids.push_back(theme.id);
        }
    }
    if (ids.empty()) {
        return;
    }
    const auto current = std::find(ids.begin(), ids.end(), settings_.theme);
    const auto count = static_cast<std::ptrdiff_t>(ids.size());
    const auto next =
        current == ids.end() ? (direction > 0 ? 0 : count - 1) : (current - ids.begin() + direction + count) % count;
    use(ids[static_cast<std::size_t>(next)]);
}

void Controller::useRandom() {
    std::vector<std::string> ids;
    for (const auto& theme : library_.themes()) {
        if (theme.id != settings_.theme && theme.origin != Theme::Origin::NotepadPlusPlus) {
            ids.push_back(theme.id);
        }
    }
    if (!ids.empty()) {
        std::random_device source;
        use(ids[std::uniform_int_distribution<std::size_t>(0, ids.size() - 1)(source)]);
    }
}

void Controller::switchBrightness() {
    const auto& automation = settings_.automation;
    use(palette_.dark ? automation.lightTheme : automation.darkTheme);
}

bool Controller::isFavorite(std::string_view id) const {
    return std::find(settings_.favorites.begin(), settings_.favorites.end(), id) != settings_.favorites.end();
}

void Controller::toggleFavorite(const std::string& id) {
    if (isFavorite(id)) {
        std::erase(settings_.favorites, id);
    } else {
        settings_.favorites.push_back(id);
    }
    saveSettings();
}

/// Undo and tuning belong to the theme in use.
void Controller::forgetEdits() {
    beforeTuning_.reset();
    tuning_ = {};
    undo_.clear();
    redo_.clear();
}

/// Keeps the options of a look that a fresh Notepad++ has otherwise. The rest stays as it was set aside earlier.
void Controller::setAside(const Backend::Values& look) {
    const auto& fresh = freshOptions();
    for (const auto& [name, value] : look) {
        if (const auto found = fresh.find(name); found != fresh.end() && found->second != value) {
            settings_.setAside[name] = value;
        }
    }
}

/// Takes out what has been set aside, without the options that the user has changed in the meantime. Those of light
/// mode can only come back once it is in use again.
Backend::Values Controller::takeSetAside(bool light) {
    if (settings_.setAside.empty()) {
        return {};
    }
    const auto present = backend_.captureOptions();
    const auto& fresh = freshOptions();
    Backend::Values options;
    std::erase_if(settings_.setAside, [&](const auto& entry) {
        if (!light && entry.first.starts_with("light.")) {
            return false;
        }
        const auto now = present.find(entry.first);
        const auto before = fresh.find(entry.first);
        if (now == present.end() || before == fresh.end() || now->second == before->second) {
            options.insert(entry);
        }
        return true;
    });
    return options;
}

/// The user has set these options here, so no other values of them come back.
void Controller::chosen(const Backend::Values& options) {
    for (const auto& [id, value] : options) {
        const auto* option = findNativeOption(id);
        if (option != nullptr && settings_.setAside.erase(capturedName(*option, backend_.editorIsDark())) > 0) {
            saveSettings();
        }
    }
}

void Controller::useFreshLook() {
    flush();
    forgetEdits();
    captureOriginal(settings_.theme.empty()); // Notepad++ is in dark mode from here on, as with a theme
    setAside(backend_.captureOptions());
    settings_.theme.clear();
    settings_.freshLook = true;
    writeSettings();
    applyPending_ = false;
    const auto [light, problem] = backend_.useFreshLook();
    setAside(light);
    settings_.original.insert(light.begin(), light.end());
    writeSettings();
    if (!problem.empty()) {
        say(fromUtf8(problem), true);
    } else {
        say(settings_.setAside.empty()
                ? L"Notepad++ looks as freshly installed."
                : L"Notepad++ looks as freshly installed. Your layout comes back with the next theme.");
    }
    palettes_.clear();
    refreshPalette();
}

void Controller::useOriginal(bool everything) {
    if (settings_.original.empty()) {
        return;
    }
    flush();
    forgetEdits();
    applyPending_ = false;
    const bool colors = colorsReplaced();
    Backend::Values look = everything ? Backend::Values{} : takeSetAside(true);
    std::copy_if(settings_.original.begin(), settings_.original.end(), std::inserter(look, look.end()),
                 [&](const auto& entry) { return namesOption(entry.first) ? everything : colors; });
    settings_.theme.clear();
    settings_.freshLook = false;
    if (everything) {
        settings_.original.clear();
        settings_.setAside.clear();
    }
    backend_.restore(look);
    say(everything ? L"Notepad++ looks as it did before the plugin." : L"Your colors from before the plugin are back.");
    saveSettings();
    palettes_.clear();
    refreshPalette();
}

void Controller::leave() {
    applyPending_ = false;
    forgetEdits();
    settings_.theme.clear();
    saveSettings();
    refreshPalette();
}

// ---- Editing -------------------------------------------------------------------------------------------------------

void Controller::replaceActive(const Theme& theme) {
    library_.update(theme);
    palettes_.erase(theme.id);
    themePending_ = true;
    refreshPalette();
    applySoon();
}

/// Makes sure that the active theme belongs to the user.
Theme* Controller::editable(bool& copied) {
    static thread_local Theme working;
    copied = false;
    const Theme* theme = active();
    if (theme == nullptr) {
        // Editing starts from the colors on display when no theme is in use.
        const Theme* fallback = library_.find(palette_.dark ? "modern-dark" : "modern-light");
        if (fallback == nullptr) {
            return nullptr;
        }
        working = *fallback;
    } else {
        working = *theme;
    }
    if (theme == nullptr || theme->origin != Theme::Origin::User) {
        Theme copy = working;
        copy.id.clear(); // makes the library treat it as new
        copy.name += " (mine)";
        const std::string id = library_.save(std::move(copy));
        const Theme* saved = library_.find(id);
        if (saved == nullptr) {
            say(L"The theme could not be saved.", true);
            return nullptr;
        }
        working = *saved;
        use(id);
        copied = true;
        say(L"Your changes are kept in \u201C" + fromUtf8(working.name) + L"\u201D.");
    }
    return &working;
}

void Controller::edit(std::string_view key, const std::function<void(Theme&)>& change) {
    bool copied = false;
    Theme* theme = editable(copied);
    if (theme == nullptr) {
        return;
    }
    if (std::exchange(lastEditKey_, std::string(key)) != key || undo_.empty() || beforeTuning_) {
        undo_.push_back(*theme);
        if (undo_.size() > undoLimit) {
            undo_.erase(undo_.begin());
        }
    }
    beforeTuning_.reset();
    tuning_ = {};
    redo_.clear();
    change(*theme);
    replaceActive(*theme);
}

void Controller::setTuning(const Tuning& tuning) {
    bool copied = false;
    Theme* theme = editable(copied);
    if (theme == nullptr) {
        return;
    }
    if (!beforeTuning_) {
        beforeTuning_ = *theme;
        undo_.push_back(*theme);
        redo_.clear();
        lastEditKey_ = "tuning";
    }
    tuning_ = tuning;
    replaceActive(tuning == Tuning{} ? *beforeTuning_ : tune(*beforeTuning_, tuning));
}

void Controller::undo() {
    const Theme* theme = active();
    if (undo_.empty() || theme == nullptr) {
        return;
    }
    redo_.push_back(*theme);
    const Theme previous = undo_.back();
    undo_.pop_back();
    beforeTuning_.reset();
    tuning_ = {};
    lastEditKey_.clear();
    replaceActive(previous);
}

void Controller::redo() {
    const Theme* theme = active();
    if (redo_.empty() || theme == nullptr) {
        return;
    }
    undo_.push_back(*theme);
    const Theme next = redo_.back();
    redo_.pop_back();
    beforeTuning_.reset();
    tuning_ = {};
    lastEditKey_.clear();
    replaceActive(next);
}

bool Controller::addTheme(Theme theme) {
    theme.id.clear(); // makes the library treat it as new
    const std::string id = library_.save(std::move(theme));
    if (id.empty()) {
        say(L"The theme could not be saved.", true);
        return false;
    }
    use(id);
    return true;
}

void Controller::duplicate(const std::string& id) {
    if (const Theme* theme = library_.find(id)) {
        Theme copy = *theme;
        if (addTheme(std::move(copy))) {
            say(L"This is your own copy.");
        }
    }
}

bool Controller::saveAs(const std::string& name) {
    const Theme* theme = active();
    if (theme == nullptr || name.empty()) {
        return false;
    }
    Theme copy = withAccent(*theme);
    copy.name = name;
    if (!addTheme(std::move(copy))) {
        return false;
    }
    say(L"\u201C" + fromUtf8(active()->name) + L"\u201D is saved. It is under \u201CMy own\u201D.");
    return true;
}

void Controller::rename(const std::string& name) {
    const Theme* theme = active();
    if (theme == nullptr || theme->origin != Theme::Origin::User || theme->name == name) {
        return;
    }
    flush();
    const std::string oldId = theme->id;
    std::string newId;
    if (!library_.rename(oldId, name, newId)) {
        say(L"The theme could not be renamed.", true);
        return;
    }
    replaceThemeIds(settings_, {{oldId, newId}});
    forgetEdits();
    palettes_.clear();
    saveSettings();
}

void Controller::remove(const std::string& id) {
    const Theme* theme = library_.find(id);
    if (theme == nullptr || theme->origin != Theme::Origin::User) {
        return;
    }
    const bool dark = theme->dark;
    const std::wstring name = fromUtf8(theme->name);
    flush();
    if (!library_.remove(id)) {
        say(L"The theme could not be deleted.", true);
        return;
    }
    palettes_.erase(id);
    std::erase(settings_.favorites, id);
    const std::string fallback = dark ? "modern-dark" : "modern-light";
    if (settings_.automation.lightTheme == id) {
        settings_.automation.lightTheme = "modern-light";
    }
    if (settings_.automation.darkTheme == id) {
        settings_.automation.darkTheme = "modern-dark";
    }
    if (settings_.theme == id) {
        use(fallback);
    }
    saveSettings();
    say(L"\u201C" + name + L"\u201D is deleted.");
}

bool Controller::importText(std::string_view text, std::string_view name) {
    try {
        Theme theme;
        const auto first = text.find_first_not_of(" \t\r\n");
        if (first != std::string_view::npos && text[first] == '<') {
            theme = importStyleFile(text, name);
        } else {
            try {
                theme = parseTheme(text);
            } catch (const std::exception&) {
                theme = importCodeTheme(text, name, [](const std::string&) { return std::nullopt; });
            }
        }
        return addTheme(std::move(theme));
    } catch (const std::exception& error) {
        say(fromUtf8(error.what()), true);
        return false;
    }
}

void Controller::importFile(const std::filesystem::path& file) {
    const auto text = readFile(file);
    const std::string name = toUtf8(file.stem().wstring());
    if (!text) {
        say(L"The file could not be read.", true);
        return;
    }
    if (file.extension() == L".xml") {
        // The theme keeps its own colors for every language, so Notepad++ has to have it too.
        if (importText(*text, name)) {
            const auto folders = backend_.installedThemeFolders();
            std::error_code error;
            if (!folders.empty() && !std::filesystem::exists(folders.back() / file.filename(), error) &&
                writeFile(folders.back() / file.filename(), *text)) {
                notepadThemesLoaded_ = false;
                loadNotepadThemes();
                applySoon();
            }
            say(L"\u201C" + fromUtf8(name) + L"\u201D is imported.");
        }
        return;
    }
    if (auto backup = parseBackup(*text)) {
        useBackup(std::move(*backup));
        return;
    }
    try {
        Theme theme;
        bool code = false;
        try {
            theme = parseTheme(*text);
        } catch (const std::exception&) {
            code = true;
        }
        if (code) {
            theme = importCodeTheme(*text, name, [&file](const std::string& included) -> std::optional<std::string> {
                return readFile(file.parent_path() / std::filesystem::path(fromUtf8(included)).filename());
            });
        }
        const std::wstring shown = fromUtf8(theme.name);
        if (addTheme(std::move(theme))) {
            say(L"\u201C" + shown + L"\u201D is imported.");
        }
    } catch (const std::exception& error) {
        say(fromUtf8(error.what()), true);
    }
}

bool Controller::exportTheme(const std::string& id, const std::filesystem::path& file) {
    const Theme* theme = library_.find(id);
    if (theme == nullptr) {
        return false;
    }
    const bool written = writeFile(file, serializeTheme(withAccent(*theme)));
    say(written ? L"\u201C" + fromUtf8(theme->name) + L"\u201D is exported." : L"The theme could not be saved there.",
        !written);
    return written;
}

// ---- Options -------------------------------------------------------------------------------------------------------

void Controller::change(const std::function<void(Settings&)>& change) {
    const Settings before = settings_;
    change(settings_);
    if (settings_ == before) {
        return;
    }
    if (settings_.accent != before.accent) {
        palettes_.clear();
    }
    saveSettings();
    refreshPalette();
    if (settings_.automation != before.automation) {
        checkAutomation(settings_.automation.mode != Automation::Mode::Off);
    }
    applySoon();
}

void Controller::setOption(const NativeOption& option, int value) {
    captureOriginal(false);
    chosen({{std::string(option.id), {}}});
    if (!backend_.setOption(option, value)) {
        say(L"Notepad++ did not accept this change.", true);
    }
}

void Controller::setOptionText(const NativeOption& option, const std::wstring& value) {
    captureOriginal(false);
    chosen({{std::string(option.id), {}}});
    if (!backend_.setOptionText(option, value)) {
        say(L"Notepad++ did not accept this change.", true);
    }
}

void Controller::setDialogFont(const std::wstring& family) {
    captureOriginal(false);
    if (settings_.setAside.erase("dialogFont") > 0) {
        saveSettings();
    }
    if (!backend_.setDialogFont(family)) {
        say(L"Notepad++ did not accept this font.", true);
    }
}

std::span<const Layout> Controller::layoutPresets() {
    using Title = FrameOptions::TitleBar;
    // Every preset names the same options, so that nothing of the previous one is left over.
    const auto options = [](const char* toolbar, const char* tabs, const char* compact, const char* accentLine,
                            const char* status, const char* edge, const char* fold) {
        return std::map<std::string, std::string>{
            {"window.menuBar", "1"}, {"window.statusBar", status}, {"toolbar.visible", toolbar},
            {"tabs.visible", tabs},  {"tabs.compact", compact},    {"tabs.colorBar", accentLine},
            {"tabs.inactive", "1"},  {"margins.edge", edge},       {"margins.border", edge[0] == '1' ? "2" : "0"},
            {"margins.fold", fold},  {"margins.lineNumbers", "1"}};
    };
    static const std::array<Layout, 5> presets{{
        {"Classic", {.titleBar = Title::Colored}, options("1", "1", "1", "1", "1", "1", "3")},
        {"Modern", {.titleBar = Title::Merged, .rowHeight = 38}, options("1", "1", "1", "1", "1", "0", "1")},
        {"Compact", {.titleBar = Title::Merged, .rowHeight = 32}, options("0", "1", "1", "1", "1", "0", "1")},
        {"Minimal",
         {.titleBar = Title::Merged, .rowHeight = 34, .icon = false, .titleText = FrameOptions::TitleText::Nothing},
         options("0", "1", "1", "0", "0", "0", "1")},
        {"Focus",
         {.titleBar = Title::Merged, .rowHeight = 32, .icon = false},
         options("0", "0", "1", "1", "0", "0", "4")},
    }};
    return presets;
}

void Controller::useLayout(const Layout& layout) {
    captureOriginal(false);
    chosen(layout.options);
    backend_.setOptions(layout.options);
    change([&layout](Settings& settings) {
        const int opacity = settings.frame.opacity;
        const auto border = settings.frame.border;
        const auto corners = settings.frame.corners;
        const bool menus = settings.frame.menus;
        const bool scrollBars = settings.frame.scrollBars;
        const bool scrollMarks = settings.frame.scrollMarks;
        settings.frame = layout.frame;
        // These belong to the colors rather than to the arrangement.
        settings.frame.opacity = opacity;
        settings.frame.border = border;
        settings.frame.corners = corners;
        settings.frame.menus = menus;
        settings.frame.scrollBars = scrollBars;
        settings.frame.scrollMarks = scrollMarks;
    });
    say(L"Layout \u201C" + fromUtf8(layout.name) + L"\u201D is in use.");
}

void Controller::saveLayout(const std::string& name) {
    if (name.empty()) {
        return;
    }
    Layout layout{name, settings_.frame, backend_.options()};
    std::erase_if(settings_.layouts, [&name](const Layout& other) { return other.name == name; });
    settings_.layouts.push_back(std::move(layout));
    saveSettings();
    say(L"The layout is saved.");
}

void Controller::removeLayout(const std::string& name) {
    std::erase_if(settings_.layouts, [&name](const Layout& other) { return other.name == name; });
    saveSettings();
}

bool Controller::exportSettings(const std::filesystem::path& file) {
    Backup backup{settings_, backend_.options(), toUtf8(backend_.dialogFont().value_or(L"")), {}};
    std::copy_if(library_.themes().begin(), library_.themes().end(), std::back_inserter(backup.themes),
                 [](const Theme& theme) { return theme.origin == Theme::Origin::User; });
    const bool written = writeFile(file, serializeBackup(backup));
    say(written ? L"The settings are saved." : L"The settings could not be saved there.", !written);
    return written;
}

/// Takes over settings from a file. Themes, layouts and favorites of the user stay beside the new ones.
void Controller::useBackup(Backup backup) {
    flush();
    Settings& next = backup.settings;

    std::map<std::string, std::string> ids; // of the themes, in the file and here
    const std::vector<Theme> present = library_.themes();
    for (auto& theme : backup.themes) {
        const std::string id = std::exchange(theme.id, {}); // without one, the library treats it as new
        const auto same = std::find_if(present.begin(), present.end(), [&theme](Theme other) {
            other.name = theme.name;
            return other.origin == Theme::Origin::User && serializeTheme(other) == serializeTheme(theme);
        });
        ids[id] = same != present.end() ? same->id : library_.save(std::move(theme));
        if (ids[id].empty()) {
            say(L"The themes of this file could not be saved.", true);
            return;
        }
    }
    replaceThemeIds(next, ids);
    for (const auto& id : settings_.favorites) {
        if (std::find(next.favorites.begin(), next.favorites.end(), id) == next.favorites.end()) {
            next.favorites.push_back(id);
        }
    }
    std::vector<Layout> layouts = settings_.layouts;
    for (auto& layout : next.layouts) {
        const auto same = [&layout](const Layout& other) {
            return other.frame == layout.frame && other.options == layout.options;
        };
        if (std::any_of(settings_.layouts.begin(), settings_.layouts.end(), same)) {
            continue;
        }
        const std::string name = layout.name;
        const auto taken = [&layout](const Layout& other) { return other.name == layout.name; };
        for (int number = 2; std::any_of(layouts.begin(), layouts.end(), taken); ++number) {
            layout.name = name + " " + std::to_string(number);
        }
        layouts.push_back(std::move(layout));
    }
    next.layouts = std::move(layouts);

    if (usesNotepadThemes(next)) {
        loadNotepadThemes();
    }
    const bool missing = !next.theme.empty() && library_.find(next.theme) == nullptr;
    use(next.theme); // comes first, because some options belong to the mode in use
    captureOriginal(false);
    chosen(backup.options);
    backend_.setOptions(backup.options);
    if (!backup.dialogFont.empty()) {
        settings_.setAside.erase("dialogFont");
        (void)backend_.setDialogFont(fromUtf8(backup.dialogFont));
    }
    change([&next](Settings& settings) {
        next.theme = settings.theme;
        next.original = settings.original;
        next.freshLook = settings.freshLook;
        next.setAside = settings.setAside;
        next.welcomed = true;
        settings = next;
    });
    checkAutomation(true);
    say(missing ? L"The settings are loaded, but their theme is not on this computer." : L"The settings are loaded.",
        missing);
}

// ---- Messages ------------------------------------------------------------------------------------------------------

std::optional<Controller::Message> Controller::takeMessage() {
    return std::exchange(message_, std::nullopt);
}

void Controller::say(std::wstring text, bool problem) {
    message_ = Message{std::move(text), problem};
}

} // namespace nppthemes
