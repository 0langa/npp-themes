#include "plugin/NppBackend.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <exception>
#include <iterator>
#include <system_error>
#include <utility>

#include "Scintilla.h"
#include "core/Controls.h"
#include "core/Files.h"

namespace nppthemes {
namespace {

/// Marks a stretch of time in which changes come from the plugin and not from the user.
class Busy {
  public:
    explicit Busy(bool& flag) : flag_(flag), before_(std::exchange(flag, true)) {}
    ~Busy() {
        flag_ = before_;
    }
    Busy(const Busy&) = delete;
    Busy& operator=(const Busy&) = delete;

  private:
    bool& flag_;
    bool before_;
};

constexpr wchar_t styleName[] = L"NppThemes";
constexpr wchar_t notepadStyles[] = L"Default (stylers.xml)";
/// Stands in for a stylers.xml that the user has changed. Notepad++ looks for the first style file whose name begins
/// like the one it wants, so this must not begin with the name of another one.
constexpr wchar_t freshStyleName[] = L"Default (as installed)";
constexpr std::string_view optionPrefix = "option.";
constexpr int toneCount = 8;
constexpr int ownLanguageStyles = 25; // SCE_USER_STYLE_DEFAULT (0) to SCE_USER_STYLE_IDENTIFIER (24)

[[nodiscard]] HostColors hostColors(const Palette& palette) {
    HostColors colors;
    const auto set = [&](HostColor target, Slot source) { colors[static_cast<std::size_t>(target)] = palette[source]; };
    set(HostColor::Content, Slot::Bar);
    set(HostColor::Control, Slot::Input);
    set(HostColor::Hover, Slot::Hover);
    set(HostColor::Dialog, Slot::Window);
    set(HostColor::Error, Slot::ErrorBackground);
    set(HostColor::Text, Slot::WindowText);
    set(HostColor::DarkerText, Slot::MutedText);
    set(HostColor::DisabledText, Slot::DisabledText);
    set(HostColor::Link, Slot::Link);
    set(HostColor::Edge, Slot::Border);
    set(HostColor::HoverEdge, Slot::BorderHover);
    set(HostColor::DisabledEdge, Slot::BorderDisabled);
    return colors;
}

/// Everything the style file depends on.
[[nodiscard]] std::string describeStyles(const Look& look) {
    const auto& text = look.text;
    return serializeTheme(*look.theme) + text.fontFamily + '|' + std::to_string(text.fontSize) + '|' +
           std::to_string(static_cast<int>(text.boldKeywords)) + '|' +
           std::to_string(static_cast<int>(text.italicComments));
}

[[nodiscard]] std::string writeColors(const HostColors& colors) {
    std::string text;
    for (const Color color : colors) {
        text += toHex(color) + " ";
    }
    return text;
}

[[nodiscard]] std::optional<HostColors> readColors(std::string_view text) {
    HostColors colors;
    for (Color& color : colors) {
        const auto parsed = parseColor(text.substr(0, 7));
        if (!parsed || text.size() < 8) {
            return std::nullopt;
        }
        color = *parsed;
        text.remove_prefix(8);
    }
    return colors;
}

[[nodiscard]] std::string readText(const Backend::Values& values, const std::string& key) {
    const auto found = values.find(key);
    return found == values.end() ? std::string{} : found->second;
}

[[nodiscard]] std::optional<int> readNumber(const Backend::Values& values, const std::string& key) {
    const std::string text = readText(values, key);
    int number = 0;
    return std::from_chars(text.data(), text.data() + text.size(), number).ec == std::errc{} ? std::optional(number)
                                                                                             : std::nullopt;
}

/// What a freshly installed Notepad++ has besides `freshOptions`, except for its style file in light mode.
[[nodiscard]] Backend::Values freshColors() {
    return {{"mode", "0"},
            {"light.toolbarColor", std::to_string(controls::toolbarColorDefault)},
            {"light.toolbarWhole", "0"},
            {"dark.styles", "DarkModeDefault"},
            {"dark.tone", std::to_string(controls::darkModeFirstTone)},
            {"dark.colors", "#202020 #383838 #454545 #202020 #b00000 #e0e0e0 #c0c0c0 #808080 #ffff00 #646464 #9b9b9b "
                            "#484848 "},
            {"dark.toolbarColor", std::to_string(controls::toolbarColorDefault)},
            {"dark.toolbarWhole", "0"}};
}

[[nodiscard]] std::optional<DWORD> registryNumber(const wchar_t* key, const wchar_t* value) {
    DWORD number = 0;
    DWORD size = sizeof(number);
    return ::RegGetValueW(HKEY_CURRENT_USER, key, value, RRF_RT_REG_DWORD, nullptr, &number, &size) == ERROR_SUCCESS
               ? std::optional(number)
               : std::nullopt;
}

} // namespace

NppBackend::NppBackend(const Host& host)
    : host_(host), dialogs_(host), natives_(dialogs_), windowStyle_(host, dialogs_) {}

void NppBackend::start(HINSTANCE module) {
    windowStyle_.start(module);
}

void NppBackend::stop() {
    windowStyle_.stop();
}

std::filesystem::path NppBackend::ownStyleFile(const wchar_t* name) const {
    return host_.settingsFolder() / L"themes" / (std::wstring(name) + L".xml");
}

std::filesystem::path NppBackend::styleModel() const {
    return host_.programFolder() / L"stylers.model.xml";
}

/// The name of the style file that looks as right after the installation.
std::wstring NppBackend::freshStyles() const {
    const auto model = readFile(styleModel());
    const auto present = readFile(host_.settingsFolder() / L"stylers.xml");
    try {
        return !model || !present || looksTheSame(*present, *model) ? notepadStyles : freshStyleName;
    } catch (const std::exception&) {
        return freshStyleName;
    }
}

/// Notepad++ reads its list of style files only once, right after loading the plugins.
void NppBackend::prepareStyleFiles() const {
    for (const wchar_t* name : {styleName, freshStyleName}) {
        const auto file = ownStyleFile(name);
        std::error_code error;
        if (std::filesystem::exists(file, error)) {
            continue;
        }
        if (const auto model = readFile(styleModel())) {
            (void)writeFile(file, *model);
        }
    }
}

void NppBackend::warmUp() {
    (void)dialogs_.has(controls::darkModeCustom);
    for (const auto& option : nativeOptions()) {
        if (option.needsRestart) {
            if (const auto value = natives_.value(option)) {
                valuesAtStart_.try_emplace(std::string(option.id), *value);
            }
        }
    }
    if (!dialogFontAtStart_) {
        dialogFontAtStart_ = dialogs_.comboText(controls::dialogFontName);
    }
}

// ---- Applying ------------------------------------------------------------------------------------------------------

/// At a normal start, Notepad++ has kept everything and only the frame of the window is left to do.
bool NppBackend::alreadyApplied(const HostColors& colors, const Palette& palette) const {
    const auto editorColor = [this](UINT message) {
        return fromColorRef(static_cast<std::uint32_t>(host_.send(message)));
    };
    if (!host_.darkMode() || host_.colors() != colors ||
        editorColor(NPPM_GETEDITORDEFAULTFOREGROUNDCOLOR) != palette[Slot::Foreground] ||
        editorColor(NPPM_GETEDITORDEFAULTBACKGROUNDCOLOR) != palette[Slot::Background]) {
        return false;
    }
    // After an update, Notepad++ may know more styles than the file has.
    return styleModelDate(readFile(ownStyleFile(styleName)).value_or("")) ==
           styleModelDate(readFile(styleModel()).value_or(""));
}

std::string NppBackend::writeStyleFile(const Look& look) {
    const auto model = readFile(styleModel());
    if (!model) {
        return "Notepad++'s stylers.model.xml could not be read.";
    }
    const auto file = ownStyleFile(styleName);
    if (earlierStyles_.empty()) {
        earlierStyles_.push_back(file);
    }
    StyleFileRequest request;
    request.theme = look.theme;
    request.palette = look.palette;
    request.text = look.text;
    request.modelXml = *model;
    request.baseXml = look.baseStyleFile;
    for (const auto& earlier : earlierStyles_) {
        request.previousXml.push_back(readFile(earlier).value_or(""));
    }
    try {
        if (!writeFile(file, buildStyleFile(request))) {
            return "The style file could not be written to " + toUtf8(file.wstring()) + ".";
        }
    } catch (const std::exception& error) {
        return error.what();
    }
    earlierStyles_.clear();
    return {};
}

std::string NppBackend::apply(const Look& look) {
    const Busy busy(busy_);
    palette_ = *look.palette;
    lineSpacing_ = look.lineSpacing;
    adaptOwnLanguages_ = look.adaptOwnLanguages;
    active_ = true;
    const HostColors colors = hostColors(palette_);
    const std::string styles = describeStyles(look);
    std::string problem;

    // The frame goes first: Notepad++'s own redraw then already finds the new title bar and menus.
    windowStyle_.apply(palette_, look.frame);
    if (!complete_ && alreadyApplied(colors, palette_)) {
        complete_ = true;
        styles_ = styles;
        toolbar_ = {look.toolbarIcons, palette_[Slot::Icons]};
    }
    if (frameOnly_) {
        spaceLines();
        return {};
    }
    ownColors_ = colors;
    if (host_.colors() != colors || !host_.darkMode()) {
        if (!dialogs_.setColors(colors)) {
            problem = "Notepad++ did not take over all window colors.";
        }
    }
    if (styles != styles_) {
        if (auto failure = writeStyleFile(look); !failure.empty()) {
            return failure;
        }
        if (dialogs_.selectTheme(styleName)) {
            styles_ = styles;
        } else {
            problem = "Notepad++ does not list the theme yet. Start it again once.";
        }
    }
    applyToolbar(look.toolbarIcons, palette_[Slot::Icons]);
    windowStyle_.refresh();
    complete_ = true;
    spaceLines();
    documentChanged();
    return problem;
}

void NppBackend::applyToolbar(ToolbarIcons icons, Color color) {
    const std::pair wanted{icons, color};
    if (toolbar_ == wanted || !canColorToolbar()) {
        return;
    }
    if (icons == ToolbarIcons::NotepadPlusPlus) {
        if (toolbar_) { // leave it alone unless the plugin has colored it before
            dialogs_.choose(controls::toolbarColorDefault);
        }
    } else {
        dialogs_.setToolbarColor(color, icons == ToolbarIcons::Whole);
    }
    toolbar_ = wanted;
}

void NppBackend::spaceLines() const {
    for (const int view : {0, 1}) {
        const HWND editor = host_.editor(view);
        ::SendMessageW(editor, SCI_SETEXTRAASCENT, static_cast<WPARAM>(lineSpacing_ / 2), 0);
        ::SendMessageW(editor, SCI_SETEXTRADESCENT, static_cast<WPARAM>(lineSpacing_ - lineSpacing_ / 2), 0);
    }
}

void NppBackend::documentChanged() {
    if (!active_) {
        return;
    }
    for (const int view : {0, 1}) {
        if (const HWND editor = host_.editor(view); ::IsWindowVisible(editor)) {
            adaptOwnLanguage(editor);
        }
    }
}

/// User-defined languages come with fixed colors. Their hues are kept, but the background becomes the theme's and the
/// text readable on it.
void NppBackend::adaptOwnLanguage(HWND editor) const {
    if (!adaptOwnLanguages_) {
        return;
    }
    const int view = editor == host_.editor(0) ? MAIN_VIEW : SUB_VIEW;
    const auto index = host_.send(NPPM_GETCURRENTDOCINDEX, 0, view);
    const auto buffer = index < 0 ? 0 : host_.send(NPPM_GETBUFFERIDFROMPOS, static_cast<WPARAM>(index), view);
    if (buffer == 0 || host_.send(NPPM_GETBUFFERLANGTYPE, static_cast<WPARAM>(buffer)) != L_USER) {
        return;
    }
    const auto color = [editor](UINT message, int style) {
        return fromColorRef(static_cast<std::uint32_t>(::SendMessageW(editor, message, static_cast<WPARAM>(style), 0)));
    };
    const auto set = [editor](UINT message, int style, Color value) {
        ::SendMessageW(editor, message, static_cast<WPARAM>(style), static_cast<LPARAM>(toColorRef(value)));
    };
    const Color background = palette_[Slot::Background];
    const Color ownBackground = color(SCI_STYLEGETBACK, 0);
    const Color ownText = color(SCI_STYLEGETFORE, 0);
    for (int style = 0; style < ownLanguageStyles; ++style) {
        const Color styleBackground = color(SCI_STYLEGETBACK, style);
        const Color styleText = color(SCI_STYLEGETFORE, style);
        // A background of its own marks something on purpose. It stays, as a tint.
        const Color newBackground = styleBackground == ownBackground || styleBackground == background
                                        ? background
                                        : mix(background, styleBackground, 0.25);
        const Color newText =
            styleText == ownText ? palette_[Slot::Foreground] : ensureContrast(styleText, newBackground, 4.0);
        set(SCI_STYLESETBACK, style, newBackground);
        set(SCI_STYLESETFORE, style, newText);
    }
}

bool NppBackend::darkModeChanged() {
    if (!active_) {
        return true;
    }
    if (!busy_ && (!host_.darkMode() || host_.colors() != hostColors(palette_))) {
        dropOwnPart();
        return false;
    }
    windowStyle_.refresh();
    spaceLines();
    documentChanged();
    return true;
}

// ---- Going back ----------------------------------------------------------------------------------------------------

std::filesystem::path NppBackend::styleFileNamed(const std::wstring& name) const {
    std::error_code error;
    for (const auto& folder : {host_.settingsFolder(), host_.programFolder()}) {
        const auto file = folder / L"themes" / (name + L".xml");
        if (std::filesystem::exists(file, error)) {
            return file;
        }
    }
    return host_.settingsFolder() / L"stylers.xml";
}

/// Takes back everything that Notepad++ itself knows nothing about.
void NppBackend::dropOwnPart() {
    active_ = false;
    complete_ = false;
    styles_.clear();
    toolbar_.reset();
    lineSpacing_ = 0;
    spaceLines();
    windowStyle_.reset();
}

/// 0 for light mode, 1 for dark mode, 2 if Notepad++ follows Windows.
int NppBackend::mode() {
    return dialogs_.checked(controls::darkModeFollowWindows).value_or(false) ? 2 : host_.darkMode() ? 1 : 0;
}

/// What Notepad++ keeps separately for the mode in use, except for the window colors of dark mode.
Backend::Values NppBackend::captureMode() {
    const bool dark = host_.darkMode();
    const std::string prefix = dark ? "dark." : "light.";
    Values values;
    // Whatever is left of an earlier theme of the plugin is not part of the way back.
    if (const auto styles = dialogs_.selectedTheme(); styles && *styles != styleName) {
        values[prefix + "styles"] = toUtf8(*styles);
    }
    if (const auto own = dialogs_.toolbarColor()) {
        values[prefix + "toolbarColor"] = toHex(*own);
    } else {
        for (int color = controls::toolbarColorDefault; color < controls::toolbarColorCustom; ++color) {
            if (dialogs_.checked(color).value_or(false)) {
                values[prefix + "toolbarColor"] = std::to_string(color);
            }
        }
    }
    if (const auto whole = dialogs_.checked(controls::toolbarColorWhole)) {
        values[prefix + "toolbarWhole"] = *whole ? "1" : "0";
    }
    for (const auto& option : nativeOptions()) {
        if (const auto value = option.perMode ? natives_.value(option) : std::nullopt) {
            values[capturedName(option, dark)] = std::to_string(*value);
        }
    }
    return values;
}

Backend::Values NppBackend::captureColors(bool afterFreshLook) {
    const Busy busy(busy_);
    warmUp();
    Values values{{"mode", std::to_string(mode())}};
    const std::wstring styles = dialogs_.selectedTheme().value_or(L"");
    if (!host_.darkMode()) {
        values.merge(captureMode());
        dialogs_.choose(controls::darkModeOn); // the light settings stay as they are from here on
    }
    values.merge(captureMode());
    for (int tone = controls::darkModeFirstTone; tone < controls::darkModeFirstTone + toneCount; ++tone) {
        if (dialogs_.checked(tone).value_or(false)) {
            values["dark.tone"] = std::to_string(tone);
        }
    }
    if (dialogs_.checked(controls::darkModeCustom).value_or(false)) {
        values["dark.tone"] = std::to_string(controls::darkModeCustom);
    }
    dialogs_.choose(controls::darkModeCustom);
    if (const auto colors = host_.colors(); colors && colors != ownColors_) {
        values["dark.colors"] = writeColors(*colors);
    }
    earlierStyles_ = {ownStyleFile(styleName), styleFileNamed(styles)};
    if (afterFreshLook) {
        Values fresh = freshColors();
        fresh.insert(freshOptions().begin(), freshOptions().end());
        fresh["light.styles"] = toUtf8(freshStyles());
        std::erase_if(values, [&fresh](const auto& entry) {
            const auto found = fresh.find(entry.first);
            return found != fresh.end() && found->second == entry.second;
        });
        if (!values.contains("light.styles") && !values.contains("mode")) {
            std::swap(earlierStyles_.front(), earlierStyles_.back()); // the font of the last theme comes back
        }
    }
    return values;
}

Backend::Values NppBackend::captureOptions() {
    warmUp();
    Values values;
    for (const auto& [id, value] : natives_.snapshot()) {
        if (const auto* option = findNativeOption(id)) {
            values.emplace(capturedName(*option, host_.darkMode()), value);
        }
    }
    if (const auto font = dialogFont()) {
        values.emplace("dialogFont", toUtf8(*font));
    }
    return values;
}

/// Gives Notepad++ everything that a captured look names. Returns what the modes on the way looked like before.
Backend::Values NppBackend::change(const Values& look) {
    warmUp();
    const bool colors = look.contains("mode");
    const int lastMode = colors ? readNumber(look, "mode").value_or(0) : mode();
    if (colors) {
        dropOwnPart();
    }
    Values before;
    for (const bool dark : {host_.darkMode(), !host_.darkMode()}) { // every switch redraws the whole window
        const auto first = look.lower_bound(dark ? "dark." : "light.");
        if (first == look.end() || !first->first.starts_with(dark ? "dark." : "light.")) {
            continue;
        }
        if (host_.darkMode() != dark) {
            dialogs_.choose(dark ? controls::darkModeOn : controls::darkModeOff);
        }
        before.merge(captureMode());
        changeMode(look);
    }
    dialogs_.choose(lastMode == 0   ? controls::darkModeOff
                    : lastMode == 1 ? controls::darkModeOn
                                    : controls::darkModeFollowWindows);
    Values options;
    for (const auto& [name, value] : look) {
        if (name.starts_with(optionPrefix)) {
            options.emplace(name.substr(optionPrefix.size()), value);
        }
    }
    natives_.restore(options);
    if (const auto font = readText(look, "dialogFont"); !font.empty()) {
        setDialogFont(fromUtf8(font));
    }
    return before;
}

/// The part of `change` that concerns the mode in use.
void NppBackend::changeMode(const Values& look) {
    const bool dark = host_.darkMode();
    const std::string prefix = dark ? "dark." : "light.";
    if (dark) {
        if (const auto colors = readColors(readText(look, "dark.colors"))) {
            (void)dialogs_.setColors(*colors);
        }
        if (const auto tone = readNumber(look, "dark.tone")) {
            dialogs_.choose(*tone);
        }
    }
    const bool whole = readNumber(look, prefix + "toolbarWhole").value_or(0) != 0;
    if (const auto color = readText(look, prefix + "toolbarColor"); color.starts_with('#')) {
        dialogs_.setToolbarColor(parseColor(color).value_or(Color{}), whole);
    } else if (!color.empty()) {
        dialogs_.choose(whole ? controls::toolbarColorWhole : controls::toolbarColorPartial);
        dialogs_.choose(readNumber(look, prefix + "toolbarColor").value_or(controls::toolbarColorDefault));
    }
    if (const auto styles = fromUtf8(readText(look, prefix + "styles")); !styles.empty() && styles != styleName) {
        dialogs_.selectTheme(styles);
    }
    for (const auto& option : nativeOptions()) {
        const auto value = option.perMode ? readNumber(look, capturedName(option, dark)) : std::nullopt;
        if (value && natives_.value(option) != value) {
            natives_.setValue(option, *value);
        }
    }
}

void NppBackend::restore(const Values& look) {
    const Busy busy(busy_);
    (void)change(look);
}

/// Reads it from what Notepad++ saved last, because its dialogs take longer to answer.
bool NppBackend::startedWithTheme() {
    const std::string selected = "darkThemeName=\"" + toUtf8(styleName) + ".xml\"";
    return host_.darkMode() &&
           readFile(host_.settingsFolder() / L"config.xml").value_or("").find(selected) != std::string::npos;
}

Backend::FreshStart NppBackend::useFreshLook() {
    const Busy busy(busy_);
    if (earlierStyles_.empty()) { // a theme is in use
        earlierStyles_.push_back(ownStyleFile(styleName));
    }
    FreshStart start;
    std::wstring styles = freshStyles();
    if (styles == freshStyleName) {
        const auto file = ownStyleFile(freshStyleName);
        std::vector<std::string> earlier{readFile(file).value_or("")};
        for (const auto& other : earlierStyles_) {
            earlier.push_back(readFile(other).value_or(""));
        }
        try {
            (void)writeFile(file, buildFreshStyleFile(readFile(styleModel()).value_or(""), earlier));
        } catch (const std::exception& error) {
            start.problem = error.what();
            styles = notepadStyles;
        }
    }
    Values look = freshColors();
    look.insert(freshOptions().begin(), freshOptions().end());
    look["light.styles"] = toUtf8(styles);
    for (const auto& entry : change(look)) {
        if (entry.first.starts_with("light.")) {
            start.light.insert(entry);
        }
    }
    if (dialogs_.selectedTheme() != styles) {
        start.problem =
            "Your own changes to Notepad++\u2019s styles are still in use. Start Notepad++ again and choose "
            "this look once more.";
    }
    return start;
}

// ---- Options -------------------------------------------------------------------------------------------------------

std::optional<int> NppBackend::option(const NativeOption& option) {
    return natives_.value(option);
}

bool NppBackend::setOption(const NativeOption& option, int value) {
    const Busy busy(busy_);
    warmUp();
    const bool done = natives_.setValue(option, value);
    if (option.group == NativeOption::Group::Window || option.group == NativeOption::Group::Margins) {
        spaceLines();
    }
    return done;
}

std::optional<std::wstring> NppBackend::optionText(const NativeOption& option) {
    return natives_.text(option);
}

bool NppBackend::setOptionText(const NativeOption& option, const std::wstring& value) {
    return natives_.setText(option, value);
}

Backend::Values NppBackend::options() {
    return natives_.snapshot();
}

void NppBackend::setOptions(const Values& values) {
    const Busy busy(busy_);
    warmUp();
    natives_.restore(values);
}

std::optional<std::wstring> NppBackend::dialogFont() {
    return dialogs_.comboText(controls::dialogFontName);
}

bool NppBackend::setDialogFont(const std::wstring& family) {
    warmUp();
    return dialogs_.setComboText(controls::dialogFontName, family);
}

bool NppBackend::restartNeeded() {
    for (const auto& [id, value] : valuesAtStart_) {
        if (const auto* option = findNativeOption(id); option != nullptr && natives_.value(*option) != value) {
            return true;
        }
    }
    return dialogFontAtStart_ && dialogFont() != dialogFontAtStart_;
}

bool NppBackend::canColorToolbar() {
    return dialogs_.has(controls::toolbarColorCustom);
}

// ---- Surroundings --------------------------------------------------------------------------------------------------

bool NppBackend::editorIsDark() {
    return host_.darkMode();
}

bool NppBackend::windowsIsDark() {
    return registryNumber(L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme")
               .value_or(1) == 0;
}

Color NppBackend::windowsAccent() {
    return fromColorRef(registryNumber(L"Software\\Microsoft\\Windows\\DWM", L"AccentColor").value_or(0xD47800));
}

int NppBackend::minutesOfDay() {
    SYSTEMTIME now{};
    ::GetLocalTime(&now);
    return now.wHour * 60 + now.wMinute;
}

std::vector<std::filesystem::path> NppBackend::installedThemeFolders() {
    return {host_.programFolder() / L"themes", host_.settingsFolder() / L"themes"};
}

std::wstring NppBackend::versionText() {
    const int version = host_.version();
    std::wstring text = L"Notepad++ " + std::to_wstring(version / 1000) + L"." + std::to_wstring(version / 100 % 10);
    if (version % 100 != 0) {
        text += L"." + std::to_wstring(version / 10 % 10);
    }
    if (version % 10 != 0) {
        text += L"." + std::to_wstring(version % 10);
    }
#if defined(_M_ARM64)
    return text + L", ARM64";
#elif defined(_WIN64)
    return text + L", 64-bit";
#else
    return text + L", 32-bit";
#endif
}

} // namespace nppthemes
