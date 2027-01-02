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

/// Whether a theme comes with Notepad++. Those are only read when needed.
[[nodiscard]] bool isNotepadTheme(const std::string& id) {
    return id.starts_with("npp-");
}

[[nodiscard]] bool usesNotepadThemes(const Settings& settings) {
    return isNotepadTheme(settings.theme) || isNotepadTheme(settings.automation.lightTheme) ||
           isNotepadTheme(settings.automation.darkTheme);
}

using Names = std::map<std::string, std::string>; // old ones and what they are now

void follow(std::string& name, const Names& names) {
    if (const auto found = names.find(name); found != names.end()) {
        name = found->second;
    }
}

/// Replaces ids of themes wherever the settings mention them.
void replaceThemeIds(Settings& settings, const Names& ids) {
    follow(settings.theme, ids);
    follow(settings.automation.lightTheme, ids);
    follow(settings.automation.darkTheme, ids);
    for (auto& id : settings.favorites) {
        follow(id, ids);
    }
    for (auto& preset : settings.presets) {
        follow(preset.theme, ids);
    }
    if (settings.before) {
        follow(settings.before->theme, ids);
    }
}

/// The same for names of presets.
void replacePresetNames(Settings& settings, const Names& names) {
    follow(settings.preset, names);
    follow(settings.automation.lightPreset, names);
    follow(settings.automation.darkPreset, names);
    if (settings.before) {
        follow(settings.before->name, names);
    }
}

[[nodiscard]] std::string trimmed(const std::string& text) {
    const auto first = text.find_first_not_of(' ');
    return first == std::string::npos ? std::string{} : text.substr(first, text.find_last_not_of(' ') - first + 1);
}

template <typename Presets> [[nodiscard]] auto placeOf(Presets& presets, std::string_view name) {
    return std::find_if(presets.begin(), presets.end(), [name](const Preset& preset) { return preset.name == name; });
}

/// The name, with a number if one of the entries has it already.
template <typename Entries> [[nodiscard]] std::string freeName(const std::string& name, const Entries& entries) {
    std::string candidate = name;
    const auto taken = [&candidate](const auto& entry) { return entry.name == candidate; };
    for (int number = 2; std::any_of(entries.begin(), entries.end(), taken); ++number) {
        candidate = name + " " + std::to_string(number);
    }
    return candidate;
}

/// Adds the entries of a file to the user's, except for those that the user has already. Returns what they are called
/// here.
template <typename Entry, typename Same>
[[nodiscard]] Names merge(std::vector<Entry>& own, std::vector<Entry> added, const Same& same) {
    Names names;
    const std::vector<Entry> present = own;
    for (auto& entry : added) {
        const std::string name = entry.name;
        const auto twin =
            std::find_if(present.begin(), present.end(), [&](const Entry& other) { return same(other, entry); });
        if (twin != present.end()) {
            names[name] = twin->name;
            continue;
        }
        entry.name = freeName(name, own);
        names[name] = entry.name;
        own.push_back(std::move(entry));
    }
    return names;
}

[[nodiscard]] std::wstring inQuotes(const std::string& name) {
    return L"\u201C" + fromUtf8(name) + L"\u201D";
}

/// Leaves out the options that are not about the look.
[[nodiscard]] Backend::Values lookOf(Backend::Values options) {
    std::erase_if(options, [](const auto& option) { return isHabit(option.first); });
    return options;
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

Theme Controller::withAccent(Theme theme, const AccentChoice& accent) const {
    switch (accent.source) {
    case AccentChoice::Source::Theme:
        break;
    case AccentChoice::Source::Windows:
        theme[Slot::Accent] = ensureContrast(backend_.windowsAccent(), resolve(theme)[Slot::Background], 3.0);
        break;
    case AccentChoice::Source::Own:
        theme[Slot::Accent] = accent.own;
        break;
    }
    return theme;
}

Palette Controller::paletteOf(const Preset& preset) const {
    std::string id = preset.theme;
    if (id.empty()) {
        const auto mode = settings_.original.find("mode");
        const bool dark = mode != settings_.original.end() && mode->second == "1";
        id = dark && !preset.freshLook ? "modern-dark" : "modern-light";
    }
    const Theme* theme = library_.find(id);
    return resolve(theme != nullptr ? withAccent(*theme, preset.accent) : Theme{});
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

void Controller::start(bool early) {
    if (!settings_.theme.empty() && settings_.original.empty()) {
        captureOriginal(true); // the settings came from another computer
    }
    if (settings_.theme.empty() && !early) {
        leaveThemeAgain();
    }
    checkAutomation(true, early);
    if (settings_.theme.empty()) {
        return;
    }
    if (active() == nullptr) {
        say(L"The theme in use is gone. Pick another one.", true);
        return;
    }
    applyNow();
}

/// Notepad++ saves its settings when it ends. If that happened unexpectedly, it starts with the theme that was in use
/// the time before, even if the user has left it since. Then it has to go once more, before its colors are taken for
/// those from before the plugin.
void Controller::leaveThemeAgain() {
    if (!backend_.startedWithTheme()) {
        if (!settings_.broughtBack.empty()) {
            settings_.broughtBack.clear();
            saveSettings();
        }
        return;
    }
    if (settings_.freshLook) {
        (void)backend_.useFreshLook();
    } else if (!settings_.broughtBack.empty()) {
        backend_.restore(settings_.broughtBack);
    }
    palettes_.clear();
    refreshPalette();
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

void Controller::checkAutomation(bool force, bool early) {
    const auto& automation = settings_.automation;
    if (automation.mode == Automation::Mode::Off) {
        lastWantedDark_.reset();
        return;
    }
    const bool dark = automation.wantsDark(backend_.windowsIsDark(), backend_.minutesOfDay());
    const bool changed = std::exchange(lastWantedDark_, dark) != dark;
    if (!force && !changed) {
        return; // a theme the user picked in between stays until the next change
    }
    if (settings_.theme.empty() && settings_.preset.empty()) {
        return; // the user has left the themes for a look of their own. Presets may do without a theme
    }
    if (const std::string name = dark ? automation.darkPreset : automation.lightPreset; findPreset(name) != nullptr) {
        if (name == settings_.preset) {
            return; // what has been changed since its turn began stays
        }
        if (early) {
            lastWantedDark_.reset();
        } else {
            usePreset(name);
        }
        return;
    }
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

void Controller::loadThemesOfPresets() {
    const auto needed = [](const Preset& preset) { return isNotepadTheme(preset.theme); };
    if (std::any_of(settings_.presets.begin(), settings_.presets.end(), needed) ||
        (settings_.before && needed(*settings_.before))) {
        loadNotepadThemes();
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
        settings_.broughtBack.clear();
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
    const std::string preset = palette_.dark ? automation.lightPreset : automation.darkPreset;
    if (findPreset(preset) != nullptr) {
        usePreset(preset);
    } else {
        use(palette_.dark ? automation.lightTheme : automation.darkTheme);
    }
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
    settings_.preset.clear();
    settings_.broughtBack.clear();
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
    settings_.preset.clear();
    settings_.freshLook = false;
    if (everything) {
        settings_.original.clear();
        settings_.setAside.clear();
    }
    backend_.restore(look);
    settings_.broughtBack = std::move(look);
    say(everything ? L"Notepad++ looks as it did before the plugin." : L"Your colors from before the plugin are back.");
    saveSettings();
    palettes_.clear();
    refreshPalette();
}

void Controller::leave() {
    applyPending_ = false;
    forgetEdits();
    settings_.theme.clear();
    settings_.preset.clear();
    settings_.broughtBack.clear();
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
        say(L"Your changes are kept in " + inQuotes(working.name) + L".");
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
    say(inQuotes(active()->name) + L" is saved. It is under \u201CMy own\u201D.");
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
    const std::string name = theme->name;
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
    replaceThemeIds(settings_, {{id, fallback}}); // in presets
    saveSettings();
    say(inQuotes(name) + L" is deleted.");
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
            say(inQuotes(name) + L" is imported.");
        }
        return;
    }
    if (auto backup = parseBackup(*text)) {
        useBackup(std::move(*backup));
        return;
    }
    if (auto shared = parsePreset(*text)) {
        usePreset(std::move(*shared));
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
        const std::string shown = theme.name;
        if (addTheme(std::move(theme))) {
            say(inQuotes(shown) + L" is imported.");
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
    say(written ? inQuotes(theme->name) + L" is exported." : L"The theme could not be saved there.", !written);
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

/// Replaces options of Notepad++. They belong to the mode in use, so a theme has to be chosen first.
void Controller::setOptions(const Backend::Values& options, const std::string& dialogFont) {
    captureOriginal(false);
    chosen(options);
    backend_.setOptions(options);
    if (!dialogFont.empty()) {
        settings_.setAside.erase("dialogFont");
        (void)backend_.setDialogFont(fromUtf8(dialogFont));
    }
}

std::span<const Layout> Controller::builtInLayouts() {
    using Title = FrameOptions::TitleBar;
    // Every layout names the same options, so that nothing of the previous one is left over.
    const auto options = [](const char* toolbar, const char* tabs, const char* compact, const char* accentLine,
                            const char* status, const char* edge, const char* fold) {
        return std::map<std::string, std::string>{
            {"window.menuBar", "1"}, {"window.statusBar", status}, {"toolbar.visible", toolbar},
            {"tabs.visible", tabs},  {"tabs.compact", compact},    {"tabs.colorBar", accentLine},
            {"tabs.inactive", "1"},  {"margins.edge", edge},       {"margins.border", edge[0] == '1' ? "2" : "0"},
            {"margins.fold", fold},  {"margins.lineNumbers", "1"}};
    };
    static const std::array<Layout, 5> layouts{{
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
    return layouts;
}

void Controller::useLayout(const Layout& layout) {
    setOptions(layout.options, {});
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
    say(L"Layout " + inQuotes(layout.name) + L" is in use.");
}

void Controller::saveLayout(const std::string& name) {
    if (name.empty()) {
        return;
    }
    Layout layout{name, settings_.frame, lookOf(backend_.options())};
    std::erase_if(settings_.layouts, [&name](const Layout& other) { return other.name == name; });
    settings_.layouts.push_back(std::move(layout));
    saveSettings();
    say(L"The layout is saved.");
}

void Controller::removeLayout(const std::string& name) {
    std::erase_if(settings_.layouts, [&name](const Layout& other) { return other.name == name; });
    saveSettings();
}

// ---- Presets -------------------------------------------------------------------------------------------------------

const Preset* Controller::findPreset(std::string_view name) const {
    const auto found = placeOf(settings_.presets, name);
    return found == settings_.presets.end() ? nullptr : &*found;
}

Preset Controller::present() {
    Preset look;
    static_cast<Appearance&>(look) = settings_;
    look.options = lookOf(backend_.options());
    look.dialogFont = toUtf8(backend_.dialogFont().value_or(L""));
    return look;
}

/// Keeps the look on display before a preset takes its place. One that is a preset itself can come back anyway.
void Controller::keepLook() {
    Preset look = present();
    const auto same = [&look](const Preset& preset) { return sameLook(preset, look); };
    if (std::none_of(settings_.presets.begin(), settings_.presets.end(), same)) {
        look.name = settings_.preset;
        settings_.before = std::move(look);
        saveSettings();
    }
}

/// Changes everything at once. Returns false if the theme does not exist any more, so that the last one stays.
bool Controller::adopt(const Preset& look) {
    if (isNotepadTheme(look.theme)) {
        loadNotepadThemes();
    }
    if (!look.theme.empty()) {
        use(look.theme);
    } else if (!look.freshLook) {
        if (colorsReplaced()) {
            useOriginal(false);
        }
    } else if (!freshLookInUse()) {
        useFreshLook();
    }
    setOptions(look.options, look.dialogFont);
    change([&look](Settings& settings) {
        Appearance next = look;
        next.theme = settings.theme;
        next.freshLook = settings.freshLook;
        static_cast<Appearance&>(settings) = next;
        settings.preset = look.name;
    });
    return look.theme.empty() || library_.find(look.theme) != nullptr;
}

void Controller::usePreset(const std::string& name) {
    const Preset* found = findPreset(name);
    if (found == nullptr) {
        return;
    }
    const Preset preset = *found; // stays the same, whatever happens to the list
    keepLook();
    if (adopt(preset)) {
        say(inQuotes(name) + L" is in use.");
    } else {
        say(L"The theme of " + inQuotes(name) + L" is gone. Everything else of it is in use.", true);
    }
}

void Controller::useNextPreset() {
    const auto& presets = settings_.presets;
    auto next = placeOf(presets, settings_.preset);
    if (next == presets.end() || ++next == presets.end()) {
        next = presets.begin();
    }
    if (next != presets.end()) {
        usePreset(std::string(next->name));
    }
}

void Controller::savePreset(const std::string& name) {
    Preset preset = present();
    preset.name = trimmed(name);
    if (preset.name.empty()) {
        return;
    }
    settings_.preset = preset.name;
    auto& presets = settings_.presets;
    if (const auto same = placeOf(presets, preset.name); same != presets.end()) {
        say(inQuotes(preset.name) + L" has the present look now.");
        *same = std::move(preset);
    } else {
        say(inQuotes(preset.name) + L" is saved.");
        presets.push_back(std::move(preset));
    }
    saveSettings();
}

bool Controller::renamePreset(const std::string& name, const std::string& wanted) {
    const std::string next = trimmed(wanted);
    const auto preset = placeOf(settings_.presets, name);
    if (preset == settings_.presets.end() || next.empty() || next == name) {
        return true;
    }
    if (findPreset(next) != nullptr) {
        say(L"There is another preset called " + inQuotes(next) + L".", true);
        return false;
    }
    preset->name = next;
    replacePresetNames(settings_, {{name, next}});
    saveSettings();
    return true;
}

void Controller::removePreset(const std::string& name) {
    if (std::erase_if(settings_.presets, [&name](const Preset& preset) { return preset.name == name; }) == 0) {
        return;
    }
    say(inQuotes(name) + L" is deleted.");
    replacePresetNames(settings_, {{name, ""}});
    saveSettings();
}

void Controller::movePresetToFront(const std::string& name) {
    auto& presets = settings_.presets;
    if (const auto found = placeOf(presets, name); found != presets.end()) {
        std::rotate(presets.begin(), found, found + 1);
        saveSettings();
    }
}

std::string Controller::freePresetName(const std::string& name) const {
    return freeName(name, settings_.presets);
}

void Controller::useLookBefore() {
    if (!settings_.before) {
        return;
    }
    const Preset look = *std::exchange(settings_.before, std::nullopt);
    keepLook();
    if (adopt(look)) {
        say(L"The look from before is back.");
    } else {
        say(L"The theme from before is gone. Everything else is back.", true);
    }
}

bool Controller::exportPreset(const std::string& name, const std::filesystem::path& file) {
    const Preset* preset = findPreset(name);
    if (preset == nullptr) {
        return false;
    }
    SharedPreset shared{*preset, {}};
    if (const Theme* theme = library_.find(preset->theme); theme != nullptr && theme->origin == Theme::Origin::User) {
        shared.themes.push_back(*theme);
    }
    const bool written = writeFile(file, serializePreset(shared));
    say(written ? inQuotes(name) + L" is exported." : L"The preset could not be saved there.", !written);
    return written;
}

/// Adds a preset from a file to the user's own and uses it.
void Controller::usePreset(SharedPreset shared) {
    const auto ids = addThemes(std::move(shared.themes));
    if (!ids) {
        return;
    }
    follow(shared.preset.theme, *ids);
    const std::string name = shared.preset.name;
    const auto names = merge(settings_.presets, {std::move(shared.preset)}, sameLook);
    saveSettings();
    usePreset(names.at(name));
    if (!message_ || !message_->problem) {
        say(inQuotes(names.at(name)) + L" is imported. You find it under Presets.");
    }
}

// ---- Settings as a file --------------------------------------------------------------------------------------------

bool Controller::exportSettings(const std::filesystem::path& file) {
    Backup backup{settings_, backend_.options(), toUtf8(backend_.dialogFont().value_or(L"")), {}};
    std::copy_if(library_.themes().begin(), library_.themes().end(), std::back_inserter(backup.themes),
                 [](const Theme& theme) { return theme.origin == Theme::Origin::User; });
    const bool written = writeFile(file, serializeBackup(backup));
    say(written ? L"The settings are saved." : L"The settings could not be saved there.", !written);
    return written;
}

/// Adds the themes of a file to the user's own. Returns their ids in the file and here, or nothing if that failed.
std::optional<std::map<std::string, std::string>> Controller::addThemes(std::vector<Theme> themes) {
    Names ids;
    const std::vector<Theme> present = library_.themes();
    for (auto& theme : themes) {
        const std::string id = std::exchange(theme.id, {}); // without one, the library treats it as new
        const auto same = std::find_if(present.begin(), present.end(), [&theme](Theme other) {
            other.name = theme.name;
            return other.origin == Theme::Origin::User && serializeTheme(other) == serializeTheme(theme);
        });
        ids[id] = same != present.end() ? same->id : library_.save(std::move(theme));
        if (ids[id].empty()) {
            say(L"The themes of this file could not be saved.", true);
            return std::nullopt;
        }
    }
    return ids;
}

/// Takes over settings from a file. Themes, layouts, presets and favorites of the user stay beside the new ones.
void Controller::useBackup(Backup backup) {
    flush();
    Settings& next = backup.settings;
    const auto ids = addThemes(std::move(backup.themes));
    if (!ids) {
        return;
    }
    replaceThemeIds(next, *ids);
    for (const auto& id : settings_.favorites) {
        if (std::find(next.favorites.begin(), next.favorites.end(), id) == next.favorites.end()) {
            next.favorites.push_back(id);
        }
    }
    auto layouts = settings_.layouts;
    (void)merge(layouts, std::move(next.layouts), [](const Layout& one, const Layout& other) {
        return one.frame == other.frame && one.options == other.options;
    });
    next.layouts = std::move(layouts);
    auto presets = settings_.presets;
    replacePresetNames(next, merge(presets, std::move(next.presets), sameLook));
    next.presets = std::move(presets);

    if (usesNotepadThemes(next)) {
        loadNotepadThemes();
    }
    const bool missing = !next.theme.empty() && library_.find(next.theme) == nullptr;
    use(next.theme);
    setOptions(backup.options, backup.dialogFont);
    change([&next](Settings& settings) {
        next.theme = settings.theme;
        next.preset = settings.preset;
        next.before = settings.before;
        next.original = settings.original;
        next.freshLook = settings.freshLook;
        next.setAside = settings.setAside;
        next.broughtBack = settings.broughtBack;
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

void Controller::forgetNews() {
    if (message_ && !message_->problem) {
        message_.reset();
    }
}

void Controller::say(std::wstring text, bool problem) {
    message_ = Message{std::move(text), problem};
}

} // namespace nppthemes
